// Included from script.cpp in the approved 2026-11-26 game source.
namespace {
constexpr uint32 donation_balance_max = 2147483647;
constexpr t_itemid donation_gum = 12412;

bool donation_flag() {
	const char* value = std::getenv("NEED_DONATION_FINAL");
	return value != nullptr && strcmp(value, "1") == 0;
}

std::string donation_sql_value(const std::string& sql) {
	std::string result;
	if (Sql_QueryStr(mmysql_handle, sql.c_str()) == SQL_SUCCESS && Sql_NextRow(mmysql_handle) == SQL_SUCCESS) {
		char* value = nullptr;
		Sql_GetData(mmysql_handle, 0, &value, nullptr);
		if (value) result = value;
	}
	Sql_FreeResult(mmysql_handle);
	return result;
}

bool donation_ready() {
	return donation_flag() && chrif_isconnected() &&
		donation_sql_value("SELECT enabled FROM need_donation_native.control WHERE id=1 AND "
			"(SELECT COUNT(*) FROM information_schema.tables WHERE TABLE_SCHEMA=DATABASE() AND "
			"TABLE_NAME IN ('char','inventory','acc_reg_num') AND ENGINE='InnoDB')=3") == "1";
}

std::string donation_owner(const map_session_data& sd) {
	return "account_id=" + std::to_string(sd.status.account_id) + " AND char_id=" +
		std::to_string(sd.status.char_id);
}

bool donation_can_claim(map_session_data& sd) {
	return sd.fd > 0 && sd.state.active && !pc_cant_act2(&sd) &&
		!sd.state.changemap && !sd.state.warping && !sd.state.autotrade &&
		need_donation_armed.find(sd.status.char_id) == need_donation_armed.end();
}

void donation_refuse(const std::string& where) {
	Sql_QueryStr(mmysql_handle, ("UPDATE need_donation_native.request SET state='refused'" + where).c_str());
}

struct donation_item_plan {
	bool permitted = false;
	uint32 stack = 0;
	bool guid = false;
};

donation_item_plan donation_plan(const map_session_data& sd, t_itemid key, uint32 quantity) {
	auto data = item_db.find(key);
	if (!data || quantity == 0 || quantity > MAX_AMOUNT || data->flag.autoequip)
		return {};
	if ((uint64)sd.weight + (uint64)data->weight * quantity > sd.max_weight)
		return {};
	if (data->stack.inventory && quantity > data->stack.amount)
		return {};
	const bool stackable = itemdb_isstackable2(data.get()) && !data->flag.guid;
	if (!stackable && quantity != 1)
		return {};
	bool blank = false;
	for (uint16 i = 0; i < MAX_INVENTORY; ++i) {
		const auto& item = sd.inventory.u.items_inventory[i];
		if (item.nameid == 0 && i < sd.status.inventory_slots)
			blank = true;
		if (!stackable || item.nameid != key || item.bound || item.expire_time || item.unique_id ||
			std::any_of(std::begin(item.card), std::end(item.card), [](auto card) { return card != 0; }))
			continue;
		const uint32 limit = data->stack.inventory ? data->stack.amount : MAX_AMOUNT;
		if (i >= sd.status.inventory_slots || item.amount <= 0 || (uint32)item.amount + quantity > std::min((uint32)MAX_AMOUNT, limit))
			return {};
		return {true, (uint32)item.amount, false};
	}
	return {blank, 0, !stackable};
}

std::string donation_inventory(const map_session_data& sd) {
	std::vector<std::string> rows;
	for (const auto& item : sd.inventory.u.items_inventory) {
		if (!item.nameid || item.amount <= 0)
			continue;
		std::string row = std::to_string(item.nameid);
		auto field = [&](auto value) { row += "," + std::to_string(value); };
		field(item.amount); field(item.equip); field(item.bound); field(item.expire_time); field(item.unique_id);
		for (auto card : item.card) field(card);
		rows.push_back(std::move(row));
	}
	std::sort(rows.begin(), rows.end());
	std::string joined;
	for (const auto& row : rows) {
		if (!joined.empty()) joined += "|";
		joined += row;
	}
	return joined;
}

bool donation_id(const std::string& id) {
	return id.size() == 32 && id.find_first_not_of("0123456789abcdef") == std::string::npos;
}

int64 donation_game_balance(const map_session_data& sd, const std::string& kind) {
	if (kind == "cash") return sd.cashPoints;
	if (kind == "zeny") return sd.status.zeny;
	return 0;
}
}

