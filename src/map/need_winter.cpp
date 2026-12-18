// Copyright (c) rAthena Dev Teams - Licensed under GNU GPL
// NEED Winter Festival 2026 - C++ side. See need_winter.hpp for the scope.
//
// Policy references (md/winter_festival_2026, G2 request):
//   D-04/D-05  hunting coin 4% / ornament 1% (special periods x1.5 = 6% / 1.5%), independent single rolls,
//              roller = highest damage dealer (the halloween target test, +-30 boundary included),
//              recipient = the existing world drop coin party Even Share (P-2 A / P-3 A: no new filter,
//              no redistribution, an inventory failure loses the drop like the coins do).
//   D-08/D-10  special period: EXP +100%, normal drop +50%, winter currency x1.5. Community burning
//              (D-11/D-12) comes from mapreg written by npc/NEED/winter/need_winter_burn.txt.
//              Normal drop: multiplied INSIDE the existing rounding of mob_getdroprate, the existing
//              90% cap and its exception stay (P-10 A). EXP: final monster kill EXP x (100+p)/100.
//   D-07       event costumes: normal drop x1.05 while worn, at most once, ACTIVE only.
//   D-18       event boss damage = real damage of the player and of the units the damage log already
//              credits to the player (homunculus, mercenary, pet, elemental, summoned mob).
// Every switch is fail-safe: need_winter_enable off, or the halloween event still on, means OFF.

#include "need_winter.hpp"

#include <cstring>
#include <ctime>
#include <unordered_map>

#include <common/random.hpp>
#include <common/showmsg.hpp>
#include <common/socket.hpp>
#include <common/sql.hpp>
#include <common/timer.hpp>
#include <common/utilities.hpp>
#include <common/utils.hpp>

#include "battle.hpp"
#include "instance.hpp"
#include "itemdb.hpp"
#include "log.hpp"
#include "map.hpp"
#include "mapreg.hpp"
#include "mob.hpp"
#include "need_event_hunt.hpp"
#include "pc.hpp"
#include "script.hpp"

