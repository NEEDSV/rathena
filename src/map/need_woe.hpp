// Copyright (c) rAthena Dev Teams - Licensed under GNU GPL
// NEED WoE 2.0 test season - C++ side (weekly siege of the castle of the week, participation rewards).
//
// Everything a script cannot do on its own lives here, nothing else:
//   - the siege clock (KST epochs, no server time zone) that starts and ends WoE:SE,
//   - the rule that only the castle of the week is a siege map while this siege runs,
//   - the draw of the castle of the week (need_woe_rotation: every castle once per round),
//   - entry limits for characters without a guild,
//   - the per account progress: time in the castle adds up over breaks, deaths and relogs, and every
//     full `interval` of it with at least one contribution (or an answered defense check) is one reward,
//   - settlement and the exactly once payment (cash + box) with recovery of the unpaid part.
// Values come from npc/NEED/woe/need_woe_config.txt (needwoeset / needwoecastle / needwoezone). The box, the
// crafting NPC and the announcements are scripts (npc/NEED/woe/).

#ifndef MAP_NEED_WOE_HPP
#define MAP_NEED_WOE_HPP

#include <utility>
#include <vector>

#include <common/cbasetypes.hpp>
#include <common/mmo.hpp>
#include <common/timer.hpp>

class map_session_data;
struct block_list;

/// Contribution kinds (bit mask, stored in need_woe_round.contrib).
enum e_need_woe_contrib : uint8 {
	NEED_WOE_COMBAT = 0x1,    ///< real damage to, or a debuff on, an enemy guild player
	NEED_WOE_SUPPORT = 0x2,   ///< heal, buff, cure or revive of a guild mate / ally who is fighting
	NEED_WOE_FACILITY = 0x4,  ///< real damage to the Emperium, a Guardian Stone, a barricade or a guardian
	NEED_WOE_REPAIR = 0x8,    ///< successful Guardian Stone or Fortress Gate repair
};

/// Defense check (stored in need_woe_round.confirm).
enum e_need_woe_confirm : uint8 {
	NEED_WOE_CONFIRM_NONE = 0,
	NEED_WOE_CONFIRM_ASKED = 1,
	NEED_WOE_CONFIRM_DONE = 2,
	NEED_WOE_CONFIRM_MISSED = 3,
	NEED_WOE_CONFIRM_CANCELLED = 4,   ///< the castle changed hands
	NEED_WOE_CONFIRM_SUPERSEDED = 5,  ///< a real contribution came first
};

/// While this siege runs only this map id counts as a WoE:SE castle (-1 = no limit). Read by map.hpp.
extern int16 need_woe_only_m;

/// Hooks. All of them return at once unless the siege is running on the map of the target.
void need_woe_note_damage(block_list* src, block_list* target, int32 hp, uint16 skill_id);
void need_woe_note_status(block_list* src, block_list* target, bool debuff);
void need_woe_note_cure(block_list* target);
void need_woe_note_repair(map_session_data* sd);
bool need_woe_entry_blocked(map_session_data* sd, int16 m);

/// Wraps a skill that has no damage of its own (skill_castend_nodamage_id, ground skill ticks):
/// a guild mate whose HP / SP went up or who was cured inside the scope was supported by src.
class need_woe_support_scope {
public:
	need_woe_support_scope(block_list* src, block_list* target);
	~need_woe_support_scope();
	need_woe_support_scope(const need_woe_support_scope&) = delete;
	need_woe_support_scope& operator=(const need_woe_support_scope&) = delete;
private:
	int32 src_id = 0;
	int32 target_id = 0;
	int32 previous_src = 0;
	uint32 hp = 0;
	uint32 sp = 0;
	bool active = false;
};

/// Script side (src/custom/script.inc).
/// True when all items (distinct ids) fit together, by the rules of pc_additem (weight, stack, free slots).
bool need_woe_fit(map_session_data* sd, const std::vector<std::pair<t_itemid, int32>>& items);
bool need_woe_config_set(const char* key, int64 value);
bool need_woe_config_castle(const char* map, const char* out_map, int32 out_x, int32 out_y);
bool need_woe_config_zone(int32 id, int32 x1, int32 y1, int32 x2, int32 y2);
bool need_woe_config_commit();
void need_woe_castles_ready();
int64 need_woe_info(int32 what);
/// Map of the castle of the week, "" when none is drawn.
const char* need_woe_castle_map();
int64 need_woe_my_info(map_session_data* sd, int32 what);
int32 need_woe_confirm(map_session_data* sd);
int32 need_woe_claim(map_session_data* sd, int32& cash, int32& boxes);
void need_woe_log(map_session_data* sd, const char* action, t_itemid item_id, int32 amount, int64 zeny, const char* detail);
int64 need_woe_test(int32 op, int64 value);

void need_woe_init();
void need_woe_final();

#endif /* MAP_NEED_WOE_HPP */
