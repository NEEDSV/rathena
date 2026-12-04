#include "need_vicious_mind.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include <common/need_vicious_mind_persistence.hpp>
#include <common/showmsg.hpp>
#include <common/socket.hpp>
#include <common/timer.hpp>

#include "chrif.hpp"
#include "clif.hpp"
#include "itemdb.hpp"
#include "log.hpp"
#include "map.hpp"
#include "mob.hpp"
#include "npc.hpp"
#include "pc.hpp"
#include "script.hpp"

namespace {

constexpr int32 option_count = 3;
constexpr int32 max_materials = 12;
constexpr t_tick barrier_timeout = 5000;
constexpr char npc_name[] = "Vicious Mind#needvm";

enum result : int32 {
	waiting = 0,
	success = 1,
	unavailable = -1,
	changed = -2,
	no_zeny = -3,
	not_saved = -4,
	reload_required = -5,
	bad_options = -6,
	persisted_zeny_differs = -7,
	persisted_inventory_differs = -8,
};

struct selection {
	int32 index;
	struct item snapshot;
};

using sql_connection = std::unique_ptr<Sql, decltype(&Sql_Free)>;

} // namespace

struct s_need_vicious_mind_session {
	uint32 script_id = 0;
	int32 npc_id = 0;
	std::vector<selection> rows;
	std::vector<selection> selected; // Target, then materials in selection order.
	uint32 serial = 0;
	uint64 receipt = 0;
	std::string token;
	t_tick deadline = 0;
	int32 zeny = 0;
	bool acknowledged = false;
	bool saved_after_barrier = false;
};