namespace {

constexpr int32 NEED_WINTER_RATE_SCALE = 10000;
constexpr int32 NEED_WINTER_ACTIVITY_BUCKET_MS = 5000;

// mapreg names (npc/NEED/winter/need_winter_core.txt owns them).
struct s_need_winter_regs {
	int64 test_offset = 0;
	int64 halloween_on = 0;
	int64 halt_hunt = 0;
	int64 halt_burn = 0;
	int64 halt_special = 0;
	int64 halt_costume = 0;
	int64 cb_exp = 0;
	int64 cb_drop = 0;
	int64 cb_end = 0;
};
s_need_winter_regs reg_uid;

int64 need_winter_reg(int64& uid, const char* name) {
	if (uid == 0)
		uid = add_str(name);
	return mapreg_readreg(uid);
}

bool log_checked = false;
bool log_available = false;

struct s_need_winter_boss_entry {
	int64 damage = 0;
	int64 last_bucket = -1;
	int32 buckets = 0;
};

struct s_need_winter_boss_track {
	t_tick start = 0;
	std::unordered_map<uint32, s_need_winter_boss_entry> rows;
};

std::unordered_map<int32, s_need_winter_boss_track> boss_tracks;

bool need_winter_excluded_item(t_itemid nameid) {
	return nameid == 399990 || nameid == 674 || nameid == 677 ||
		nameid == static_cast<t_itemid>(battle_config.need_winter_coin_item_id) ||
		nameid == static_cast<t_itemid>(battle_config.need_winter_ornament_item_id);
}

bool need_winter_wears_event_costume(map_session_data* sd) {
	if (battle_config.need_winter_costume_first_id <= 0 || battle_config.need_winter_costume_last_id < battle_config.need_winter_costume_first_id)
		return false;

	static const equip_index slots[] = { EQI_COSTUME_HEAD_TOP, EQI_COSTUME_HEAD_MID, EQI_COSTUME_HEAD_LOW, EQI_COSTUME_GARMENT };
	for (equip_index slot : slots) {
		int16 index = sd->equip_index[slot];
		if (index < 0)
			continue;
		t_itemid nameid = sd->inventory.u.items_inventory[index].nameid;
		if (nameid >= static_cast<t_itemid>(battle_config.need_winter_costume_first_id) &&
			nameid <= static_cast<t_itemid>(battle_config.need_winter_costume_last_id))
			return true;
	}
	return false;
}

// Burning percent for normal drops / EXP. Special periods take priority; the community burning is
// read from mapreg (the script pauses it during special periods and keeps its end time across restarts).
int32 need_winter_burn_percent(int64 now, e_need_winter_phase phase, bool exp) {
	if (need_winter_reg(reg_uid.halt_burn, "$NEED_WT_HALT_BURN") != 0)
		return 0;

	if (phase == NEED_WINTER_ACTIVE && need_winter_special_period(now)) {
		if (need_winter_reg(reg_uid.halt_special, "$NEED_WT_HALT_SPECIAL") != 0)
			return 0;
		return exp ? battle_config.need_winter_special_exp_bonus : battle_config.need_winter_special_drop_bonus;
	}

	if (phase != NEED_WINTER_ACTIVE && phase != NEED_WINTER_CLAIM)
		return 0;
	if (now >= need_winter_reg(reg_uid.cb_end, "$NEED_WT_CB_END"))
		return 0;

	int64 percent = exp ? need_winter_reg(reg_uid.cb_exp, "$NEED_WT_CB_EXP") : need_winter_reg(reg_uid.cb_drop, "$NEED_WT_CB_DROP");
	return static_cast<int32>(cap_value(percent, static_cast<int64>(0), static_cast<int64>(100)));
}

// Gives one won hunt item and logs it. Party Even Share exactly like the world drop coins.
void need_winter_hunt_give(map_session_data* roller, mob_data* md, t_itemid item_id, int32 rate) {
	map_session_data* recipient = nullptr;
	char reference[64];
	snprintf(reference, sizeof(reference), "mob:%d@%s", md->mob_id, map_getmapdata(md->m) != nullptr ? map_getmapdata(md->m)->name : "");

	char detail[96];
	if (need_world_drop_give_event_item(roller, item_id, 1, LOG_TYPE_PICKDROP_MONSTER, recipient)) {
		snprintf(detail, sizeof(detail), "rate=%d roller=%u", rate, roller->status.char_id);
		need_winter_log(recipient, "GRANT", "HUNT", item_id, 1, reference, detail);
	} else {
		snprintf(detail, sizeof(detail), "rate=%d inventory_full", rate);
		need_winter_log(roller, "LOST", "HUNT", item_id, 0, reference, detail);
	}
}

}  // namespace

int64 need_winter_now() {
	int64 now = static_cast<int64>(time(nullptr));
	if (battle_config.need_winter_test_clock != 0)
		now += need_winter_reg(reg_uid.test_offset, "$NEED_WT_TEST_OFFSET");
	return now;
}

e_need_winter_phase need_winter_phase(int64 now) {
	if (battle_config.need_winter_enable == 0)
		return NEED_WINTER_OFF;
	// Two events must never run at once: while halloween is on, winter stays OFF.
	if (need_winter_reg(reg_uid.halloween_on, "$NEED_HALLOWEEN_EVENT_ON") != 0)
		return NEED_WINTER_OFF;
	if (now < battle_config.need_winter_active_start)
		return NEED_WINTER_PRE;
	if (now < battle_config.need_winter_claim_start)
		return NEED_WINTER_ACTIVE;
	if (now < battle_config.need_winter_closed_at)
		return NEED_WINTER_CLAIM;
	return NEED_WINTER_CLOSED;
}

bool need_winter_special_period(int64 now) {
	return (now >= battle_config.need_winter_xmas_start && now < battle_config.need_winter_xmas_end) ||
		(now >= battle_config.need_winter_newyear_start && now < battle_config.need_winter_newyear_end);
}