BUILDIN_FUNC(need_donation_ready) {
	script_pushint(st, donation_ready());
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(need_donation_queue) {
	map_session_data* sd = nullptr;
	std::string id;
	if (script_rid2sd(sd) && donation_ready()) {
		const std::string kind = script_getstr(st, 2);
		const int64 requested = script_getnum(st, 3), selected = script_getnum(st, 4), tier = script_getnum(st, 5);
		const auto balance = donation_game_balance(*sd, kind);
		int64 capacity = 0;
		if ((kind == "cash" || kind == "zeny") && selected == 0 && tier == 0 && requested > 0 &&
			balance >= 0 && balance <= donation_balance_max) {
			capacity = donation_balance_max - balance;
		} else if (requested > 0 && requested <= MAX_AMOUNT && selected >= 0 && selected <= UINT32_MAX &&
			((kind == "egg" && selected > 0 && tier == 0 && requested <= MAX_AMOUNT / 30) ||
			 (kind == "gum" && selected == 0 && tier == 0) ||
			 (kind == "mileage" && selected > 0 && tier > 0 && requested == 1))) {
			const auto units = kind == "egg" ? 30 * requested : requested;
			if (donation_plan(*sd, kind == "gum" ? donation_gum : (t_itemid)selected, units).permitted)
				capacity = units;
		}
		const bool status = kind == "status" && requested == 0 && selected == 0 && tier >= 0;
		if ((status || (capacity > 0 && donation_can_claim(*sd))) &&
			(kind == "egg" || status || requested <= capacity)) {
			id = donation_sql_value("SELECT LOWER(REPLACE(UUID(),'-',''))");
			if (!donation_id(id) || Sql_Query(mmysql_handle,
				"INSERT INTO need_donation_native.request SET account_id=%u,char_id=%u,id='%s',kind='%s',requested=%" PRId64
				",selected_item=%" PRId64 ",milestone=%" PRId64 ",live_balance=%" PRId64 ",capacity=%" PRId64,
				sd->status.account_id, sd->status.char_id, id.c_str(), kind.c_str(), requested, selected, tier, balance, capacity) != SQL_SUCCESS)
				id.clear();
		}
	}
	script_pushstrcopy(st, id.c_str());
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(need_donation_reply) {
	map_session_data* sd = nullptr;
	const std::string id = script_getstr(st, 2);
	std::string value;
	if (script_rid2sd(sd) && donation_ready() && donation_id(id))
		value = donation_sql_value("SELECT IF(kind='status',COALESCE(status_text,state),state) FROM "
			"need_donation_native.request WHERE id='" + id + "' AND " + donation_owner(*sd));
	script_pushstrcopy(st, value.c_str());
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(need_donation_claim) {
	map_session_data* sd = nullptr;
	const std::string id = script_getstr(st, 2);
	bool armed = false;
	if (script_rid2sd(sd) && donation_ready() && donation_id(id)) {
		const std::string where = " WHERE id='" + id + "' AND " + donation_owner(*sd) +
			" AND state='offered' AND deadline>=NOW(6)";
		if (!donation_can_claim(*sd)) {
			donation_refuse(where);
			script_pushint(st, 0);
			return SCRIPT_CMD_SUCCESS;
		}
		const auto payload = donation_sql_value("SELECT CONCAT_WS(' ',kind,grant_amount,grant_item,live_balance)"
			" FROM need_donation_native.request" + where);
		std::istringstream input(payload);
		std::string kind;
		uint32 quantity = 0, item = 0;
		int64 previous = -1;
		if (input >> kind >> quantity >> item >> previous && quantity > 0) {
			donation_item_plan plan;
			bool valid = false;
			if (kind == "cash" || kind == "zeny") {
				const auto current = donation_game_balance(*sd, kind);
				valid = item == 0 && current == previous && current >= 0 && current + (int64)quantity <= donation_balance_max;
			} else if (kind == "egg" || kind == "gum" || kind == "mileage") {
				plan = donation_plan(*sd, item, quantity);
				valid = plan.permitted;
			}
			if (valid) {
				const std::string update = "UPDATE need_donation_native.request SET state='armed',"
					" inventory_sha=SHA2('" + donation_inventory(*sd) + "',256),"
					" stack_amount=" + std::to_string(plan.stack) + ",needs_guid=" + (plan.guid ? "1" : "0") + where;
				armed = Sql_QueryStr(mmysql_handle, update.c_str()) == SQL_SUCCESS && Sql_NumRowsAffected(mmysql_handle) == 1;
			}
			if (!armed)
				donation_refuse(where);
		}
		if (armed) {
			need_donation_armed[sd->status.char_id] = id;
			set_eof(sd->fd); // Ordinary final save arrives before the char-side reward transaction.
		}
	}
	script_pushint(st, armed);
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(need_donation_cancel) {
	map_session_data* sd = nullptr;
	const std::string id = script_getstr(st, 2);
	if (script_rid2sd(sd) && donation_ready() && donation_id(id))
		donation_refuse(" WHERE id='" + id + "' AND " + donation_owner(*sd) +
			" AND state='offered'");
	return SCRIPT_CMD_SUCCESS;
}