namespace {

bool player_ready(const script_state& st, map_session_data& sd) {
	const auto* npc = map_id2nd(st.oid);
	return npc && strcmp(npc->exname, npc_name) == 0 && sd.npc_id == st.oid && sd.m == npc->m &&
		sd.state.active && sd.fd > 0 && session_isActive(sd.fd) && !pc_isdead(&sd) &&
		!sd.vicious_mind_reload_required && !pc_cant_act2(&sd) && !sd.chatID &&
		!sd.mail.pending_slots && !sd.mail.pending_zeny && !sd.mail.zeny &&
		std::none_of(std::begin(sd.mail.item), std::end(sd.mail.item),
			[](const auto& attachment) { return attachment.amount != 0; });
}

std::shared_ptr<s_random_opt_group> drop_group(const item_data& data) {
	// Only the six Sky Fortress mobs whose ordinary drops contain these weapons.
	constexpr std::array<uint32, 6> sources = {3477, 3479, 3480, 3481, 3482, 3483};
	if (data.type != IT_WEAPON || data.name.rfind("Sinister_", 0) != 0)
		return nullptr;

	std::shared_ptr<s_random_opt_group> group;
	for (uint32 source : sources) {
		const auto mob = mob_db.find(source);
		if (!mob)
			return nullptr;
		for (const auto& drop : mob->dropitem) {
			if (drop->nameid != data.nameid || drop->rate == 0)
				continue;
			const auto loaded = random_option_group.find(drop->randomopt_group);
			if (!loaded || loaded->name.rfind("AS_WEAPON_", 0) != 0 || (group && group != loaded))
				return nullptr;
			group = loaded;
		}
	}
	return group;
}

bool eligible(const map_session_data& sd, int32 index, bool material) {
	if (index < 0 || index >= MAX_INVENTORY || index >= sd.status.inventory_slots)
		return false;

	const auto& it = sd.inventory.u.items_inventory[index];
	const auto* data = sd.inventory_data[index];
	if (!data || data->nameid != it.nameid || it.amount != 1 || !it.unique_id ||
		it.equip || it.equipSwitch || it.expire_time || it.refine < 0 ||
		static_cast<uint8>(it.identify) > 1 || static_cast<uint8>(it.attribute) > 1 ||
		static_cast<uint8>(it.favorite) > 1 || static_cast<uint8>(it.bound) >= BOUND_MAX ||
		it.enchantgrade > MAX_ENCHANTGRADE || !drop_group(*data))
		return false;

	if (material) {
		if (it.favorite || it.bound || it.refine || it.enchantgrade || it.attribute)
			return false;
		for (int32 i = 0; i < MAX_SLOTS; ++i) {
			if (it.card[i])
				return false;
		}
	}
	return true;
}

bool unchanged(const map_session_data& sd, const selection& pick, bool material) {
	if (!eligible(sd, pick.index, material))
		return false;
	const auto& current = sd.inventory.u.items_inventory[pick.index];
	if (memcmp(&current, &pick.snapshot, sizeof(current)) != 0)
		return false;
	int32 matches = 0;
	for (const auto& it : sd.inventory.u.items_inventory) {
		if (it.nameid && it.unique_id == current.unique_id)
			++matches;
	}
	return matches == 1;
}

std::string options(const struct item& it, bool for_audit = true) {
	std::ostringstream out;
	for (int32 i = 0; i < (for_audit ? MAX_ITEM_RDM_OPT : option_count); ++i) {
		const auto& opt = it.option[i];
		if (i)
			out << (for_audit ? "," : "|");
		if (!for_audit) {
			const auto data = random_option_db.find(opt.id);
			out << (i + 1) << ". ";
			if (data)
				out << data->name << " ";
		}
		out << opt.id << "/" << opt.value << "/" << static_cast<int32>(opt.param);
	}
	return out.str();
}

std::string detail(const s_need_vicious_mind_session& ctx, const struct item* after, const char* reason) {
	std::ostringstream out;
	out << "zeny=" << ctx.zeny << " reason=" << reason;
	if (!ctx.selected.empty()) {
		const auto& target = ctx.selected.front().snapshot;
		out << " target=" << target.nameid << "/" << target.unique_id << " before=" << options(target)
			<< " after=" << (after ? options(*after) : "-") << " materials=";
		for (size_t i = 1; i < ctx.selected.size(); ++i) {
			const auto& it = ctx.selected[i].snapshot;
			out << (i == 1 ? "" : ",") << it.nameid << "/" << it.unique_id;
		}
	}
	return out.str();
}

void audit(const map_session_data& sd, const s_need_vicious_mind_session& ctx,
	const struct item* after, const char* status, const char* reason) {
	const auto log = strcmp(status, "success") == 0 ? ShowInfo : ShowWarning;
	log("Vicious Mind reroll: time=%" PRId64 " receipt=%" PRIu64 " aid=%u cid=%u result=%s %s\n",
		static_cast<int64>(time(nullptr)), ctx.receipt, sd.status.account_id, sd.status.char_id,
		status, detail(ctx, after, reason).c_str());
}

bool roll(s_random_opt_group& group, struct item& it) {
	// The supported drop groups have three populated mandatory slots and no
	// optional slots. Fail closed if the loaded profile stops matching that shape.
	if (group.slots.size() != option_count || group.max_random != 0)
		return false;
	for (uint16 i = 0; i < option_count; ++i) {
		const auto slot = group.slots.find(i);
		if (slot == group.slots.end() || slot->second.empty())
			return false;
		for (const auto& entry : slot->second) {
			if (!entry || !entry->id || !random_option_db.find(entry->id))
				return false;
		}
	}
	group.apply(it);
	for (int32 i = 0; i < MAX_ITEM_RDM_OPT; ++i) {
		if (i < option_count ? it.option[i].id <= 0 :
			(it.option[i].id || it.option[i].value || it.option[i].param))
			return false;
	}
	return true;
}

bool sql_text(Sql* sql, size_t column, std::string& out) {
	char* value = nullptr;
	size_t length = 0;
	if (Sql_GetData(sql, column, &value, &length) != SQL_SUCCESS || !value)
		return false;
	out.assign(value, length);
	return true;
}

bool sql_one(Sql* sql, std::string& out) {
	const bool ok = Sql_NumRows(sql) == 1 && Sql_NextRow(sql) == SQL_SUCCESS && sql_text(sql, 0, out);
	Sql_FreeResult(sql);
	return ok;
}

std::string receipt_filter(const map_session_data& sd, const s_need_vicious_mind_session& ctx) {
	std::ostringstream out;
	out << " WHERE id=" << ctx.receipt << " AND token='" << ctx.token << "' AND account_id=" <<
		sd.status.account_id << " AND char_id=" << sd.status.char_id;
	return out.str();
}

bool transactional_tables(Sql* sql, const std::string& char_table, const std::string& inventory_table) {
	std::string count;
	return Sql_Query(sql, "SELECT COUNT(*) FROM information_schema.TABLES WHERE TABLE_SCHEMA=DATABASE() "
		"AND TABLE_NAME IN ('%s','%s','need_vicious_mind_reroll') AND ENGINE='InnoDB'",
		char_table.c_str(), inventory_table.c_str()) == SQL_SUCCESS && sql_one(sql, count) && count == "3";
}

void append_options(std::ostringstream& query, const struct item& it, const char* separator) {
	for (int32 i = 0; i < MAX_ITEM_RDM_OPT; ++i) {
		query << separator << "option_id" << i << "=" << it.option[i].id
			<< separator << "option_val" << i << "=" << it.option[i].value
			<< separator << "option_parm" << i << "=" << static_cast<int32>(it.option[i].param);
	}
}

int64 stored_item_id(Sql* sql, const std::string& table, uint32 cid, const struct item& it) {
	std::ostringstream query;
	query << "SELECT id, (nameid=" << it.nameid << " AND amount=" << it.amount
		<< " AND equip=" << it.equip << " AND identify=" << static_cast<int32>(it.identify)
		<< " AND refine=" << static_cast<int32>(it.refine) << " AND attribute=" << static_cast<int32>(it.attribute)
		<< " AND expire_time=" << it.expire_time << " AND favorite=" << static_cast<int32>(it.favorite)
		<< " AND bound=" << static_cast<int32>(it.bound) << " AND equip_switch=" << it.equipSwitch
		<< " AND enchantgrade=" << static_cast<int32>(it.enchantgrade);

	for (int32 i = 0; i < MAX_SLOTS; ++i)
		query << " AND card" << i << "=" << it.card[i];

	append_options(query, it, " AND ");
	query << ") FROM \x60" << table << "\x60 WHERE char_id=" << cid << " AND unique_id=" << it.unique_id << " FOR UPDATE";

	if (Sql_QueryStr(sql, query.str().c_str()) != SQL_SUCCESS)
		return -1;
	std::string id, match;
	const bool found = Sql_NumRows(sql) == 1 && Sql_NextRow(sql) == SQL_SUCCESS &&
		sql_text(sql, 0, id) && sql_text(sql, 1, match) && match == "1";
	Sql_FreeResult(sql);
	return found ? strtoll(id.c_str(), nullptr, 10) : 0;
}

bool receipt_tables(Sql* sql, const std::string& receipt, std::string& char_table, std::string& inventory_table) {
	if (Sql_Query(sql, "SELECT char_table, inventory_table FROM need_vicious_mind_reroll%s "
		"AND result='prepared' FOR UPDATE", receipt.c_str()) != SQL_SUCCESS)
		return false;
	const bool ok = Sql_NumRows(sql) == 1 && Sql_NextRow(sql) == SQL_SUCCESS &&
		sql_text(sql, 0, char_table) && sql_text(sql, 1, inventory_table) &&
		need_vicious_mind_table(char_table) && need_vicious_mind_table(inventory_table);
	Sql_FreeResult(sql);
	return ok;
}

void mark_rejected(const std::string& receipt, const std::string& reason) {
	sql_connection sql(map_vicious_mind_sql(), Sql_Free);
	if (sql)
		Sql_Query(sql.get(), "UPDATE need_vicious_mind_reroll SET result='rejected', "
			"detail='%s', completed_at=CURRENT_TIMESTAMP(6)%s AND result='prepared'",
			reason.c_str(), receipt.c_str());
}

result persist(map_session_data& sd, const s_need_vicious_mind_session& ctx, const struct item& after) {
	sql_connection sql(map_vicious_mind_sql(), Sql_Free);
	const uint32 cid = sd.status.char_id;
	const std::string receipt = receipt_filter(sd, ctx);
	const std::string pending = detail(ctx, &after, "awaiting_commit");
	std::string flush_policy;
	if (!sql || !need_vicious_mind_lock(sql.get(), cid) ||
		Sql_QueryStr(sql.get(), "SELECT @@innodb_flush_log_at_trx_commit") != SQL_SUCCESS ||
		!sql_one(sql.get(), flush_policy) || flush_policy != "1" ||
		Sql_QueryStr(sql.get(), "SET SESSION innodb_lock_wait_timeout=2") != SQL_SUCCESS ||
		// Keep the attempted inputs even if a crash rolls back the asset transaction.
		Sql_Query(sql.get(), "UPDATE need_vicious_mind_reroll SET detail='%s'%s AND result='prepared'",
			pending.c_str(), receipt.c_str()) != SQL_SUCCESS || Sql_NumRowsAffected(sql.get()) != 1 ||
		Sql_QueryStr(sql.get(), "START TRANSACTION") != SQL_SUCCESS)
		return unavailable;

	// Closing this non-reconnecting connection rolls back every pre-COMMIT exit.
	std::string char_table, inventory_table, zeny;
	if (!receipt_tables(sql.get(), receipt, char_table, inventory_table))
		return unavailable;
	if (Sql_Query(sql.get(), "SELECT zeny FROM \x60%s\x60 WHERE char_id=%u AND account_id=%u AND online=1 FOR UPDATE",
		char_table.c_str(), cid, sd.status.account_id) != SQL_SUCCESS)
		return unavailable;
	if (!sql_one(sql.get(), zeny) || zeny != std::to_string(sd.status.zeny))
		return persisted_zeny_differs;

	std::vector<uint32> ids;
	for (const auto& selected : ctx.selected) {
		const int64 id = stored_item_id(sql.get(), inventory_table, cid, selected.snapshot);
		if (id < 0)
			return unavailable;
		if (id == 0 || id > UINT32_MAX)
			return persisted_inventory_differs;
		ids.push_back(static_cast<uint32>(id));
	}

	// The SELECTs above pin table metadata until COMMIT or disconnect.
	if (!transactional_tables(sql.get(), char_table, inventory_table))
		return unavailable;

	std::ostringstream update;
	update << "UPDATE \x60" << inventory_table << "\x60 SET ";
	for (int32 i = 0; i < MAX_ITEM_RDM_OPT; ++i) {
		if (i)
			update << ", ";
		update << "option_id" << i << "=" << after.option[i].id
			<< ", option_val" << i << "=" << after.option[i].value
			<< ", option_parm" << i << "=" << static_cast<int32>(after.option[i].param);
	}
	const auto& target = ctx.selected.front().snapshot;
	update << " WHERE id=" << ids.front() << " AND char_id=" << cid << " AND unique_id=" << target.unique_id;

	const bool options_changed = memcmp(target.option, after.option, sizeof(target.option)) != 0;
	if (Sql_QueryStr(sql.get(), update.str().c_str()) != SQL_SUCCESS ||
		(options_changed && Sql_NumRowsAffected(sql.get()) != 1))
		return unavailable;
	for (size_t i = 1; i < ids.size(); ++i) {
		if (Sql_Query(sql.get(), "DELETE FROM \x60%s\x60 WHERE id=%u AND char_id=%u AND unique_id=%" PRIu64,
			inventory_table.c_str(), ids[i], cid, ctx.selected[i].snapshot.unique_id) != SQL_SUCCESS ||
			Sql_NumRowsAffected(sql.get()) != 1)
			return unavailable;
	}

	if (Sql_Query(sql.get(), "UPDATE \x60%s\x60 SET zeny=zeny-%d WHERE char_id=%u",
		char_table.c_str(), ctx.zeny, cid) != SQL_SUCCESS ||
		(ctx.zeny != 0 && Sql_NumRowsAffected(sql.get()) != 1))
		return unavailable;

	const std::string entry = detail(ctx, &after, "committed");
	if (Sql_Query(sql.get(), "UPDATE need_vicious_mind_reroll SET result='success', detail='%s', "
		"completed_at=CURRENT_TIMESTAMP(6)%s AND result='prepared'", entry.c_str(), receipt.c_str()) != SQL_SUCCESS ||
		Sql_NumRowsAffected(sql.get()) != 1)
		return unavailable;

	if (Sql_QueryStr(sql.get(), "COMMIT") == SQL_SUCCESS)
		return success;

	// A lost COMMIT reply is ambiguous. Reacquiring the same lock on a new
	// connection waits for the old SQL session (and its COMMIT) to finish.
	sql.reset();
	sql.reset(map_vicious_mind_sql());
	std::string outcome;
	if (!sql || !need_vicious_mind_lock(sql.get(), cid) ||
		Sql_Query(sql.get(), "SELECT result FROM need_vicious_mind_reroll%s", receipt.c_str()) != SQL_SUCCESS ||
		!sql_one(sql.get(), outcome))
		return reload_required;
	if (outcome == "success")
		return success;
	return outcome == "prepared" ? unavailable : reload_required;
}

void force_reload(map_session_data& sd) {
	sd.vicious_mind_reload_required = true;
	set_eof(sd.fd);
}

bool publish(map_session_data& sd, const s_need_vicious_mind_session& ctx, const struct item& after) {
	// The map event loop has not yielded since final validation. Materials
	// are unequipped, so pc_delitem has no unequip script to run.
	for (size_t i = 1; i < ctx.selected.size(); ++i) {
		if (pc_delitem(&sd, ctx.selected[i].index, 1, 0, 0, LOG_TYPE_ENCHANT) != 0)
			return false;
	}
	if (pc_payzeny(&sd, ctx.zeny, LOG_TYPE_ENCHANT) != 0)
		return false;

	const int32 index = ctx.selected.front().index;
	auto& target = sd.inventory.u.items_inventory[index];
	log_pick_pc(&sd, LOG_TYPE_ENCHANT, -1, &target);
	memcpy(target.option, after.option, sizeof(target.option));
	log_pick_pc(&sd, LOG_TYPE_ENCHANT, 1, &target);
	clif_delitem(sd, index, 1, 0);
	clif_additem(&sd, index, 1, 0);
	return true;
}

} // namespace