void need_winter_hunt_on_kill(map_session_data* roller, mob_data* md, int32 type) {
	if (roller == nullptr || md == nullptr || battle_config.need_winter_enable == 0)
		return;

	const int64 now = need_winter_now();
	if (need_winter_phase(now) != NEED_WINTER_ACTIVE)
		return;
	if (need_winter_reg(reg_uid.halt_hunt, "$NEED_WT_HALT_HUNT") != 0)
		return;
	if (!need_event_hunt_normal_field_target(roller, md, type, battle_config.need_winter_hunt_level_difference))
		return;

	int32 coin_rate = battle_config.need_winter_coin_rate;
	int32 ornament_rate = battle_config.need_winter_ornament_rate;
	// D-08: the special period raises only the two winter currencies (x1.5). Community burning never does.
	if (need_winter_special_period(now) && need_winter_reg(reg_uid.halt_burn, "$NEED_WT_HALT_BURN") == 0 &&
		need_winter_reg(reg_uid.halt_special, "$NEED_WT_HALT_SPECIAL") == 0) {
		coin_rate = static_cast<int32>(static_cast<int64>(coin_rate) * battle_config.need_winter_special_currency_rate / NEED_WINTER_RATE_SCALE);
		ornament_rate = static_cast<int32>(static_cast<int64>(ornament_rate) * battle_config.need_winter_special_currency_rate / NEED_WINTER_RATE_SCALE);
	}

	// Independent single rolls; never one per party member (D-04).
	if (coin_rate > 0 && rnd_chance<int32>(coin_rate, NEED_WINTER_RATE_SCALE))
		need_winter_hunt_give(roller, md, static_cast<t_itemid>(battle_config.need_winter_coin_item_id), coin_rate);
	if (ornament_rate > 0 && rnd_chance<int32>(ornament_rate, NEED_WINTER_RATE_SCALE))
		need_winter_hunt_give(roller, md, static_cast<t_itemid>(battle_config.need_winter_ornament_item_id), ornament_rate);
}

double need_winter_drop_factor(map_session_data* sd, const item_data& item) {
	if (sd == nullptr || battle_config.need_winter_enable == 0)
		return 1.0;
	if (item.type == IT_CARD || need_winter_excluded_item(item.nameid))
		return 1.0;

	const int64 now = need_winter_now();
	const e_need_winter_phase phase = need_winter_phase(now);
	if (phase != NEED_WINTER_ACTIVE && phase != NEED_WINTER_CLAIM)
		return 1.0;

	double factor = 1.0;
	const int32 burn = need_winter_burn_percent(now, phase, false);
	if (burn > 0)
		factor *= (100 + burn) / 100.;

	// D-07: +5% relative, ACTIVE only, never more than once however many event costumes are worn.
	if (phase == NEED_WINTER_ACTIVE && need_winter_reg(reg_uid.halt_costume, "$NEED_WT_HALT_COSTUME") == 0 &&
		need_winter_wears_event_costume(sd))
		factor *= battle_config.need_winter_costume_drop_rate / static_cast<double>(NEED_WINTER_RATE_SCALE);

	return factor;
}

void need_winter_apply_exp(map_session_data* sd, block_list* src, t_exp* base_exp, t_exp* job_exp) {
	if (sd == nullptr || src == nullptr || src->type != BL_MOB || battle_config.need_winter_enable == 0)
		return;
	if (need_winter_is_boss_map(src->m))
		return;

	const int64 now = need_winter_now();
	const int32 burn = need_winter_burn_percent(now, need_winter_phase(now), true);
	if (burn <= 0)
		return;

	if (base_exp != nullptr && *base_exp > 0)
		*base_exp = cap_value(static_cast<t_exp>(*base_exp * ((100 + burn) / 100.)), static_cast<t_exp>(1), MAX_EXP);
	if (job_exp != nullptr && *job_exp > 0)
		*job_exp = cap_value(static_cast<t_exp>(*job_exp * ((100 + burn) / 100.)), static_cast<t_exp>(1), MAX_EXP);
}

bool need_winter_is_boss_map(int16 m) {
	if (battle_config.need_winter_boss_instance_id <= 0)
		return false;
	const map_data* mapdata = map_getmapdata(m);
	if (mapdata == nullptr || mapdata->instance_id <= 0)
		return false;
	std::shared_ptr<s_instance_data> idata = rathena::util::umap_find(instances, static_cast<int32>(mapdata->instance_id));
	return idata != nullptr && idata->id == battle_config.need_winter_boss_instance_id;
}

void need_winter_boss_log_damage(mob_data* md, uint32 char_id, int64 damage) {
	if (boss_tracks.empty() || md == nullptr || char_id == 0 || damage <= 0)
		return;
	auto it = boss_tracks.find(md->id);
	if (it == boss_tracks.end())
		return;

	s_need_winter_boss_entry& entry = it->second.rows[char_id];
	entry.damage += damage;
	const int64 bucket = DIFF_TICK(gettick(), it->second.start) / NEED_WINTER_ACTIVITY_BUCKET_MS;
	if (bucket != entry.last_bucket) {
		entry.last_bucket = bucket;
		entry.buckets++;
	}
}

