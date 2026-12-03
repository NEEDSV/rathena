// Copyright (c) rAthena Dev Teams - Licensed under GNU GPL
// NEED Winter Festival 2026 - C++ side.
//
// Everything a script cannot do on its own lives here, nothing else:
//   - the time phase (KST epochs from conf/battle/need_world_drop.conf, no server time zone),
//   - the field hunting coin / ornament roll (same target test and party Even Share as the
//     existing world drops),
//   - the burning factors that the drop and EXP formulas read (special periods by epoch,
//     the community burning that npc/NEED/winter/ writes to mapreg),
//   - the +5% drop of the event costumes while the event is ACTIVE,
//   - the event boss damage ledger (the mob damage log keeps 20 entries only).
// Tree, rewards, exchange, minigame and boss rounds are scripts (npc/NEED/winter/).

#ifndef MAP_NEED_WINTER_HPP
#define MAP_NEED_WINTER_HPP

#include <vector>

#include <common/cbasetypes.hpp>
#include <common/mmo.hpp>

class map_session_data;
struct mob_data;
struct item_data;
struct block_list;

/// Event phase. OFF = master switch off, or the halloween event is still on.
enum e_need_winter_phase : int32 {
	NEED_WINTER_OFF = 0,
	NEED_WINTER_PRE = 1,        ///< before 2026-12-19 04:00 KST
	NEED_WINTER_ACTIVE = 2,     ///< 2026-12-19 04:00 - 2027-01-30 04:00 KST
	NEED_WINTER_CLAIM = 3,      ///< 2027-01-30 04:00 - 2027-02-06 04:00 KST (claim only)
	NEED_WINTER_CLOSED = 4,     ///< after 2027-02-06 04:00 KST
};

/// Current epoch seen by the event (the test clock offset applies only when need_winter_test_clock is on).
int64 need_winter_now();

/// Phase at the given epoch.
e_need_winter_phase need_winter_phase(int64 now);

/// True inside the Christmas or New Year special period (ACTIVE only).
bool need_winter_special_period(int64 now);

/// Field hunting: coin and ornament rolls for the highest damage dealer.
void need_winter_hunt_on_kill(map_session_data* roller, mob_data* md, int32 type);

/// Factor applied inside the normal drop rounding (mob_getdroprate). 1.0 when nothing applies.
/// item: the dropped item (cards, coins and winter currency are excluded).
double need_winter_drop_factor(map_session_data* sd, const item_data& item);

/// Burning EXP: multiplies the final monster kill EXP (pc_calcexp). src must be the killed monster.
void need_winter_apply_exp(map_session_data* sd, block_list* src, t_exp* base_exp, t_exp* job_exp);

/// True when the map is a winter boss instance map (world drops and the event hooks skip it).
bool need_winter_is_boss_map(int16 m);

/// Event boss damage ledger hook (mob_log_damage). No-op unless the mob is tracked.
void need_winter_boss_log_damage(mob_data* md, uint32 char_id, int64 damage);

/// Event boss damage ledger control for the script buildin.
/// mode 0 start tracking gid, 1 copy into the result vectors, 2 stop and forget.
struct s_need_winter_boss_row {
	uint32 char_id;
	int64 damage;
	int32 active_seconds;
};
int32 need_winter_boss_ledger(int32 gid, int32 mode, std::vector<s_need_winter_boss_row>& rows, int32& tracked_seconds);

/// One row in need_winter_event_log from C++ (hunt drops). Silent when the table is missing.
void need_winter_log(map_session_data* sd, const char* action, const char* source, t_itemid item_id, int32 amount, const char* reference, const char* detail);

void need_winter_init();
void need_winter_final();

#endif  // MAP_NEED_WINTER_HPP