void need_vicious_mind_clear_session(const script_state* st, map_session_data& sd) {
	if (sd.vicious_mind_reroll && sd.vicious_mind_reroll->script_id == st->id)
		sd.vicious_mind_reroll.reset();
}

int32 need_vicious_mind_list(script_state* st, map_session_data& sd, bool material) {
	if (!player_ready(*st, sd))
		return unavailable;
	if (!material) {
		sd.vicious_mind_reroll = std::make_shared<s_need_vicious_mind_session>();
		sd.vicious_mind_reroll->script_id = st->id;
		sd.vicious_mind_reroll->npc_id = st->oid;
	}
	const auto ctx = sd.vicious_mind_reroll;
	if (!ctx || ctx->script_id != st->id || ctx->serial || (material && ctx->selected.empty()))
		return changed;

	ctx->rows.clear();
	for (int32 i = 0; i < MAX_INVENTORY; ++i) {
		if (!eligible(sd, i, material))
			continue;
		const auto& it = sd.inventory.u.items_inventory[i];
		if (std::any_of(ctx->selected.begin(), ctx->selected.end(),
			[&](const auto& pick) { return pick.snapshot.unique_id == it.unique_id; }))
			continue;
		const int32 row = static_cast<int32>(ctx->rows.size());
		ctx->rows.push_back({i, it});
		setd_sub_num(st, &sd, ".@vm_id", row, it.nameid, nullptr);
		setd_sub_num(st, &sd, ".@vm_refine", row, it.refine, nullptr);
		setd_sub_num(st, &sd, ".@vm_slot", row, i + 1, nullptr);
		setd_sub_str(st, &sd, ".@vm_option_list$", row, options(it, false).c_str(), nullptr);
	}
	// Give freshly obtained weapons a normal save while the player chooses
	// equipment. The final barrier still drains the save and verifies the
	// persisted rows and Zeny. Saving here also preserves the final check for
	// changes that happen during selection.
	if (!material && !ctx->rows.empty() && chrif_isconnected())
		chrif_save(&sd, CSAVE_INVENTORY | CSAVE_CART);

	return static_cast<int32>(ctx->rows.size());
}