int32 need_winter_boss_ledger(int32 gid, int32 mode, std::vector<s_need_winter_boss_row>& rows, int32& tracked_seconds) {
	rows.clear();
	tracked_seconds = 0;

	switch (mode) {
		case 0:
			boss_tracks[gid] = s_need_winter_boss_track{};
			boss_tracks[gid].start = gettick();
			return 1;
		case 1: {
			auto it = boss_tracks.find(gid);
			if (it == boss_tracks.end())
				return -1;
			tracked_seconds = static_cast<int32>(DIFF_TICK(gettick(), it->second.start) / 1000);
			for (const auto& row : it->second.rows)
				rows.push_back({ row.first, row.second.damage, row.second.buckets * (NEED_WINTER_ACTIVITY_BUCKET_MS / 1000) });
			return static_cast<int32>(rows.size());
		}
		case 2:
			return boss_tracks.erase(gid) > 0 ? 1 : 0;
		default:
			return -1;
	}
}

void need_winter_log(map_session_data* sd, const char* action, const char* source, t_itemid item_id, int32 amount, const char* reference, const char* detail) {
	if (mmysql_handle == nullptr || battle_config.need_winter_log_enable == 0)
		return;
	if (!log_checked) {
		log_checked = true;
		log_available = (SQL_SUCCESS == Sql_QueryStr(mmysql_handle, "SELECT `id` FROM `need_winter_event_log` LIMIT 0"));
		Sql_FreeResult(mmysql_handle);
		if (!log_available)
			ShowWarning("NeedWinter: table `need_winter_event_log` not found; C++ event log disabled (sql-files/need_winter_2026.sql).\n");
	}
	if (!log_available)
		return;

	char ip[16] = "";
	uint32 account_id = 0, char_id = 0;
	char map_name[MAP_NAME_LENGTH_EXT] = "";
	if (sd != nullptr) {
		need_event_hunt_client_ip(sd, ip);
		account_id = sd->status.account_id;
		char_id = sd->status.char_id;
		if (map_getmapdata(sd->m) != nullptr)
			safestrncpy(map_name, map_getmapdata(sd->m)->name, sizeof(map_name));
	}

	char esc_ip[sizeof(ip) * 2 + 1], esc_map[sizeof(map_name) * 2 + 1], esc_action[64], esc_source[64], esc_ref[160], esc_detail[256];
	Sql_EscapeStringLen(mmysql_handle, esc_ip, ip, strnlen(ip, sizeof(ip)));
	Sql_EscapeStringLen(mmysql_handle, esc_map, map_name, strnlen(map_name, sizeof(map_name)));
	Sql_EscapeStringLen(mmysql_handle, esc_action, action, strnlen(action, 24));
	Sql_EscapeStringLen(mmysql_handle, esc_source, source, strnlen(source, 24));
	Sql_EscapeStringLen(mmysql_handle, esc_ref, reference != nullptr ? reference : "", reference != nullptr ? strnlen(reference, 64) : 0);
	Sql_EscapeStringLen(mmysql_handle, esc_detail, detail != nullptr ? detail : "", detail != nullptr ? strnlen(detail, 120) : 0);

	if (SQL_ERROR == Sql_Query(mmysql_handle,
		"INSERT INTO `need_winter_event_log` (`epoch`,`account_id`,`char_id`,`ip`,`action`,`source`,`item_id`,`amount`,`map`,`reference_id`,`detail`) "
		"VALUES (%" PRId64 ",%u,%u,'%s','%s','%s',%u,%d,'%s','%s','%s')",
		need_winter_now(), account_id, char_id, esc_ip, esc_action, esc_source, item_id, amount, esc_map, esc_ref, esc_detail))
		Sql_ShowDebug(mmysql_handle);
}

void need_winter_init() {
	log_checked = false;
	log_available = false;
	boss_tracks.clear();
	if (battle_config.need_winter_enable != 0) {
		for (int32 id : { battle_config.need_winter_coin_item_id, battle_config.need_winter_ornament_item_id }) {
			if (!item_db.exists(static_cast<t_itemid>(id)))
				ShowError("NeedWinter: item %d does not exist; the winter hunt drop of it will fail.\n", id);
		}
	}
}

void need_winter_final() {
	boss_tracks.clear();
	log_checked = false;
	log_available = false;
}
