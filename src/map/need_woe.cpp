// Copyright (c) rAthena Dev Teams - Licensed under GNU GPL
// NEED WoE 2.0 test season - see need_woe.hpp.

#include "need_woe.hpp"

#include <algorithm>
#include <chrono>
#include <cinttypes>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <common/random.hpp>
#include <common/showmsg.hpp>
#include <common/socket.hpp>
#include <common/sql.hpp>
#include <common/strlib.hpp>
#include <common/utils.hpp>

#include "battle.hpp"
#include "chrif.hpp"
#include "clif.hpp"
#include "guild.hpp"
#include "itemdb.hpp"
#include "log.hpp"
#include "map.hpp"
#include "mob.hpp"
#include "need_event_hunt.hpp"
#include "npc.hpp"
#include "pc.hpp"
#include "pc_groups.hpp"
#include "script.hpp"
#include "status.hpp"

#include "need_woe_strings.inc"

int16 need_woe_only_m = -1;

namespace {

constexpr int64 KST_OFFSET = 9 * 3600;
constexpr int64 DAY_SEC = 86400;
constexpr int32 MAX_ZONES = 16;
constexpr int32 MAX_CASTLES = 16;
constexpr int32 MAX_ROUNDS = 16;              // 16 bits per reward in the account marker
constexpr int32 MARKER_SLOTS = 8;             // one account variable per week, reused after 8 weeks
constexpr int64 CLAIM_DAYS = 7 * (MARKER_SLOTS - 1);
constexpr int32 TICK_MS = 100;
constexpr int64 FLUSH_MS = 10 * 1000;
constexpr int64 FAMILY_MS = 60 * 1000;        // an approval during the siege works after a minute at most
constexpr unsigned long COLOR_OK = 0x00FF88;
constexpr unsigned long COLOR_INFO = 0xFFFF66;
constexpr unsigned long COLOR_WARN = 0xFF8866;

struct s_zone {
	int32 id = 0, x1 = 0, y1 = 0, x2 = 0, y2 = 0;
};

struct s_castle {
	std::string map;
	std::string out_map;       // where characters without a guild are sent
	int32 out_x = 0, out_y = 0;
	std::vector<s_zone> zones; // defense zones
};

struct s_config {
	int64 weekday = -1;        // 0 = Sunday
	int64 start = -1;          // seconds of the KST day
	int64 interval = 0;        // seconds in the castle (summed up) that earn one reward
	int64 count = 0;           // rewards per siege; the siege lasts interval * count
	int64 zone_stay = 0;
	int64 confirm = 0;
	int64 combat_window = 0;
	int64 cash = -1;
	int64 box_item = 0;
	int64 box_amount = -1;
	int64 no_bonus = 1;
	int64 pick_lead = 0;       // seconds before the start at which the castle of the week is drawn
	std::vector<s_castle> castles;
};

/// What an account has collected since its last reward. Breaks do not reset it.
struct s_record {
	int32 round = 0;           // rewards earned in this siege = index of the one being collected
	uint32 char_id = 0;
	uint32 guild_id = 0;
	int64 stay = 0;            // ms
	int64 zone = 0;            // ms, only while guild_id owns the castle
	uint8 contrib = 0;
	uint8 confirm = NEED_WOE_CONFIRM_NONE;
	int64 deadline = 0;        // epoch ms
	uint32 ip = 0;             // client address while collecting; 0 = not seen since the restart
	uint32 order = 0;          // who started first (two accounts of one address in the same tick)
	bool ip_told = false;
	bool dirty = false;
};

s_config cfg_new, cfg;
bool committed = false;
bool castles_ready = false;
bool running = false;
bool restart_event = false;
bool sql_checked = false;
bool sql_ok = false;

s_castle castle;               // castle of the week; map is empty while none is chosen
int32 picked_date = 0;         // siege date `castle` belongs to
int64 pick_retry = 0;          // real ms of the next try after a database error

int32 siege_date = 0;          // yyyymmdd (KST)
int64 siege_start = 0;         // epoch ms
int64 last_ms = 0;
int64 last_flush = 0;
uint32 last_owner = 0;
uint32 last_order = 0;
int32 finished_date = 0;       // the siege of this date is over in this process

std::unordered_map<uint32, s_record> records;          // account id -> progress in this siege
std::unordered_map<uint32, uint32> ip_owner;           // client address -> the one account it is rewarded for in this siege
std::unordered_map<uint32, std::pair<bool, int64>> family; // account id -> in the approved family list, checked at (real ms)
std::unordered_map<uint32, int64> fighting;            // account id -> last fight (epoch ms)
std::unordered_set<uint32> unpaid;                     // accounts with a reward that did not fit
std::vector<std::string> sql_retry;
int32 support_src = 0;

int64 test_base_real = 0;
int64 test_base_virtual = 0;
int64 test_speed = 1;

int64 real_ms() {
	return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

bool test_mode() {
	return battle_config.need_woe_test != 0;
}

int64 now_ms() {
	const int64 real = real_ms();
	if (test_mode() && test_base_real != 0)
		return test_base_virtual + (real - test_base_real) * test_speed;
	return real;
}

int64 floor_div(int64 a, int64 b) {
	int64 q = a / b;
	if (a % b != 0 && (a < 0) != (b < 0))
		--q;
	return q;
}

int64 kst_day(int64 epoch) {
	return floor_div(epoch + KST_OFFSET, DAY_SEC);
}

// Days since 1970-01-01 -> yyyymmdd (proleptic Gregorian).
int32 day_to_date(int64 day) {
	day += 719468;
	const int64 era = floor_div(day, 146097);
	const int64 doe = day - era * 146097;
	const int64 yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	const int64 doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	const int64 mp = (5 * doy + 2) / 153;
	const int64 d = doy - (153 * mp + 2) / 5 + 1;
	const int64 m = mp < 10 ? mp + 3 : mp - 9;
	const int64 y = yoe + era * 400 + (m <= 2 ? 1 : 0);
	return static_cast<int32>(y * 10000 + m * 100 + d);
}

int64 date_to_day(int32 date) {
	int64 y = date / 10000;
	const int64 m = (date / 100) % 100;
	const int64 d = date % 100;
	y -= m <= 2 ? 1 : 0;
	const int64 era = floor_div(y, 400);
	const int64 yoe = y - era * 400;
	const int64 doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
	const int64 doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
	return era * 146097 + doe - 719468;
}

int64 siege_length_ms() {
	return cfg.interval * cfg.count * 1000;
}

int64 siege_end() {
	return siege_start + siege_length_ms();
}

/// Siege of the KST day of now. Returns true when now is inside [start, end).
bool in_siege(int64 now, int64& day, int64& start) {
	day = kst_day(floor_div(now, 1000));
	start = (day * DAY_SEC - KST_OFFSET + cfg.start) * 1000;
	return (day + 4) % 7 == cfg.weekday && now >= start && now < start + siege_length_ms();
}

int64 next_siege_start(int64 now) {
	for (int64 day = kst_day(floor_div(now, 1000)), i = 0; i < 8; ++i, ++day) {
		const int64 start = (day * DAY_SEC - KST_OFFSET + cfg.start) * 1000;
		if ((day + 4) % 7 == cfg.weekday && start > now)
			return start;
	}
	return 0;
}

int32 lang_of(const map_session_data* sd) {
	return sd->need_lang == NEED_LANG_EN ? 1 : 0;
}

void tell(map_session_data* sd, unsigned long color, const char* const text[2], ...) {
	char buf[CHAT_SIZE_MAX];
	va_list ap;
	va_start(ap, text);
	vsnprintf(buf, sizeof(buf), text[lang_of(sd)], ap);
	va_end(ap);
	clif_messagecolor(sd, color, buf, true, SELF);
}

void clock_text(int64 ms, char out[16]) {
	const int64 sec = floor_div(ms, 1000) + KST_OFFSET;
	const int64 tod = sec - floor_div(sec, DAY_SEC) * DAY_SEC;
	safesnprintf(out, 16, "%02d:%02d:%02d", static_cast<int32>(tod / 3600), static_cast<int32>(tod / 60 % 60), static_cast<int32>(tod % 60));
}

const s_castle* find_castle(const std::string& map) {
	for (const s_castle& c : cfg.castles) {
		if (c.map == map)
			return &c;
	}
	return nullptr;
}

uint32 castle_owner() {
	std::shared_ptr<guild_castle> gc = castle_db.mapname2gc(castle.map.c_str());
	return gc != nullptr ? static_cast<uint32>(gc->guild_id) : 0;
}

bool friendly(uint32 a, uint32 b) {
	return a != 0 && b != 0 && (a == b || guild_isallied(static_cast<int32>(a), static_cast<int32>(b)));
}

bool in_zone(const map_session_data* sd) {
	for (const s_zone& z : castle.zones) {
		if (sd->x >= z.x1 && sd->x <= z.x2 && sd->y >= z.y1 && sd->y <= z.y2)
			return true;
	}
	return false;
}

bool is_fighting(uint32 account_id, int64 now) {
	const auto it = fighting.find(account_id);
	return it != fighting.end() && now - it->second <= cfg.combat_window * 1000;
}

//------------------------------------------------------------
// SQL
//------------------------------------------------------------
bool sql_ready() {
	if (mmysql_handle == nullptr)
		return false;
	if (!sql_checked) {
		sql_checked = true;
		sql_ok = SQL_SUCCESS == Sql_QueryStr(mmysql_handle, "SELECT `siege_date` FROM `need_woe_round` LIMIT 0");
		Sql_FreeResult(mmysql_handle);
		if (sql_ok) {
			sql_ok = SQL_SUCCESS == Sql_QueryStr(mmysql_handle, "SELECT `id` FROM `need_woe_log` LIMIT 0");
			Sql_FreeResult(mmysql_handle);
		}
		if (sql_ok) {
			sql_ok = SQL_SUCCESS == Sql_QueryStr(mmysql_handle, "SELECT `siege_date` FROM `need_woe_rotation` LIMIT 0");
			Sql_FreeResult(mmysql_handle);
		}
		if (sql_ok) {
			sql_ok = SQL_SUCCESS == Sql_QueryStr(mmysql_handle, "SELECT `siege_date` FROM `need_woe_ip` LIMIT 0");
			Sql_FreeResult(mmysql_handle);
		}
		if (!sql_ok)
			ShowError("NeedWoe: tables `need_woe_round` / `need_woe_log` / `need_woe_rotation` / `need_woe_ip` not found; the siege will not start (sql-files/need_woe2_2026.sql).\n");
	}
	return sql_ok;
}

/// Runs a write now, or keeps it for the next flush when the database refuses it.
void sql_write(const std::string& query) {
	if (SQL_ERROR == Sql_QueryStr(mmysql_handle, query.c_str())) {
		Sql_ShowDebug(mmysql_handle);
		if (sql_retry.size() < 1000)
			sql_retry.push_back(query);
	}
}

void sql_retry_run() {
	if (sql_retry.empty())
		return;
	std::vector<std::string> list;
	list.swap(sql_retry);
	for (const std::string& q : list)
		sql_write(q);
}

/// state: 0 open, 1 not eligible, 2 entitled. A closed row is never opened again.
std::string row_values(int32 date, uint32 account_id, const s_record& r, int32 state, int32 reason, int64 now) {
	char buf[512];
	safesnprintf(buf, sizeof(buf), "(%d,%d,%u,%u,%u,%" PRId64 ",%" PRId64 ",%u,%u,%" PRId64 ",%d,%d,%d,%u,%d,%" PRId64 ",%" PRId64 ")",
		date, r.round + 1, account_id, r.char_id, r.guild_id, r.stay, r.zone, r.contrib, r.confirm, r.deadline, state, reason,
		state == 2 ? static_cast<int32>(cfg.cash) : 0, state == 2 ? static_cast<uint32>(cfg.box_item) : 0, state == 2 ? static_cast<int32>(cfg.box_amount) : 0,
		state != 0 ? floor_div(now, 1000) : 0, floor_div(now, 1000));
	return buf;
}

void write_rows(const std::vector<std::string>& rows) {
	if (rows.empty())
		return;
	std::string q = "INSERT INTO `need_woe_round` (`siege_date`,`interval_no`,`account_id`,`char_id`,`guild_id`,`stay_ms`,`zone_ms`,`contrib`,`confirm`,`confirm_deadline`,"
		"`state`,`reason`,`cash`,`box_item`,`box_amount`,`settled_at`,`updated_at`) VALUES ";
	for (size_t i = 0; i < rows.size(); ++i) {
		if (i != 0)
			q += ',';
		q += rows[i];
	}
	// `state` is assigned last: the other columns test the stored value.
	q += " ON DUPLICATE KEY UPDATE ";
	for (const char* col : { "char_id", "guild_id", "stay_ms", "zone_ms", "contrib", "confirm", "confirm_deadline", "reason", "cash", "box_item", "box_amount", "settled_at", "updated_at" }) {
		q += '`'; q += col; q += "`=IF(`state`=0,VALUES(`"; q += col; q += "`),`"; q += col; q += "`),";
	}
	q += "`state`=IF(`state`=0,VALUES(`state`),`state`)";
	sql_write(q);
}

void flush(int64 now) {
	last_flush = now;
	if (!sql_ready())
		return;
	sql_retry_run();
	std::vector<std::string> rows;
	for (auto& it : records) {
		if (!it.second.dirty)
			continue;
		it.second.dirty = false;
		if (it.second.round >= cfg.count)
			continue;
		rows.push_back(row_values(siege_date, it.first, it.second, 0, 0, now));
	}
	write_rows(rows);
}

/// Progress of the siege from the database (restart, or the switch was off for a while).
/// False on a database error: without it the reward numbers would start over.
bool load_records() {
	records.clear();
	ip_owner.clear();
	family.clear();
	if (SQL_ERROR == Sql_Query(mmysql_handle, "SELECT `ip`,`account_id` FROM `need_woe_ip` WHERE `siege_date`=%d", siege_date)) {
		Sql_ShowDebug(mmysql_handle);
		return false;
	}
	while (SQL_SUCCESS == Sql_NextRow(mmysql_handle)) {
		char* data[2] = {};
		for (int32 i = 0; i < 2; ++i)
			Sql_GetData(mmysql_handle, i, &data[i], nullptr);
		if (data[0] != nullptr && data[1] != nullptr)
			ip_owner[str2ip(data[0])] = strtoul(data[1], nullptr, 10);
	}
	Sql_FreeResult(mmysql_handle);
	if (SQL_ERROR == Sql_Query(mmysql_handle, "SELECT `account_id`,`interval_no`,`state`,`char_id`,`guild_id`,`stay_ms`,`zone_ms`,`contrib`,`confirm`,`confirm_deadline` FROM `need_woe_round` "
		"WHERE `siege_date`=%d ORDER BY `account_id`,`interval_no`", siege_date)) {
		Sql_ShowDebug(mmysql_handle);
		return false;
	}
	while (SQL_SUCCESS == Sql_NextRow(mmysql_handle)) {
		int64 v[10] = {};
		for (int32 i = 0; i < 10; ++i) {
			char* data = nullptr;
			Sql_GetData(mmysql_handle, i, &data, nullptr);
			v[i] = data != nullptr ? strtoll(data, nullptr, 10) : 0;
		}
		s_record r;
		r.char_id = static_cast<uint32>(v[3]);
		r.guild_id = static_cast<uint32>(v[4]);
		if (v[2] != 0) // closed: go on with the next one
			r.round = static_cast<int32>(v[1]);
		else {
			r.round = static_cast<int32>(v[1]) - 1;
			r.stay = v[5];
			r.zone = v[6];
			r.contrib = static_cast<uint8>(v[7]);
			r.confirm = static_cast<uint8>(v[8]);
			r.deadline = v[9];
		}
		records[static_cast<uint32>(v[0])] = r;
	}
	Sql_FreeResult(mmysql_handle);
	return true;
}

//------------------------------------------------------------
// Payment. The account variable (saved together with #CASHPOINTS and the inventory) decides
// what was paid; need_woe_round only says who is entitled and mirrors the result.
// value = yyyymmdd << 32 | cash bits << 16 | box bits
//------------------------------------------------------------
enum e_paid : int32 { PAID_CASH = 1, PAID_BOX = 2, LEFT_CASH = 4, LEFT_BOX = 8, EXPIRED = 16 };

int32 pay(map_session_data* sd, int32 date, int32 index, int32 cash, t_itemid box_item, int32 box_amount) {
	if (sd == nullptr || !sd->vars_ok || index < 0 || index >= MAX_ROUNDS)
		return LEFT_CASH | LEFT_BOX;

	char name[32];
	safesnprintf(name, sizeof(name), "#NEED_WOE_P%d", static_cast<int32>(floor_div(date_to_day(date), 7) % MARKER_SLOTS));
	const int64 uid = add_str(name);
	int64 value = pc_readaccountreg(sd, uid);
	const int64 stored = value >> 32;
	if (stored > date)
		return EXPIRED;
	if (stored != date)
		value = static_cast<int64>(date) << 32;

	const int64 cash_bit = 1LL << (16 + index);
	const int64 box_bit = 1LL << index;
	int32 result = 0;

	if (cash > 0 && (value & cash_bit) == 0) {
		if (cash <= MAX_CASHPOINT - sd->cashPoints) {
			pc_getcash(sd, cash, 0, LOG_TYPE_SCRIPT);
			value |= cash_bit;
			result |= PAID_CASH;
		} else
			result |= LEFT_CASH;
	}
	if (box_item != 0 && box_amount > 0 && (value & box_bit) == 0) {
		struct item it = {};
		it.nameid = box_item;
		it.identify = 1;
		if (item_db.exists(box_item) && pc_additem(sd, &it, box_amount, LOG_TYPE_SCRIPT) == ADDITEM_SUCCESS) {
			value |= box_bit;
			result |= PAID_BOX;
		} else
			result |= LEFT_BOX;
	}
	if ((result & (PAID_CASH | PAID_BOX)) != 0) {
		pc_setaccountreg(sd, uid, value);
		chrif_save(sd, CSAVE_NORMAL | CSAVE_INVENTORY);
	}
	return result;
}

void mirror_paid(uint32 account_id, int32 date, int32 index, int32 result) {
	if ((result & (PAID_CASH | PAID_BOX)) == 0)
		return;
	const long long at = static_cast<long long>(floor_div(now_ms(), 1000));
	char buf[384];
	safesnprintf(buf, sizeof(buf), "UPDATE `need_woe_round` SET %s%s%s WHERE `siege_date`=%d AND `interval_no`=%d AND `account_id`=%u",
		(result & PAID_CASH) != 0 ? ("`cash_paid_at`=" + std::to_string(at)).c_str() : "",
		(result & PAID_CASH) != 0 && (result & PAID_BOX) != 0 ? "," : "",
		(result & PAID_BOX) != 0 ? ("`box_paid_at`=" + std::to_string(at)).c_str() : "",
		date, index + 1, account_id);
	sql_write(buf);
}

//------------------------------------------------------------
// Progress and rewards
//------------------------------------------------------------
enum e_reason : int32 {
	REASON_NONE = 0,
	REASON_GUILD = 1,
	REASON_STAY = 2,
	REASON_CONTRIB = 3,
	REASON_CONFIRM = 4,
	REASON_IP = 5,
};

/// Client address of the player, 0 when there is no connection.
uint32 ip_of(const map_session_data* sd) {
	return sd->fd > 0 && session_isActive(sd->fd) ? session[sd->fd]->client_addr : 0;
}

/// Operator approved family (@needfamily, the list shared by all NEED contents): only the account limit applies.
/// A broken list means "no family", like in the other contents. Asked only when the address is taken.
bool is_family(uint32 account_id) {
	const int64 now = real_ms();
	auto& entry = family[account_id];
	if (entry.second != 0 && now - entry.second < FAMILY_MS)
		return entry.first;
	entry = { false, now };
	if (SQL_ERROR == Sql_Query(mmysql_handle, "SELECT 1 FROM `need_summer_attendance_family_member` `m` JOIN `need_summer_attendance_family_group` `g` "
		"ON `g`.`event_id`=`m`.`event_id` AND `g`.`family_group_id`=`m`.`family_group_id` "
		"WHERE `m`.`event_id`=%u AND `m`.`account_id`=%u AND `m`.`active`=1 AND `g`.`active`=1 LIMIT 1", NEED_FAMILY_GLOBAL_EVENT_ID, account_id)) {
		Sql_ShowDebug(mmysql_handle);
		return false;
	}
	entry.first = SQL_SUCCESS == Sql_NextRow(mmysql_handle);
	Sql_FreeResult(mmysql_handle);
	return entry.first;
}

/// One client address is rewarded for one account per siege: the first that earns a reward. Approved families are exempt.
bool ip_taken(uint32 ip, uint32 account_id) {
	const auto it = ip_owner.find(ip);
	return ip != 0 && it != ip_owner.end() && it->second != account_id && !is_family(account_id);
}

/// Stored before the reward, so that a restart in the middle of the siege does not open the address again.
void take_ip(uint32 ip, uint32 account_id) {
	if (!ip_owner.emplace(ip, account_id).second)
		return;
	char buf[160];
	safesnprintf(buf, sizeof(buf), "INSERT IGNORE INTO `need_woe_ip` (`siege_date`,`ip`,`account_id`) VALUES (%d,'%u.%u.%u.%u',%u)", siege_date, CONVIP(ip), account_id);
	sql_write(buf);
}

void tell_ip(map_session_data* sd, s_record& r) {
	if (r.ip_told)
		return;
	r.ip_told = true;
	tell(sd, COLOR_WARN, NW_S_SAME_IP);
}

int32 judge(const s_record& r, bool guild_ok) {
	if (!guild_ok || r.guild_id == 0)
		return REASON_GUILD;
	if (r.stay < cfg.interval * 1000)
		return REASON_STAY;
	if (r.contrib != 0 || r.confirm == NEED_WOE_CONFIRM_DONE)
		return REASON_NONE;
	return r.confirm == NEED_WOE_CONFIRM_NONE ? REASON_CONTRIB : REASON_CONFIRM;
}

/// Is the character of the record still in the guild it was counted for?
bool still_in_guild(uint32 account_id, const s_record& r) {
	map_session_data* sd = map_id2sd(account_id);
	if (sd != nullptr && sd->status.char_id == r.char_id)
		return sd->status.guild_id != 0 && static_cast<uint32>(sd->status.guild_id) == r.guild_id;
	uint32 guild_id = 0;
	if (SQL_ERROR == Sql_Query(mmysql_handle, "SELECT `guild_id` FROM `char` WHERE `char_id`=%u", r.char_id)) {
		Sql_ShowDebug(mmysql_handle);
		return r.guild_id != 0;
	}
	if (SQL_SUCCESS == Sql_NextRow(mmysql_handle)) {
		char* data = nullptr;
		Sql_GetData(mmysql_handle, 0, &data, nullptr);
		guild_id = data != nullptr ? strtoul(data, nullptr, 10) : 0;
	}
	Sql_FreeResult(mmysql_handle);
	return guild_id != 0 && guild_id == r.guild_id;
}

/// Starts collecting for the next reward (or from zero again), the number of rewards stays.
void reset_progress(s_record& r, int64 stay = 0) {
	const int32 round = r.round;
	const uint32 char_id = r.char_id, guild_id = r.guild_id, ip = r.ip, order = r.order;
	const bool ip_told = r.ip_told;
	r = {};
	r.ip = ip;
	r.order = order;
	r.ip_told = ip_told;
	r.round = round;
	r.char_id = char_id;
	r.guild_id = guild_id;
	r.stay = stay;
	r.dirty = true;
}

/// Pays everyone who has the time and the participation. The surplus of a tick counts for the next reward.
void settle_ready(int64 at) {
	std::vector<std::string> rows;
	std::vector<std::pair<uint32, int32>> winners;
	std::vector<std::pair<uint32, uint32>> ready; // order, account id

	for (const auto& it : records) {
		// Without an address (restart, not back yet) the reward waits for the player.
		if (it.second.round < cfg.count && it.second.ip != 0 && judge(it.second, true) == REASON_NONE)
			ready.push_back({ it.second.order, it.first });
	}
	std::sort(ready.begin(), ready.end());
	for (const auto& entry : ready) {
		const uint32 account_id = entry.second;
		s_record& r = records[account_id];
		if (!still_in_guild(account_id, r)) {
			reset_progress(r);
			continue;
		}
		if (ip_taken(r.ip, account_id)) {
			reset_progress(r);
			if (map_session_data* sd = map_id2sd(account_id); sd != nullptr)
				tell_ip(sd, r);
			continue;
		}
		take_ip(r.ip, account_id);
		rows.push_back(row_values(siege_date, account_id, r, 2, REASON_NONE, at));
		winners.push_back({ account_id, r.round });
		const int64 surplus = r.stay - cfg.interval * 1000;
		++r.round;
		reset_progress(r, std::min(surplus, cfg.interval * 1000));
	}
	if (rows.empty())
		return;
	// The entitlement is stored before anything is paid.
	write_rows(rows);

	for (const auto& [account_id, index] : winners) {
		map_session_data* sd = map_id2sd(account_id);
		if (sd == nullptr)
			continue; // paid at the next login
		if (unpaid.count(account_id) != 0) {
			int32 cash = 0, boxes = 0;
			need_woe_claim(sd, cash, boxes);
		}
		const int32 result = pay(sd, siege_date, index, static_cast<int32>(cfg.cash), static_cast<t_itemid>(cfg.box_item), static_cast<int32>(cfg.box_amount));
		mirror_paid(account_id, siege_date, index, result);
		tell(sd, COLOR_OK, NW_S_PAID, static_cast<int32>(cfg.interval / 60), index + 1, (result & PAID_CASH) != 0 ? static_cast<int32>(cfg.cash) : 0, (result & PAID_BOX) != 0 ? static_cast<int32>(cfg.box_amount) : 0);
		if ((result & (LEFT_CASH | LEFT_BOX)) != 0) {
			unpaid.insert(account_id);
			tell(sd, COLOR_WARN, NW_S_LEFT);
		}
	}
}

/// End of the siege: what is left is not enough for another reward.
void close_records(int64 at) {
	std::vector<std::string> rows;

	settle_ready(at);
	for (auto& it : records) {
		s_record& r = it.second;
		if (r.round >= cfg.count)
			continue;
		if (r.confirm == NEED_WOE_CONFIRM_ASKED)
			r.confirm = NEED_WOE_CONFIRM_MISSED;
		const bool same_ip = ip_taken(r.ip, it.first);
		const int32 reason = same_ip ? REASON_IP : judge(r, true);
		rows.push_back(row_values(siege_date, it.first, r, 1, reason, at));
		if (same_ip)
			continue;
		map_session_data* sd = map_id2sd(it.first);
		if (sd == nullptr || r.stay < 1000)
			continue;
		const int32 sec = static_cast<int32>(r.stay / 1000);
		if (reason == REASON_STAY)
			tell(sd, COLOR_INFO, NW_S_END_STAY, sec / 60, sec % 60, static_cast<int32>(cfg.interval / 60));
		else
			tell(sd, COLOR_INFO, NW_S_END_CONTRIB, static_cast<int32>(cfg.interval / 60));
	}
	write_rows(rows);
	int64 rewards = 0;
	for (const auto& it : records)
		rewards += it.second.round;
	ShowInfo("NeedWoe: siege %d closed: %" PRIuPTR " accounts, %" PRId64 " rewards.\n", siege_date, records.size(), rewards);
}

/// Rows a crash or a stop left open in a siege that is over by now.
void settle_stale(int64 now) {
	struct s_stale { int32 date; uint32 account_id; s_record r; };
	std::vector<s_stale> list;
	int64 day, start;
	const bool active = in_siege(now, day, start);
	const int32 date = day_to_date(day);

	if (SQL_ERROR == Sql_Query(mmysql_handle, "SELECT `siege_date`,`interval_no`,`account_id`,`char_id`,`guild_id`,`stay_ms`,`zone_ms`,`contrib`,`confirm`,`confirm_deadline` "
		"FROM `need_woe_round` WHERE `state`=0")) {
		Sql_ShowDebug(mmysql_handle);
		return;
	}
	while (SQL_SUCCESS == Sql_NextRow(mmysql_handle)) {
		int64 v[10] = {};
		for (int32 i = 0; i < 10; ++i) {
			char* data = nullptr;
			Sql_GetData(mmysql_handle, i, &data, nullptr);
			v[i] = data != nullptr ? strtoll(data, nullptr, 10) : 0;
		}
		if (active && v[0] == date)
			continue; // goes on, see load_records
		s_stale s = { static_cast<int32>(v[0]), static_cast<uint32>(v[2]), {} };
		s.r.round = static_cast<int32>(v[1]) - 1;
		s.r.char_id = static_cast<uint32>(v[3]);
		s.r.guild_id = static_cast<uint32>(v[4]);
		s.r.stay = v[5];
		s.r.zone = v[6];
		s.r.contrib = static_cast<uint8>(v[7]);
		s.r.confirm = static_cast<uint8>(v[8]);
		s.r.deadline = v[9];
		list.push_back(s);
	}
	Sql_FreeResult(mmysql_handle);

	std::vector<std::string> rows;
	for (s_stale& s : list) {
		if (s.r.confirm == NEED_WOE_CONFIRM_ASKED)
			s.r.confirm = NEED_WOE_CONFIRM_MISSED;
		const int32 reason = judge(s.r, still_in_guild(s.account_id, s.r));
		rows.push_back(row_values(s.date, s.account_id, s.r, reason == REASON_NONE ? 2 : 1, reason, now));
		if (reason == REASON_NONE)
			unpaid.insert(s.account_id);
	}
	write_rows(rows);
	if (!rows.empty())
		ShowInfo("NeedWoe: %" PRIuPTR " open records of finished sieges settled after a restart.\n", rows.size());
}

void note(map_session_data* sd, uint8 kind) {
	if (sd->status.guild_id == 0 || sd->m != need_woe_only_m || now_ms() >= siege_end())
		return;
	s_record& r = records[sd->status.account_id];
	if (r.round >= cfg.count || ip_taken(ip_of(sd), sd->status.account_id))
		return;
	if (r.guild_id != 0 && r.char_id == sd->status.char_id && r.guild_id != static_cast<uint32>(sd->status.guild_id))
		reset_progress(r);
	r.char_id = sd->status.char_id;
	r.guild_id = sd->status.guild_id;
	const bool first = r.contrib == 0;
	r.contrib |= kind;
	r.dirty = true;
	if (r.confirm == NEED_WOE_CONFIRM_ASKED) {
		r.confirm = NEED_WOE_CONFIRM_SUPERSEDED;
		tell(sd, COLOR_OK, NW_S_SUPERSEDED);
	} else if (first && judge(r, true) != REASON_NONE) // with the full time the reward follows in the next tick
		tell(sd, COLOR_OK, NW_S_CONTRIB, static_cast<int32>(cfg.interval / 60));
}

void check_owner(int64 now) {
	const uint32 owner = castle_owner();
	if (owner == last_owner)
		return;
	last_owner = owner;
	for (auto& it : records) {
		s_record& r = it.second;
		if (r.zone == 0 && r.confirm == NEED_WOE_CONFIRM_NONE)
			continue;
		r.zone = 0;
		r.dirty = true;
		if (r.confirm == NEED_WOE_CONFIRM_ASKED || r.confirm == NEED_WOE_CONFIRM_DONE) {
			r.confirm = NEED_WOE_CONFIRM_CANCELLED;
			if (map_session_data* sd = map_id2sd(it.first); sd != nullptr)
				tell(sd, COLOR_WARN, NW_S_CANCELLED);
		}
	}
	flush(now); // a crash must not bring a cancelled check back
}

void ask_confirm(map_session_data* sd, s_record& r, int64 now) {
	r.confirm = NEED_WOE_CONFIRM_ASKED;
	r.deadline = std::min(now + cfg.confirm * 1000, siege_end());
	r.dirty = true;
	char until[16];
	clock_text(r.deadline, until);
	tell(sd, COLOR_INFO, NW_S_ASK, until);
	char buf[CHAT_SIZE_MAX];
	safesnprintf(buf, sizeof(buf), NW_S_ASK_BIG[lang_of(sd)], until);
	clif_broadcast2(sd, buf, strlen(buf) + 1, 0xFFFF00, 0x190, 16, 0, 0, SELF);
}

void kick(map_session_data* sd) {
	tell(sd, COLOR_WARN, NW_S_NOGUILD);
	const uint16 index = mapindex_name2id(castle.out_map.c_str());
	if (index == 0 || pc_setpos(sd, index, castle.out_x, castle.out_y, CLR_TELEPORT) != SETPOS_OK)
		pc_setpos(sd, mapindex_name2id(sd->status.save_point.map), sd->status.save_point.x, sd->status.save_point.y, CLR_TELEPORT);
}

void tell_minute(map_session_data* sd, const s_record& r) {
	const int32 minutes = static_cast<int32>(r.stay / 60000);
	if (r.stay >= cfg.interval * 1000)
		tell(sd, COLOR_INFO, NW_S_MINUTE_FULL, minutes);
	else if (r.contrib != 0 || r.confirm == NEED_WOE_CONFIRM_DONE)
		tell(sd, COLOR_OK, NW_S_MINUTE_OK, minutes, static_cast<int32>((cfg.interval * 1000 - r.stay + 59999) / 60000));
	else
		tell(sd, COLOR_INFO, NW_S_MINUTE_NO, minutes);
}

/// Adds dt (ms) that ends at `at` to everyone who is there. Time outside or dead is a break: nothing is added, nothing is lost.
void accrue(int64 dt, int64 at) {
	std::vector<map_session_data*> kicks;
	const uint32 owner = last_owner;

	s_mapiterator* iter = mapit_getallusers();
	for (map_session_data* sd = reinterpret_cast<map_session_data*>(mapit_first(iter)); mapit_exists(iter); sd = reinterpret_cast<map_session_data*>(mapit_next(iter))) {
		const uint32 guild_id = static_cast<uint32>(sd->status.guild_id);
		const auto found = records.find(sd->status.account_id);
		// Left the guild (or joined another one): what was recorded for the old guild is void.
		if (found != records.end() && found->second.char_id == sd->status.char_id && found->second.guild_id != guild_id) {
			reset_progress(found->second);
			found->second.guild_id = guild_id;
			tell(sd, COLOR_WARN, NW_S_GUILD_LEFT);
		}
		if (sd->m != need_woe_only_m || !sd->state.active || sd->prev == nullptr)
			continue;
		if (guild_id == 0) {
			if (!pc_has_permission(sd, PC_PERM_WARP_ANYWHERE))
				kicks.push_back(sd);
			continue;
		}
		if (pc_isdead(sd) || sd->state.autotrade)
			continue;

		s_record& r = records[sd->status.account_id];
		if (r.round >= cfg.count)
			continue;
		if (r.char_id != sd->status.char_id) {
			// Another character of the account goes on with the record.
			if (r.guild_id != guild_id) {
				r.zone = 0;
				if (r.confirm == NEED_WOE_CONFIRM_ASKED || r.confirm == NEED_WOE_CONFIRM_DONE)
					r.confirm = NEED_WOE_CONFIRM_CANCELLED;
			}
			r.char_id = sd->status.char_id;
			r.guild_id = guild_id;
		}
		if (r.order == 0)
			r.order = ++last_order;
		if (const uint32 ip = ip_of(sd); ip != 0)
			r.ip = ip;
		if (ip_taken(r.ip, sd->status.account_id)) {
			// Another account of this address is already rewarded in this siege.
			if (r.stay != 0 || r.contrib != 0 || r.confirm != NEED_WOE_CONFIRM_NONE)
				reset_progress(r);
			tell_ip(sd, r);
			continue;
		}
		const int64 minutes = r.stay / 60000;
		r.stay += dt;
		// Time without participation is not saved up for later rewards.
		if (r.contrib == 0 && r.confirm != NEED_WOE_CONFIRM_DONE)
			r.stay = std::min(r.stay, cfg.interval * 1000);
		r.dirty = true;
		if (owner != 0 && owner == guild_id && in_zone(sd)) {
			r.zone += dt;
			// A missed or cancelled check starts the zone time over, then it is asked again.
			if (r.zone >= cfg.zone_stay * 1000 && r.contrib == 0 && r.confirm != NEED_WOE_CONFIRM_ASKED && r.confirm != NEED_WOE_CONFIRM_DONE && at < siege_end())
				ask_confirm(sd, r, at);
		}
		// Each full minute in the castle: progress for this player only. The reward has its own message.
		if (r.stay / 60000 > minutes && judge(r, true) != REASON_NONE && at < siege_end() && r.confirm != NEED_WOE_CONFIRM_ASKED)
			tell_minute(sd, r);
	}
	mapit_free(iter);

	for (auto& it : records) {
		s_record& r = it.second;
		if (r.confirm == NEED_WOE_CONFIRM_ASKED && at >= r.deadline) {
			r.confirm = NEED_WOE_CONFIRM_MISSED;
			r.zone = 0;
			r.dirty = true;
			if (map_session_data* sd = map_id2sd(it.first); sd != nullptr)
				tell(sd, COLOR_WARN, NW_S_MISSED, static_cast<int32>(cfg.zone_stay / 60));
		}
	}
	for (map_session_data* sd : kicks)
		kick(sd);
}

//------------------------------------------------------------
// Castle of the week. Every castle of the list is used once before one comes back.
// Only sieges that really started count as used.
//------------------------------------------------------------
void forget_castle() {
	castle = {};
	picked_date = 0;
}

/// Reads or draws the castle of `date`. False on a database error: no castle, no siege, tried again later.
bool pick_castle(int32 date, int64 now, bool& drawn) {
	struct s_row { int32 date; int32 cycle; std::string map; bool started; };
	std::vector<s_row> rows;

	drawn = false;
	if (cfg.castles.empty())
		return false;
	if (SQL_ERROR == Sql_Query(mmysql_handle, "SELECT `siege_date`,`cycle_no`,`map`,`started_at` FROM `need_woe_rotation` WHERE `siege_date`<=%d ORDER BY `siege_date` DESC LIMIT 100", date)) {
		Sql_ShowDebug(mmysql_handle);
		return false;
	}
	while (SQL_SUCCESS == Sql_NextRow(mmysql_handle)) {
		char* data[4] = {};
		for (int32 i = 0; i < 4; ++i)
			Sql_GetData(mmysql_handle, i, &data[i], nullptr);
		rows.push_back({ data[0] != nullptr ? atoi(data[0]) : 0, data[1] != nullptr ? atoi(data[1]) : 0, data[2] != nullptr ? data[2] : "", data[3] != nullptr && strtoll(data[3], nullptr, 10) != 0 });
	}
	Sql_FreeResult(mmysql_handle);

	// Already drawn (restart, or the switch was off for a while).
	for (const s_row& r : rows) {
		if (r.date != date)
			continue;
		if (const s_castle* c = find_castle(r.map); c != nullptr) {
			castle = *c;
			picked_date = date;
			return true;
		}
		if (r.started) {
			ShowError("NeedWoe: the siege of %d runs on '%s', which is not in the castle list any more.\n", date, r.map.c_str());
			return false;
		}
	}

	int32 cycle = 0;
	std::string last;
	std::unordered_set<std::string> used;
	for (const s_row& r : rows) {
		if (r.date == date || !r.started)
			continue;
		if (cycle == 0) {
			cycle = r.cycle;
			last = r.map;
		}
		if (r.cycle == cycle)
			used.insert(r.map);
	}
	std::vector<const s_castle*> list;
	for (const s_castle& c : cfg.castles) {
		if (used.count(c.map) == 0)
			list.push_back(&c);
	}
	if (cycle == 0)
		cycle = 1;
	if (list.empty()) { // all of them had their turn: next round, not with the castle of last week
		++cycle;
		for (const s_castle& c : cfg.castles) {
			if (cfg.castles.size() == 1 || c.map != last)
				list.push_back(&c);
		}
	}
	const s_castle& c = *list[rnd_value<size_t>(0, list.size() - 1)];
	if (SQL_ERROR == Sql_Query(mmysql_handle, "REPLACE INTO `need_woe_rotation` (`siege_date`,`cycle_no`,`map`,`picked_at`,`started_at`) VALUES (%d,%d,'%s',%" PRId64 ",0)",
		date, cycle, c.map.c_str(), floor_div(now, 1000))) {
		Sql_ShowDebug(mmysql_handle);
		return false;
	}
	castle = c;
	picked_date = date;
	drawn = true;
	ShowStatus("NeedWoe: castle of %d is '%s' (round %d, %" PRIuPTR " left before the draw).\n", date, castle.map.c_str(), cycle, list.size());
	return true;
}

/// From pick_lead before the start until the end of the siege there is a castle of the week.
void prepare_castle(int64 now) {
	const int64 day = kst_day(floor_div(now, 1000));
	const int32 date = day_to_date(day);
	const int64 start = (day * DAY_SEC - KST_OFFSET + cfg.start) * 1000;

	if ((day + 4) % 7 != cfg.weekday || now < start - cfg.pick_lead * 1000 || now >= start + siege_length_ms() || date == finished_date) {
		if (picked_date != 0)
			forget_castle();
		return;
	}
	if (picked_date == date || real_ms() < pick_retry)
		return;
	bool drawn = false;
	if (!pick_castle(date, now, drawn)) {
		forget_castle();
		pick_retry = real_ms() + 10 * 1000;
		return;
	}
	npc_event_do("need_woe_ctrl::OnCastleReady");
	if (drawn && now < start)
		npc_event_do("need_woe_ctrl::OnCastlePicked");
}

void stop_siege(bool settled) {
	running = false;
	records.clear();
	ip_owner.clear();
	fighting.clear();
	if (settled)
		finished_date = siege_date;
	guild_agit2_end();
	need_woe_only_m = -1;
	npc_event_do("need_woe_ctrl::OnSiegeEnd");
	ShowStatus("NeedWoe: siege %d ended.\n", siege_date);
	forget_castle();
}

/// (Re)starts WoE:SE so that the castle scripts run OnAgitStart2, also after @reloadscript.
void start_agit() {
	if (agit2_flag)
		agit2_flag = false;
	guild_agit2_start();
}

void start_siege(int64 now, int64 day, int64 start) {
	const int16 m = map_mapname2mapid(castle.map.c_str());
	if (m < 0 || castle_db.mapname2gc(castle.map.c_str()) == nullptr) {
		ShowError("NeedWoe: '%s' is not a castle on this map-server; siege not started.\n", castle.map.c_str());
		committed = false;
		return;
	}
	siege_date = day_to_date(day);
	if (real_ms() < pick_retry)
		return;
	if (!load_records()) {
		pick_retry = real_ms() + 10 * 1000;
		return;
	}
	sql_write("UPDATE `need_woe_rotation` SET `started_at`=" + std::to_string(floor_div(now, 1000)) + " WHERE `siege_date`=" + std::to_string(siege_date) + " AND `started_at`=0");
	siege_start = start;
	last_ms = now - start <= 5000 ? start : now; // the first tick is a moment after the start: whoever is there gets the full hour
	need_woe_only_m = m;
	fighting.clear();
	last_owner = castle_owner();
	const bool resumed = now - start > 60 * 1000;
	running = true;
	restart_event = false;
	start_agit();
	accrue(0, now); // sends characters without a guild out at once
	npc_event_do(resumed ? "need_woe_ctrl::OnSiegeResume" : "need_woe_ctrl::OnSiegeStart");
	ShowStatus("NeedWoe: siege %d on '%s' %s.\n", siege_date, castle.map.c_str(), resumed ? "resumed" : "started");
}

void advance(int64 now) {
	if (now <= last_ms) {
		last_ms = now;
		return;
	}
	// A stalled server or a clock jump is not participation.
	last_ms = std::max(last_ms, now - 5000 * (test_mode() ? test_speed : 1));
	const int64 until = std::min(now, siege_end());
	if (until > last_ms) {
		check_owner(until);
		accrue(until - last_ms, until);
	}
	last_ms = now;
	if (now >= siege_end()) {
		close_records(siege_end());
		stop_siege(true);
		return;
	}
	settle_ready(until);
	if (now - last_flush >= FLUSH_MS)
		flush(now);
}

TIMER_FUNC(need_woe_tick) {
	static int32 skip = 0;
	if (!test_mode() && ++skip % (1000 / TICK_MS) != 0)
		return 0;
	if (battle_config.need_woe_enable == 0 || !committed) {
		if (running) {
			flush(now_ms());
			stop_siege(false);
		} else if (picked_date != 0)
			forget_castle();
		return 0;
	}
	if (!castles_ready || !sql_ready())
		return 0;

	const int64 now = now_ms();
	static bool stale_done = false;
	if (!stale_done) {
		stale_done = true;
		settle_stale(now);
	}
	if (running) {
		if (restart_event) {
			restart_event = false;
			start_agit();
		}
		advance(now);
		return 0;
	}
	prepare_castle(now);
	int64 day, start;
	if (in_siege(now, day, start) && day_to_date(day) != finished_date && picked_date == day_to_date(day))
		start_siege(now, day, start);
	else if (!sql_retry.empty() && now - last_flush >= FLUSH_MS)
		flush(now);
	return 0;
}

map_session_data* player_of(block_list* bl) {
	if (bl == nullptr)
		return nullptr;
	return BL_CAST(BL_PC, battle_get_master(bl));
}

bool on_siege_map(const block_list* bl) {
	return running && bl != nullptr && bl->m == need_woe_only_m;
}

void support(map_session_data* ssd, map_session_data* tsd) {
	if (ssd == nullptr || tsd == nullptr || ssd == tsd || !friendly(ssd->status.guild_id, tsd->status.guild_id))
		return;
	if (is_fighting(tsd->status.account_id, now_ms()))
		note(ssd, NEED_WOE_SUPPORT);
}

} // namespace

//------------------------------------------------------------
// Hooks
//------------------------------------------------------------
void need_woe_note_damage(block_list* src, block_list* target, int32 hp, uint16 skill_id) {
	if (!on_siege_map(target) || src == nullptr || hp <= 0)
		return;
	map_session_data* ssd = player_of(src);
	if (ssd == nullptr || ssd->m != target->m || ssd->status.guild_id == 0)
		return;

	if (target->type == BL_MOB) {
		switch (reinterpret_cast<mob_data*>(target)->mob_id) {
			case MOBID_EMPERIUM:
			case MOBID_GUARDIAN_STONE1:
			case MOBID_GUARDIAN_STONE2:
			case 1905: // Barricade
			case 1899: // Guardian of the Guardian Stone
				break;
			default:
				return;
		}
		if (friendly(ssd->status.guild_id, castle_owner()))
			return;
		fighting[ssd->status.account_id] = now_ms();
		note(ssd, NEED_WOE_FACILITY);
		return;
	}

	map_session_data* tsd = player_of(target);
	if (tsd == nullptr || tsd == ssd || tsd->status.guild_id == 0 || friendly(ssd->status.guild_id, tsd->status.guild_id))
		return;
	const int64 now = now_ms();
	fighting[tsd->status.account_id] = now;
	switch (skill_id) { // Being hit is not an action of the one who is hit.
		case CR_REFLECTSHIELD:
		case MS_REFLECTSHIELD:
		case LG_REFLECTDAMAGE:
		case ST_REJECTSWORD:
			return;
		default:
			break;
	}
	fighting[ssd->status.account_id] = now;
	note(ssd, NEED_WOE_COMBAT);
}

void need_woe_note_status(block_list* src, block_list* target, bool debuff) {
	if (!on_siege_map(target) || src == nullptr || src == target)
		return;
	map_session_data* ssd = player_of(src);
	map_session_data* tsd = player_of(target);
	if (ssd == nullptr || tsd == nullptr || ssd == tsd || ssd->m != tsd->m || ssd->status.guild_id == 0 || tsd->status.guild_id == 0)
		return;
	if (friendly(ssd->status.guild_id, tsd->status.guild_id)) {
		if (!debuff)
			support(ssd, tsd);
		return;
	}
	if (debuff) {
		const int64 now = now_ms();
		fighting[tsd->status.account_id] = now;
		fighting[ssd->status.account_id] = now;
		note(ssd, NEED_WOE_COMBAT);
	}
}

void need_woe_note_cure(block_list* target) {
	if (support_src == 0 || !on_siege_map(target) || target->type != BL_PC)
		return;
	support(player_of(map_id2bl(support_src)), reinterpret_cast<map_session_data*>(target));
}

void need_woe_note_repair(map_session_data* sd) {
	if (sd != nullptr && on_siege_map(sd) && sd->status.guild_id != 0 && static_cast<uint32>(sd->status.guild_id) == castle_owner())
		note(sd, NEED_WOE_REPAIR);
}

bool need_woe_entry_blocked(map_session_data* sd, int16 m) {
	if (!running || m != need_woe_only_m || m < 0 || sd->status.guild_id != 0 || pc_has_permission(sd, PC_PERM_WARP_ANYWHERE))
		return false;
	if (sd->state.active)
		tell(sd, COLOR_WARN, NW_S_NOGUILD);
	return true;
}

need_woe_support_scope::need_woe_support_scope(block_list* src, block_list* target) {
	previous_src = support_src;
	if (!on_siege_map(target) || src == nullptr || src == target || target->type != BL_PC) {
		support_src = 0;
		return;
	}
	const status_data* st = status_get_status_data(*target);
	active = true;
	src_id = src->id;
	target_id = target->id;
	hp = st->hp;
	sp = st->sp;
	support_src = src->id;
}

need_woe_support_scope::~need_woe_support_scope() {
	support_src = previous_src;
	if (!active)
		return;
	map_session_data* tsd = map_id2sd(target_id);
	if (tsd == nullptr || !on_siege_map(tsd))
		return;
	const status_data* st = status_get_status_data(*tsd);
	if (st->hp > hp || st->sp > sp)
		support(player_of(map_id2bl(src_id)), tsd);
}

//------------------------------------------------------------
// Script side
//------------------------------------------------------------
bool need_woe_fit(map_session_data* sd, const std::vector<std::pair<t_itemid, int32>>& items) {
	int64 weight = sd->weight;
	int32 slots = 0;

	for (const auto& entry : items) {
		std::shared_ptr<item_data> id = item_db.find(entry.first);
		const int32 amount = entry.second;
		if (id == nullptr || amount <= 0 || amount > MAX_AMOUNT || (id->stack.inventory && amount > id->stack.amount))
			return false;
		weight += static_cast<int64>(id->weight) * amount;
		if (!itemdb_isstackable2(id.get()) || id->flag.guid) {
			slots += itemdb_isstackable2(id.get()) ? 1 : amount;
			continue;
		}
		const struct item plain = {};
		bool found = false;
		for (int32 i = 0; i < MAX_INVENTORY && !found; ++i) {
			const struct item& have = sd->inventory.u.items_inventory[i];
			if (have.nameid != entry.first || have.bound != 0 || have.expire_time != 0 || have.unique_id != 0 || memcmp(&have.card, &plain.card, sizeof(plain.card)) != 0)
				continue;
			found = true;
			if (i >= sd->status.inventory_slots || amount > MAX_AMOUNT - have.amount || (id->stack.inventory && amount > id->stack.amount - have.amount))
				return false;
		}
		if (!found)
			++slots;
	}
	if (weight > sd->max_weight)
		return false;

	int32 blank = 0;
	for (int32 i = 0; i < sd->status.inventory_slots && i < MAX_INVENTORY; ++i) {
		if (sd->inventory.u.items_inventory[i].nameid == 0)
			++blank;
	}
	return blank >= slots;
}

bool need_woe_config_set(const char* key, int64 value) {
	static const std::unordered_map<std::string, int64 s_config::*> keys = {
		{ "weekday", &s_config::weekday },
		{ "start", &s_config::start },
		{ "interval", &s_config::interval },
		{ "count", &s_config::count },
		{ "zone_stay", &s_config::zone_stay },
		{ "confirm", &s_config::confirm },
		{ "combat_window", &s_config::combat_window },
		{ "cash", &s_config::cash },
		{ "box_item", &s_config::box_item },
		{ "box_amount", &s_config::box_amount },
		{ "no_bonus", &s_config::no_bonus },
		{ "pick_lead", &s_config::pick_lead },
	};
	const auto it = keys.find(key);
	if (it == keys.end()) {
		ShowError("NeedWoe: unknown setting '%s'.\n", key);
		return false;
	}
	cfg_new.*(it->second) = value;
	return true;
}

bool need_woe_config_castle(const char* map, const char* out_map, int32 out_x, int32 out_y) {
	s_castle c;
	c.map = map;
	c.out_map = out_map;
	c.out_x = out_x;
	c.out_y = out_y;
	cfg_new.castles.push_back(c); // checked in need_woe_config_commit
	return map_mapname2mapid(map) >= 0;
}

bool need_woe_config_zone(int32 id, int32 x1, int32 y1, int32 x2, int32 y2) {
	if (cfg_new.castles.empty() || cfg_new.castles.back().zones.size() >= MAX_ZONES || x1 > x2 || y1 > y2) {
		ShowError("NeedWoe: defense zone %d is invalid.\n", id);
		return false;
	}
	cfg_new.castles.back().zones.push_back({ id, x1, y1, x2, y2 });
	return true;
}

namespace {
/// A bad castle must show up at boot, not on the evening it is drawn.
bool castles_ok(const std::vector<s_castle>& list) {
	std::unordered_set<std::string> seen;
	bool ok = !list.empty() && list.size() <= MAX_CASTLES;

	for (const s_castle& c : list) {
		if (map_mapname2mapid(c.map.c_str()) < 0 || castle_db.mapname2gc(c.map.c_str()) == nullptr || mapindex_name2id(c.out_map.c_str()) == 0 || c.zones.empty() || !seen.insert(c.map).second) {
			ShowError("NeedWoe: castle '%s' is not usable (map, castle DB, exit map, zones or listed twice).\n", c.map.c_str());
			ok = false;
		}
	}
	return ok;
}
} // namespace

bool need_woe_config_commit() {
	const s_config c = cfg_new;
	cfg_new = {};
	const bool ok = castles_ok(c.castles) && c.pick_lead >= 0 && c.pick_lead <= c.start && c.weekday >= 0 && c.weekday <= 6 && c.interval >= 10 && c.count >= 1 && c.count <= MAX_ROUNDS
		&& c.start >= 0 && c.start + c.interval * c.count <= DAY_SEC && c.zone_stay > 0 && c.zone_stay < c.interval
		&& c.confirm > 0 && c.combat_window > 0 && c.cash >= 0 && c.cash <= 1000000 && c.box_amount >= 0 && c.box_amount <= 100
		&& (c.box_amount == 0 || item_db.exists(static_cast<t_itemid>(c.box_item)));
	if (!ok) {
		ShowError("NeedWoe: invalid settings (npc/NEED/woe/need_woe_config.txt); %s.\n", committed ? "the previous ones stay" : "the siege stays off");
		return false;
	}
	if (running && (c.interval != cfg.interval || c.count != cfg.count || c.start != cfg.start || c.weekday != cfg.weekday
		|| std::none_of(c.castles.begin(), c.castles.end(), [](const s_castle& x) { return x.map == castle.map; }))) {
		ShowWarning("NeedWoe: the schedule cannot change during a siege; new settings ignored until the next reload.\n");
		return false;
	}
	cfg = c;
	if (picked_date != 0) {
		if (const s_castle* now_used = find_castle(castle.map); now_used != nullptr)
			castle = *now_used;
		else
			forget_castle(); // not started yet: drawn again
	}
	committed = true;
	return true;
}

void need_woe_castles_ready() {
	castles_ready = true;
	if (running)
		restart_event = true; // @reloadscript in the middle of a siege
}

const char* need_woe_castle_map() {
	return castle.map.c_str();
}

int64 need_woe_info(int32 what) {
	const int64 now = now_ms();
	switch (what) {
		case 0: return floor_div(now, 1000);
		case 1: return running ? 1 : 0;
		case 2: return running ? floor_div(siege_end() - now, 1000) : 0;
		case 3: return running ? floor_div(siege_end(), 1000) : 0;
		case 4: return running ? siege_date : 0;
		case 5: return committed ? floor_div(next_siege_start(now), 1000) : 0;
		case 6: return battle_config.need_woe_enable != 0 && committed && castles_ready && sql_ready() ? 1 : 0;
		case 7: return test_mode() ? 1 : 0;
		case 8: return cfg.count;
		case 9: return cfg.cash;
		case 10: return cfg.no_bonus != 0 ? 1 : 0; // 1 until a config says otherwise
		case 11: return cfg.interval;
		case 12: return cfg.zone_stay;
		case 13: return static_cast<int64>(records.size());
		case 14: return cfg.box_item;
		case 15: return static_cast<int64>(cfg.castles.size());
		default: return -1;
	}
}

int64 need_woe_my_info(map_session_data* sd, int32 what) {
	if (!running || sd == nullptr)
		return 0;
	const auto it = records.find(sd->status.account_id);
	const s_record r = it != records.end() ? it->second : s_record{};
	switch (what) {
		case 0: return r.stay / 1000;
		case 1: return r.zone / 1000;
		case 2: return r.contrib;
		case 3: return r.confirm;
		case 4: return floor_div(r.deadline, 1000);
		case 5: return castle_owner() != 0 && castle_owner() == static_cast<uint32>(sd->status.guild_id) ? 1 : 0;
		case 6: return sd->m == need_woe_only_m && in_zone(sd) ? 1 : 0;
		case 7: return is_fighting(sd->status.account_id, now_ms()) ? 1 : 0;
		case 8: return r.round; // rewards so far
		case 9: return ip_taken(ip_of(sd), sd->status.account_id) ? 1 : 0; // another account of this address is rewarded
		default: return 0;
	}
}

/// 1 accepted, 0 nothing to answer, -1 too late, -2 not the owner / not on the map / dead
int32 need_woe_confirm(map_session_data* sd) {
	if (!running || sd == nullptr)
		return 0;
	const auto it = records.find(sd->status.account_id);
	if (it == records.end())
		return 0;
	s_record& r = it->second;
	if (r.confirm == NEED_WOE_CONFIRM_MISSED)
		return -1;
	if (r.confirm != NEED_WOE_CONFIRM_ASKED)
		return 0;
	if (now_ms() >= r.deadline)
		return -1;
	const uint32 owner = castle_owner();
	if (owner == 0 || owner != last_owner || owner != r.guild_id || static_cast<uint32>(sd->status.guild_id) != owner || sd->status.char_id != r.char_id
		|| sd->m != need_woe_only_m || pc_isdead(sd))
		return -2;
	r.confirm = NEED_WOE_CONFIRM_DONE;
	r.dirty = true;
	return 1;
}

int32 need_woe_claim(map_session_data* sd, int32& cash, int32& boxes) {
	cash = 0;
	boxes = 0;
	if (sd == nullptr || !sd->vars_ok || !sql_ready())
		return -1;
	struct s_row { int32 date, index, cash; t_itemid box_item; int32 box_amount; };
	std::vector<s_row> rows;
	const int32 oldest = day_to_date(kst_day(floor_div(now_ms(), 1000)) - CLAIM_DAYS);
	if (SQL_ERROR == Sql_Query(mmysql_handle, "SELECT `siege_date`,`interval_no`,`cash`,`box_item`,`box_amount` FROM `need_woe_round` "
		"WHERE `account_id`=%u AND `state`=2 AND `siege_date`>=%d ORDER BY `siege_date`,`interval_no`", sd->status.account_id, oldest)) {
		Sql_ShowDebug(mmysql_handle);
		return -1;
	}
	while (SQL_SUCCESS == Sql_NextRow(mmysql_handle)) {
		int64 v[5] = {};
		for (int32 i = 0; i < 5; ++i) {
			char* data = nullptr;
			Sql_GetData(mmysql_handle, i, &data, nullptr);
			v[i] = data != nullptr ? strtoll(data, nullptr, 10) : 0;
		}
		rows.push_back({ static_cast<int32>(v[0]), static_cast<int32>(v[1]) - 1, static_cast<int32>(v[2]), static_cast<t_itemid>(v[3]), static_cast<int32>(v[4]) });
	}
	Sql_FreeResult(mmysql_handle);

	int32 left = 0;
	for (const s_row& row : rows) {
		const int32 result = pay(sd, row.date, row.index, row.cash, row.box_item, row.box_amount);
		mirror_paid(sd->status.account_id, row.date, row.index, result);
		if ((result & PAID_CASH) != 0)
			cash += row.cash;
		if ((result & PAID_BOX) != 0)
			boxes += row.box_amount;
		if ((result & (LEFT_CASH | LEFT_BOX)) != 0)
			++left;
	}
	if (left > 0)
		unpaid.insert(sd->status.account_id);
	else
		unpaid.erase(sd->status.account_id);
	return left;
}

void need_woe_log(map_session_data* sd, const char* action, t_itemid item_id, int32 amount, int64 zeny, const char* detail) {
	if (!sql_ready())
		return;
	char ip[16] = "";
	uint32 account_id = 0, char_id = 0, guild_id = 0;
	if (sd != nullptr) {
		need_event_hunt_client_ip(sd, ip);
		account_id = sd->status.account_id;
		char_id = sd->status.char_id;
		guild_id = sd->status.guild_id;
	}
	char esc_ip[sizeof(ip) * 2 + 1], esc_action[64], esc_detail[512];
	Sql_EscapeStringLen(mmysql_handle, esc_ip, ip, strnlen(ip, sizeof(ip)));
	Sql_EscapeStringLen(mmysql_handle, esc_action, action, strnlen(action, 24));
	Sql_EscapeStringLen(mmysql_handle, esc_detail, detail, strnlen(detail, 250));
	if (SQL_ERROR == Sql_Query(mmysql_handle,
		"INSERT INTO `need_woe_log` (`epoch`,`account_id`,`char_id`,`guild_id`,`ip`,`action`,`item_id`,`amount`,`zeny`,`detail`) VALUES (%" PRId64 ",%u,%u,%u,'%s','%s',%u,%d,%" PRId64 ",'%s')",
		floor_div(now_ms(), 1000), account_id, char_id, guild_id, esc_ip, esc_action, item_id, amount, zeny, esc_detail))
		Sql_ShowDebug(mmysql_handle);
}

/// Test servers only (need_woe_test: yes). op 1: clock = value (epoch s), 2: speed, 3: flush now, 4: forget that today's siege is over
int64 need_woe_test(int32 op, int64 value) {
	if (!test_mode())
		return -1;
	const int64 now = now_ms();
	switch (op) {
		case 1:
			if (running) {
				flush(now);
				stop_siege(false);
			}
			test_base_real = real_ms();
			test_base_virtual = value * 1000;
			finished_date = 0;
			pick_retry = 0;
			forget_castle();
			return 1;
		case 2:
			test_base_real = real_ms();
			test_base_virtual = now;
			test_speed = cap_value(value, 1, 1000);
			return test_speed;
		case 3:
			flush(now);
			return 1;
		case 4:
			finished_date = 0;
			return 1;
		default:
			return 0;
	}
}

void need_woe_init() {
	add_timer_func_list(need_woe_tick, "need_woe_tick");
	add_timer_interval(gettick() + TICK_MS, need_woe_tick, 0, 0, TICK_MS);
}

void need_woe_final() {
	if (running)
		flush(now_ms());
	running = false;
	need_woe_only_m = -1;
	forget_castle();
	records.clear();
	ip_owner.clear();
	fighting.clear();
	unpaid.clear();
}