int32 need_vicious_mind_select(script_state* st, map_session_data& sd, int32 row, bool material) {
	const auto ctx = sd.vicious_mind_reroll;
	if (!player_ready(*st, sd) || !ctx || ctx->script_id != st->id || ctx->serial ||
		row < 0 || static_cast<size_t>(row) >= ctx->rows.size() ||
		material != !ctx->selected.empty() || ctx->selected.size() >= max_materials + 1)
		return changed;

	const auto& pick = ctx->rows[row];
	if (!unchanged(sd, pick, material) || std::any_of(ctx->selected.begin(), ctx->selected.end(),
		[&](const auto& other) { return other.snapshot.unique_id == pick.snapshot.unique_id; }))
		return changed;
	ctx->selected.push_back(pick);
	ctx->rows.clear();
	return success;
}

void need_vicious_mind_before_save(map_session_data& sd) {
	if (auto& ctx = sd.vicious_mind_reroll; ctx && ctx->serial)
		ctx->saved_after_barrier = true;
}

bool need_vicious_mind_waiting_for_save(const map_session_data& sd, int32 npc_id) {
	const auto& ctx = sd.vicious_mind_reroll;
	return ctx && ctx->npc_id == npc_id && ctx->serial != 0;
}

void need_vicious_mind_barrier_ack(uint32 aid, uint32 cid, uint32 serial, uint64 receipt, const char* token) {
	auto* sd = map_id2sd(aid);
	if (!sd || sd->status.char_id != cid)
		return;

	const auto ctx = sd->vicious_mind_reroll;
	if (!ctx || !ctx->serial || ctx->serial != serial || ctx->acknowledged)
		return;
	const std::string uuid(token, 36);
	if (receipt && uuid.find_first_not_of("0123456789abcdef-") == std::string::npos) {
		ctx->receipt = receipt;
		ctx->token = uuid;
	}
	ctx->acknowledged = true;
}

