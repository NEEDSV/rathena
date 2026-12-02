#ifndef NEED_VICIOUS_MIND_HPP
#define NEED_VICIOUS_MIND_HPP

#include <common/cbasetypes.hpp>

class map_session_data;
struct script_state;
struct Sql;

bool chrif_vicious_mind_barrier(const map_session_data& sd, uint32 serial);
Sql* map_vicious_mind_sql();
void need_vicious_mind_barrier_ack(uint32 aid, uint32 cid, uint32 serial, uint64 receipt, const char* token);
void need_vicious_mind_before_save(map_session_data& sd);
bool need_vicious_mind_waiting_for_save(const map_session_data& sd, int32 npc_id);

int32 need_vicious_mind_list(script_state* st, map_session_data& sd, bool material);
int32 need_vicious_mind_select(script_state* st, map_session_data& sd, int32 row, bool material);
int32 need_vicious_mind_begin(script_state* st, map_session_data& sd, int32 count, int32 zeny);
int32 need_vicious_mind_finish(script_state* st, map_session_data& sd);
void need_vicious_mind_clear_session(const script_state* st, map_session_data& sd);

#endif