int32 need_vicious_mind_begin(script_state* st, map_session_data& sd, int32 count, int32 zeny) {
	const auto ctx = sd.vicious_mind_reroll;
	if (!player_ready(*st, sd) || !ctx || ctx->script_id != st->id || ctx->serial)
		return unavailable;

	auto reject = [&](result reason, const char* message) {
		audit(sd, *ctx, nullptr, "rejected", message);
		return reason;
	};
	ctx->zeny = zeny;
	if (count < 1 || count > max_materials || zeny < 0 || zeny > MAX_ZENY ||
		ctx->selected.size() != static_cast<size_t>(count + 1))
		return reject(changed, "selection_or_config");
	if (sd.status.zeny < zeny)
		return reject(no_zeny, "insufficient_zeny");

	static uint32 sequence = 0;
	if (++sequence == 0)
		++sequence;
	ctx->serial = sequence;
	ctx->deadline = gettick() + barrier_timeout;
	if (!chrif_vicious_mind_barrier(sd, ctx->serial))
		return reject(unavailable, "char_server_disconnected");
	return success;
}

int32 need_vicious_mind_finish(script_state* st, map_session_data& sd) {
	const auto ctx = sd.vicious_mind_reroll;
	if (!ctx || ctx->script_id != st->id || !ctx->serial)
		return unavailable;
	if (!ctx->acknowledged && DIFF_TICK(gettick(), ctx->deadline) < 0)
		return waiting;

	// Consume the confirmation before attempting SQL. A duplicate menu packet
	// or late acknowledgement has no operation to resume.
	sd.vicious_mind_reroll.reset();
	const auto reject = [&](result reason, const char* message, const struct item* rolled = nullptr) {
		audit(sd, *ctx, rolled, "rejected", message);
		if (ctx->receipt)
			mark_rejected(receipt_filter(sd, *ctx), detail(*ctx, rolled, message));
		return reason;
	};
	if (!ctx->receipt || !chrif_isconnected())
		return reject(unavailable, "save_barrier_unavailable");
	if (!player_ready(*st, sd))
		return reject(changed, "player_state_changed");
	if (ctx->saved_after_barrier)
		return reject(not_saved, "save_after_barrier");
	if (sd.status.zeny < ctx->zeny)
		return reject(no_zeny, "insufficient_zeny");

	for (size_t i = 0; i < ctx->selected.size(); ++i) {
		if (!unchanged(sd, ctx->selected[i], i != 0))
			return reject(changed, "inventory_changed");
	}
	const auto& target = ctx->selected.front();
	const auto group = drop_group(*sd.inventory_data[target.index]);
	struct item after = target.snapshot;
	if (!group || !roll(*group, after))
		return reject(bad_options, "invalid_drop_options");

	const result outcome = persist(sd, *ctx, after);
	if (outcome == reload_required) {
		audit(sd, *ctx, &after, "indeterminate", "commit_reply_lost");
		force_reload(sd);
		return reload_required;
	}
	if (outcome == persisted_zeny_differs)
		return reject(not_saved, "persisted_zeny_differs", &after);
	if (outcome == persisted_inventory_differs)
		return reject(not_saved, "persisted_inventory_differs", &after);
	if (outcome != success)
		return reject(outcome, "database_rejected", &after);

	audit(sd, *ctx, &after, "success", "committed");
	if (!publish(sd, *ctx, after)) {
		audit(sd, *ctx, &after, "reloading", "memory_sync_failed");
		force_reload(sd);
		return reload_required;
	}
	setd_sub_str(st, &sd, ".@vm_result$", 0, options(after, false).c_str(), nullptr);
	return success;
}
