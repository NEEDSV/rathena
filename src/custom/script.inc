// Copyright (c) rAthena Dev Teams - Licensed under GNU GPL
// For more information, see LICENCE in the main folder

/**
 * Custom Script Commands
 * Place the body of custom script commands in this file.
 * Format:
 *	BUILDIN_FUNC(command_name)
 *	{
 *		<code>;
 *	}
 **/

//BUILDIN_FUNC(example)
//{
//	ShowInfo("buildin_example: It works!\n");
//	script_pushint(st,1);
//	return 0;
//}

#ifdef NEED_DONATION_FIXTURE_BUILD
#include "need_donation_fixture.inc"
#endif

BUILDIN_FUNC(need_register_equipment_build)
{
	map_session_data* sd = nullptr;
	if (!script_rid2sd(sd)) {
		script_pushint(st, NEED_BUILD_ERROR_NO_PLAYER);
		return SCRIPT_CMD_SUCCESS;
	}

	script_pushint(st, need_equipment_build_register(sd, script_getnum(st, 2), script_getstr(st, 3), script_getstr(st, 4)));
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(need_get_equipment_build_count)
{
	map_session_data* sd = nullptr;
	if (!script_rid2sd(sd)) {
		script_pushint(st, NEED_BUILD_ERROR_NO_PLAYER);
		return SCRIPT_CMD_SUCCESS;
	}

	script_pushint(st, need_equipment_build_count(sd->status.account_id));
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(need_show_last_equipment_build)
{
	map_session_data* sd = nullptr;
	if (!script_rid2sd(sd)) {
		script_pushint(st, NEED_BUILD_ERROR_NO_PLAYER);
		return SCRIPT_CMD_SUCCESS;
	}

	need_equipment_build_page page;
	const int64 count = need_equipment_build_owner_list(sd, 0, page);
	if (count <= 0) {
		script_pushint(st, count);
		return SCRIPT_CMD_SUCCESS;
	}
	const uint64 build_id = page.entries.front().build_id;

	script_pushint(st, need_equipment_build_owner_detail(sd, build_id) > 0 ? static_cast<int64>(build_id) : NEED_BUILD_ERROR_DATABASE);
	return SCRIPT_CMD_SUCCESS;
}

static void need_build_script_clear_page(map_session_data* sd)
{
	for (const char* name : { "@need_build_ids", "@need_build_job_ids", "@need_build_categories", "@need_build_statuses", "@need_build_like_counts",
		"@need_build_titles$", "@need_build_job_names$", "@need_build_owners$", "@need_build_has_more" })
		script_cleararray_pc(sd, name);
	script_setarray_pc(sd, "@need_build_has_more", 0, 0, nullptr);
}

static void need_build_script_set_page(map_session_data* sd, const need_equipment_build_page& page)
{
	for (size_t index = 0; index < page.entries.size(); ++index) {
		const need_equipment_build_list_entry& entry = page.entries[index];
		script_setarray_pc(sd, "@need_build_ids", static_cast<uint32>(index), entry.build_id, nullptr);
		script_setarray_pc(sd, "@need_build_job_ids", static_cast<uint32>(index), entry.job_id, nullptr);
		script_setarray_pc(sd, "@need_build_categories", static_cast<uint32>(index), entry.category, nullptr);
		script_setarray_pc(sd, "@need_build_statuses", static_cast<uint32>(index), entry.status, nullptr);
		script_setarray_pc(sd, "@need_build_like_counts", static_cast<uint32>(index), entry.like_count, nullptr);
		setd_sub_str(nullptr, sd, "@need_build_titles$", static_cast<int32>(index), entry.title.c_str(), nullptr);
		setd_sub_str(nullptr, sd, "@need_build_job_names$", static_cast<int32>(index), entry.job_name.c_str(), nullptr);
		setd_sub_str(nullptr, sd, "@need_build_owners$", static_cast<int32>(index), entry.owner_name.c_str(), nullptr);
	}
	script_setarray_pc(sd, "@need_build_has_more", 0, page.has_more ? 1 : 0, nullptr);
}

BUILDIN_FUNC(need_equipment_build_category_name)
{
	map_session_data* sd = nullptr;
	script_rid2sd(sd);
	script_pushstrcopy(st, need_equipment_build_category_name(script_getnum(st, 2), sd));
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(need_equipment_build_status_name)
{
	map_session_data* sd = nullptr;
	script_rid2sd(sd);
	script_pushstrcopy(st, need_equipment_build_status_name(script_getnum(st, 2), sd));
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(need_equipment_build_is_admin)
{
	map_session_data* sd = nullptr;
	script_pushint(st, script_rid2sd(sd) && need_equipment_build_is_admin(sd) ? 1 : 0);
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(need_get_admin_equipment_build_list)
{
	map_session_data* sd = nullptr;
	if (!script_rid2sd(sd)) {
		script_pushint(st, NEED_BUILD_ERROR_NO_PLAYER);
		return SCRIPT_CMD_SUCCESS;
	}
	need_equipment_build_page page;
	need_build_script_clear_page(sd);
	const int64 result = need_equipment_build_admin_list(sd, script_getnum(st, 2), script_getnum(st, 3), page);
	if (result >= 0) need_build_script_set_page(sd, page);
	script_pushint(st, result);
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(need_search_admin_equipment_builds)
{
	map_session_data* sd = nullptr;
	if (!script_rid2sd(sd)) {
		script_pushint(st, NEED_BUILD_ERROR_NO_PLAYER);
		return SCRIPT_CMD_SUCCESS;
	}
	need_equipment_build_page page;
	need_build_script_clear_page(sd);
	const int64 result = need_equipment_build_admin_search(sd, script_getnum(st, 2), script_getstr(st, 3), script_getnum(st, 4), page);
	if (result >= 0) need_build_script_set_page(sd, page);
	script_pushint(st, result);
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(need_get_public_equipment_build_jobs)
{
	map_session_data* sd = nullptr;
	if (!script_rid2sd(sd)) {
		script_pushint(st, NEED_BUILD_ERROR_NO_PLAYER);
		return SCRIPT_CMD_SUCCESS;
	}
	std::vector<need_equipment_build_job_entry> jobs;
	need_build_script_clear_page(sd);
	const int64 result = need_equipment_build_public_jobs(script_getnum(st, 2), jobs);
	if (result >= 0) {
		for (size_t index = 0; index < jobs.size(); ++index) {
			script_setarray_pc(sd, "@need_build_job_ids", static_cast<uint32>(index), jobs[index].job_id, nullptr);
			setd_sub_str(nullptr, sd, "@need_build_job_names$", static_cast<int32>(index), jobs[index].name.c_str(), nullptr);
		}
	}
	script_pushint(st, result);
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(need_get_public_equipment_build_list)
{
	map_session_data* sd = nullptr;
	if (!script_rid2sd(sd)) {
		script_pushint(st, NEED_BUILD_ERROR_NO_PLAYER);
		return SCRIPT_CMD_SUCCESS;
	}
	need_equipment_build_page page;
	need_build_script_clear_page(sd);
	const int64 result = need_equipment_build_public_list(script_getnum(st, 2), script_getnum(st, 3), script_getnum(st, 4), script_getnum(st, 5), page);
	if (result >= 0) need_build_script_set_page(sd, page);
	script_pushint(st, result);
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(need_get_my_equipment_build_list)
{
	map_session_data* sd = nullptr;
	if (!script_rid2sd(sd)) {
		script_pushint(st, NEED_BUILD_ERROR_NO_PLAYER);
		return SCRIPT_CMD_SUCCESS;
	}
	need_equipment_build_page page;
	need_build_script_clear_page(sd);
	const int64 result = need_equipment_build_owner_list(sd, script_getnum(st, 2), page);
	if (result >= 0) need_build_script_set_page(sd, page);
	script_pushint(st, result);
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(need_show_admin_equipment_build)
{
	map_session_data* sd = nullptr;
	script_pushint(st, script_rid2sd(sd) ? need_equipment_build_admin_detail(sd, script_getnum64(st, 2)) : NEED_BUILD_ERROR_NO_PLAYER);
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(need_show_public_equipment_build)
{
	map_session_data* sd = nullptr;
	if (!script_rid2sd(sd)) {
		script_pushint(st, NEED_BUILD_ERROR_NO_PLAYER);
		return SCRIPT_CMD_SUCCESS;
	}
	uint32 like_count = 0;
	bool liked = false;
	bool is_owner = false;
	script_cleararray_pc(sd, "@need_build_detail_like_count");
	script_cleararray_pc(sd, "@need_build_detail_liked");
	script_cleararray_pc(sd, "@need_build_detail_is_owner");
	script_setarray_pc(sd, "@need_build_detail_like_count", 0, 0, nullptr);
	script_setarray_pc(sd, "@need_build_detail_liked", 0, 0, nullptr);
	script_setarray_pc(sd, "@need_build_detail_is_owner", 0, 0, nullptr);
	const int64 result = need_equipment_build_public_detail(sd, script_getnum64(st, 2), &like_count, &liked, &is_owner);
	script_setarray_pc(sd, "@need_build_detail_like_count", 0, like_count, nullptr);
	script_setarray_pc(sd, "@need_build_detail_liked", 0, liked ? 1 : 0, nullptr);
	script_setarray_pc(sd, "@need_build_detail_is_owner", 0, is_owner ? 1 : 0, nullptr);
	script_pushint(st, result);
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(need_show_my_equipment_build)
{
	map_session_data* sd = nullptr;
	script_pushint(st, script_rid2sd(sd) ? need_equipment_build_owner_detail(sd, script_getnum64(st, 2)) : NEED_BUILD_ERROR_NO_PLAYER);
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(need_open_equipment_build_window)
{
	map_session_data* sd = nullptr;
	script_pushint(st, script_rid2sd(sd) ? need_equipment_build_open_window(sd, script_getnum64(st, 2), script_getnum(st, 3)) : NEED_BUILD_VIEW_UNAVAILABLE);
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(need_review_equipment_build)
{
	map_session_data* sd = nullptr;
	script_pushint(st, script_rid2sd(sd) ? need_equipment_build_review(sd, script_getnum64(st, 2), script_getnum(st, 3), script_getstr(st, 4)) : NEED_BUILD_ERROR_NO_PLAYER);
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(need_approve_equipment_build)
{
	map_session_data* sd = nullptr;
	script_pushint(st, script_rid2sd(sd) ? need_equipment_build_approve(sd, script_getnum64(st, 2), script_getnum(st, 3), script_getnum(st, 4)) : NEED_BUILD_ERROR_NO_PLAYER);
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(need_cancel_equipment_build)
{
	map_session_data* sd = nullptr;
	script_pushint(st, script_rid2sd(sd) ? need_equipment_build_cancel(sd, script_getnum64(st, 2)) : NEED_BUILD_ERROR_NO_PLAYER);
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(need_toggle_equipment_build_like)
{
	map_session_data* sd = nullptr;
	script_pushint(st, script_rid2sd(sd) ? need_equipment_build_toggle_like(sd, script_getnum64(st, 2)) : NEED_BUILD_LIKE_FAILED);
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(need_get_my_equipment_build_reward_list)
{
	map_session_data* sd = nullptr;
	if (!script_rid2sd(sd)) {
		script_pushint(st, NEED_BUILD_REWARD_NO_PLAYER);
		return SCRIPT_CMD_SUCCESS;
	}
	need_equipment_build_reward_page page;
	for (const char* name : { "@need_reward_build_ids", "@need_reward_item_ids", "@need_reward_amounts", "@need_reward_titles$", "@need_reward_has_more" })
		script_cleararray_pc(sd, name);
	script_setarray_pc(sd, "@need_reward_has_more", 0, 0, nullptr);
	const int64 result = need_equipment_build_reward_list(sd, script_getnum(st, 2), page);
	if (result >= 0) {
		for (size_t index = 0; index < page.entries.size(); ++index) {
			const need_equipment_build_reward_entry& entry = page.entries[index];
			script_setarray_pc(sd, "@need_reward_build_ids", static_cast<uint32>(index), entry.build_id, nullptr);
			script_setarray_pc(sd, "@need_reward_item_ids", static_cast<uint32>(index), entry.reward_item_id, nullptr);
			script_setarray_pc(sd, "@need_reward_amounts", static_cast<uint32>(index), entry.reward_amount, nullptr);
			setd_sub_str(nullptr, sd, "@need_reward_titles$", static_cast<int32>(index), entry.title.c_str(), nullptr);
		}
		script_setarray_pc(sd, "@need_reward_has_more", 0, page.has_more ? 1 : 0, nullptr);
	}
	script_pushint(st, result);
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(need_show_my_equipment_build_reward)
{
	map_session_data* sd = nullptr;
	if (!script_rid2sd(sd)) {
		script_pushint(st, NEED_BUILD_REWARD_NO_PLAYER);
		return SCRIPT_CMD_SUCCESS;
	}
	need_equipment_build_reward_entry entry;
	script_cleararray_pc(sd, "@need_reward_detail_item_id");
	script_cleararray_pc(sd, "@need_reward_detail_amount");
	script_cleararray_pc(sd, "@need_reward_detail_title$");
	script_setarray_pc(sd, "@need_reward_detail_item_id", 0, 0, nullptr);
	script_setarray_pc(sd, "@need_reward_detail_amount", 0, 0, nullptr);
	setd_sub_str(nullptr, sd, "@need_reward_detail_title$", 0, "", nullptr);
	const int64 result = need_equipment_build_reward_detail(sd, script_getnum64(st, 2), entry);
	if (result > 0) {
		script_setarray_pc(sd, "@need_reward_detail_item_id", 0, entry.reward_item_id, nullptr);
		script_setarray_pc(sd, "@need_reward_detail_amount", 0, entry.reward_amount, nullptr);
		setd_sub_str(nullptr, sd, "@need_reward_detail_title$", 0, entry.title.c_str(), nullptr);
	}
	script_pushint(st, result);
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(need_claim_equipment_build_reward)
{
	map_session_data* sd = nullptr;
	script_pushint(st, script_rid2sd(sd) ? need_equipment_build_claim_reward(sd, script_getnum64(st, 2)) : NEED_BUILD_REWARD_NO_PLAYER);
	return SCRIPT_CMD_SUCCESS;
}

static int32 buildin_clearmapskillunits_sub(block_list* bl, va_list ap)
{
	if (bl == nullptr)
		return 0;

	// 해당 캐릭터가 설치한 모든 스킬 유닛 제거
	skill_clear_unitgroup(bl);
	return 0;
}

BUILDIN_FUNC(clearmapskillunits)
{
	const char* mapname = script_getstr(st, 2);
	int16 m = map_mapname2mapid(mapname);

	if (m < 0) {
		ShowWarning(
			"buildin_clearmapskillunits: Unknown map '%s'.\n",
			mapname
		);
		return SCRIPT_CMD_FAILURE;
	}

	// 맵에 있는 플레이어들이 설치한 지형 스킬만 제거
	map_foreachinmap(
		buildin_clearmapskillunits_sub,
		m,
		BL_PC
	);

	return SCRIPT_CMD_SUCCESS;
}

// NEED: Memorial dungeon IP daily reward limit
BUILDIN_FUNC(instance_ip_complete)
{
	map_session_data* sd = nullptr;
	if (!script_rid2sd(sd)) {
		script_pushint(st, -1);
		return SCRIPT_CMD_SUCCESS;
	}
	int32 type = script_getnum(st, 2);
	if (type != IP_REWARD_PERSONAL) {
		ShowWarning("buildin_instance_ip_complete: Only IP_REWARD_PERSONAL may be called by scripts. Monster rewards are checked before core drops.\n");
		script_pushint(st, -1);
		return SCRIPT_CMD_SUCCESS;
	}
	script_pushint(st, instance_ip_reward_complete(sd, static_cast<e_instance_ip_reward_type>(type)));
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(instance_ip_reward_remaining)
{
	map_session_data* sd = nullptr;
	if (!script_rid2sd(sd)) {
		script_pushint(st, -1);
		return SCRIPT_CMD_SUCCESS;
	}
	if (script_hasdata(st, 2)) {
		if (script_isstring(st, 2)) {
			ShowError("buildin_instance_ip_reward_remaining: Instance DB ID must be numeric.\n");
			script_pushint(st, -1);
			return SCRIPT_CMD_SUCCESS;
		}
		int64 instance_db_id = script_getnum64(st, 2);
		if (instance_db_id <= 0 || instance_db_id > INT32_MAX) {
			ShowError("buildin_instance_ip_reward_remaining: Invalid instance DB ID %" PRId64 ".\n", instance_db_id);
			script_pushint(st, -1);
			return SCRIPT_CMD_SUCCESS;
		}
		script_pushint(st, instance_ip_reward_remaining_by_db_id(sd, static_cast<int32>(instance_db_id)));
	} else {
		script_pushint(st, instance_ip_reward_remaining(sd));
	}
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(instance_ip_reward_limit)
{
	map_session_data* sd = nullptr;
	if (!script_rid2sd(sd)) {
		script_pushint(st, -1);
		return SCRIPT_CMD_SUCCESS;
	}
	if (script_hasdata(st, 2)) {
		if (script_isstring(st, 2)) {
			ShowError("buildin_instance_ip_reward_limit: Instance DB ID must be numeric.\n");
			script_pushint(st, -1);
			return SCRIPT_CMD_SUCCESS;
		}
		int64 instance_db_id = script_getnum64(st, 2);
		if (instance_db_id <= 0 || instance_db_id > INT32_MAX) {
			ShowError("buildin_instance_ip_reward_limit: Invalid instance DB ID %" PRId64 ".\n", instance_db_id);
			script_pushint(st, -1);
			return SCRIPT_CMD_SUCCESS;
		}
		script_pushint(st, instance_ip_reward_limit_by_db_id(sd, static_cast<int32>(instance_db_id)));
	} else {
		script_pushint(st, instance_ip_reward_limit(sd));
	}
	return SCRIPT_CMD_SUCCESS;
}

/**
 * Author: [royrdev]
 * skillselectmenu(<skill_id1>{,<skill_id2>,...})
 * @param skill_id1, skill_id2, ... Variable number of skill IDs
 * @return Selected skill ID, 0 if canceled, -1 on error
 */
BUILDIN_FUNC(skillselectmenu)
{
	map_session_data* sd;
	if( !script_rid2sd(sd) ) {
		ShowError("buildin_skillselectmenu: No player attached.\n");
		script_pushint(st, -1);
		return SCRIPT_CMD_FAILURE;
	}

	int32 fd = sd->fd;

	if( !session_isActive(fd) ) {
		ShowError("buildin_skillselectmenu: Invalid session for player '%s'.\n", sd->status.name);
		script_pushint(st, -1);
		return SCRIPT_CMD_FAILURE;
	}
	if( !script_hasdata(st, 2) ) {
		ShowError("buildin_skillselectmenu: No skill IDs provided.\n");
		script_pushint(st, -1);
		return SCRIPT_CMD_FAILURE;
	}
	if( sd->menuskill_id != 0 ) {
		ShowWarning("buildin_skillselectmenu: Player '%s' already has a skill menu open.\n", sd->status.name);
		script_pushint(st, 0);
		return SCRIPT_CMD_SUCCESS;
	}
#ifdef SECURE_NPCTIMEOUT
	sd->npc_idle_type = NPCT_MENU;
#endif
	if( !sd->state.menu_or_input ) {
		int32 skill_count = script_lastdata(st) - 1;
		WFIFOHEAD(fd, (8 + (skill_count * 2)));
		WFIFOW(fd, 0) = 0x0442;
		WFIFOW(fd, 2) = (8 + (skill_count * 2));
		WFIFOL(fd, 4) = skill_count;
		for( int32 i = 0; i < skill_count; ++i ) {
			int32 skill_id = script_getnum(st, (i + 2));

			if( skill_get_index(skill_id) == 0 ) {
				ShowError("buildin_skillselectmenu: Invalid skill ID '%d' at index %d.\n", skill_id, i);
				script_pushint(st, -1);
				return SCRIPT_CMD_FAILURE;
			}
			WFIFOW(fd, (8 + (i * 2))) = skill_id;
		}
		WFIFOSET(fd, WFIFOW(fd, 2));
		sd->menuskill_val2 = st->oid;
		st->state = RERUNLINE;
		sd->state.menu_or_input = 1;
	}
	else {
		sd->state.menu_or_input = 0;
		script_pushint(st, (sd->npc_amount > 0) ? sd->npc_amount : 0);
		sd->menuskill_val2 = 0;
		st->state = RUN;
	}
	return SCRIPT_CMD_SUCCESS;
}

/**
 * Author: [royrdev]
 * skillselectmenuarray(<array_name>)
 * @param array_name Array containing skill IDs
 * @return Selected skill ID, 0 if canceled, -1 on error
 */
BUILDIN_FUNC(skillselectmenuarray)
{
	map_session_data* sd;
	if( !script_rid2sd(sd) ) {
		ShowError("buildin_skillselectmenuarray: No player attached.\n");
		script_pushint(st, -1);
		return SCRIPT_CMD_FAILURE;
	}
	int32 fd = sd->fd;
	if( !session_isActive(fd) ) {
		ShowError("buildin_skillselectmenuarray: Invalid session for player '%s'.\n", sd->status.name);
		script_pushint(st, -1);
		return SCRIPT_CMD_FAILURE;
	}
	if( sd->menuskill_id != 0 ) {
		ShowWarning("buildin_skillselectmenuarray: Player '%s' already has a skill menu open.\n", sd->status.name);
		script_pushint(st, 0);
		return SCRIPT_CMD_SUCCESS;
	}
#ifdef SECURE_NPCTIMEOUT
	sd->npc_idle_type = NPCT_MENU;
#endif
	if( !sd->state.menu_or_input ) {
		struct script_data* data = script_getdata(st, 2);
		const char* name = reference_getname(data);
		int32 id = reference_getid(data);
		uint32 start = reference_getindex(data);
		struct reg_db* ref = reference_getref(data);
		int64 uid = reference_uid(id, 0);
		uint32 size = script_array_highest_key(st, sd, name, ref);
		if( size == 0 ) {
			ShowError("buildin_skillselectmenuarray: Empty array '%s'.\n", name);
			script_pushint(st, -1);
			return SCRIPT_CMD_FAILURE;
		}
		int32 skill_count = size - start;
		if( skill_count <= 0 ) {
			ShowError("buildin_skillselectmenuarray: No elements in array '%s' from index %u.\n", name, start);
			script_pushint(st, -1);
			return SCRIPT_CMD_FAILURE;
		}
		WFIFOHEAD(fd, (8 + (skill_count * 2)));
		WFIFOW(fd, 0) = 0x0442;
		WFIFOW(fd, 2) = (8 + (skill_count * 2));
		WFIFOL(fd, 4) = skill_count;
		for( int32 i = 0; i < skill_count; ++i ) {
			int64 elem_uid = reference_uid(id, start + i);
			int32 skill_id = static_cast<int32>(get_val2_num(st, elem_uid, ref));
			if( skill_get_index(skill_id) == 0 ) {
				ShowError("buildin_skillselectmenuarray: Invalid skill ID '%d' at array index %d.\n", skill_id, (start + i));
				script_pushint(st, -1);
				return SCRIPT_CMD_FAILURE;
			}
			WFIFOW(fd, (8 + (i * 2))) = skill_id;
		}
		WFIFOSET(fd, WFIFOW(fd, 2));
		sd->menuskill_val2 = st->oid;
		st->state = RERUNLINE;
		sd->state.menu_or_input = 1;
	}
	else {
		sd->state.menu_or_input = 0;
		script_pushint(st, (sd->npc_amount > 0) ? sd->npc_amount : 0);
		sd->menuskill_val2 = 0;
		st->state = RUN;
	}
	return SCRIPT_CMD_SUCCESS;
}

/**
 * Author: [royrdev]
 * getskillname(<skill_id>) / getskillname("<skill_name>")
 * Returns the display name of the specified skill.
 */
BUILDIN_FUNC(getskillname)
{
	uint16 skill_id;
	if( script_isstring(st, 2) ) {
		const char* name = script_getstr(st, 2);
		skill_id = skill_name2id(name);

		if( skill_id == 0 ) {
			ShowWarning("buildin_getskillname: Unknown skill constant '%s'.\n", name);
			script_pushconststr(st, "");
			return SCRIPT_CMD_SUCCESS;
		}
	}
	else {
		skill_id = static_cast<uint16>(script_getnum(st, 2));
	}
	if( (skill_id == 0) || (skill_get_index(skill_id) == 0) ) {
		script_pushconststr(st, "");
		return SCRIPT_CMD_SUCCESS;
	}
	script_pushstrcopy(st, skill_get_name(skill_id));
	return SCRIPT_CMD_SUCCESS;
}

/**
 * Author: [royrdev]
 * getskilldesc(<skill_id>) / getskilldesc("<skill_name>")
 * Returns the description of the specified skill.
 */
BUILDIN_FUNC(getskilldesc)
{
	uint16 skill_id;
	if( script_isstring(st, 2) ) {
		const char* name = script_getstr(st, 2);
		skill_id = skill_name2id(name);

		if( skill_id == 0 ) {
			ShowWarning("buildin_getskilldesc: Unknown skill constant '%s'.\n", name);
			script_pushconststr(st, "");
			return SCRIPT_CMD_SUCCESS;
		}
	}
	else {
		skill_id = static_cast<uint16>(script_getnum(st, 2));
	}
	if( (skill_id == 0) || (skill_get_index(skill_id) == 0) ) {
		script_pushconststr(st, "");
		return SCRIPT_CMD_SUCCESS;
	}

	script_pushstrcopy(st, skill_get_desc(skill_id));
	return SCRIPT_CMD_SUCCESS;
}

/**
 * Author: [royrdev]
 * getplagiarizedskill({<type>})
 * Returns the currently plagiarized skill ID.
 */
BUILDIN_FUNC(getplagiarizedskill)
{
	map_session_data* sd;
	if( !script_rid2sd(sd) ) {
		script_pushint(st, 0);
		return SCRIPT_CMD_FAILURE;
	}

	int32 type = script_hasdata(st, 2) ? script_getnum(st, 2) : 1;
	uint16 idx = 0;

	if( type == 1 ) {
		idx = sd->cloneskill_idx;
	} else if( type == 2 ) {
		idx = sd->reproduceskill_idx;
	}
	else {
		ShowWarning("buildin_getplagiarizedskill: Invalid type %d.\n", type);
		script_pushint(st, 0);
		return SCRIPT_CMD_SUCCESS;
	}
	if( (idx > 0) && (sd->status.skill[idx].flag == SKILL_FLAG_PLAGIARIZED) ) {
		script_pushint(st, sd->status.skill[idx].id);
	}
	else {
		script_pushint(st, 0);
	}

	return SCRIPT_CMD_SUCCESS;
}

/**
 * Author: [royrdev]
 * getplagiarizedskilllv({<type>})
 * Returns the level of the currently plagiarized skill.
 * @param type 1 = Plagiarism (default), 2 = Reproduce
 */
BUILDIN_FUNC(getplagiarizedskilllv)
{
	map_session_data* sd;
	if( !script_rid2sd(sd) ) {
		script_pushint(st, 0);
		return SCRIPT_CMD_FAILURE;
	}

	int32 type = script_hasdata(st, 2) ? script_getnum(st, 2) : 1;
	uint16 idx = 0;

	if( type == 1 ) {
		idx = sd->cloneskill_idx;
	} else if( type == 2 ) {
		idx = sd->reproduceskill_idx;
	}
	else {
		ShowWarning("buildin_getplagiarizedskilllv: Invalid type %d.\n", type);
		script_pushint(st, 0);
		return SCRIPT_CMD_SUCCESS;
	}
	if( (idx > 0) && (sd->status.skill[idx].flag == SKILL_FLAG_PLAGIARIZED) ) {
		script_pushint(st, sd->status.skill[idx].lv);
	}
	else {
		script_pushint(st, 0);
	}

	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(getskillid)
{
	const char* str = script_getstr(st,2);

	if (!str || !*str) {
		script_pushint(st,-1);
		return SCRIPT_CMD_SUCCESS;
	}

	if (atoi(str) > 0) {
		script_pushint(st,atoi(str));
		return SCRIPT_CMD_SUCCESS;
	}

	// skill constant
	int skill_id = skill_name2id(str);

	if (skill_id > 0) {
		script_pushint(st,skill_id);
		return SCRIPT_CMD_SUCCESS;
	}

	script_pushint(st,-1);
	return SCRIPT_CMD_SUCCESS;
}

// 반환값
//  1 : 성공
//  0 : 수량 부족, 무게 초과, 인벤토리 공간 부족 또는 잘못된 요청
// -1 : 창고 인출 권한 없음
// -2 : 다른 창고 창이 열려 있음
int32 storage_storageget_script(
	map_session_data* sd,
	struct s_storage* stor,
	int32 index,
	int32 amount,
	bool favorite
) {
	if (sd == nullptr || stor == nullptr)
		return 0;

	if (!stor->state.get)
		return -1;

	if (index < 0 || index >= ARRAYLENGTH(stor->u.items_storage))
		return 0;

	struct item& storage_item = stor->u.items_storage[index];

	if (storage_item.nameid <= 0)
		return 0;

	if (amount < 1 || amount > storage_item.amount)
		return 0;

	unsigned char flag = pc_additem(
		sd,
		&storage_item,
		amount,
		LOG_TYPE_STORAGE,
		favorite
	);

	if (flag != ADDITEM_SUCCESS) {
		clif_additem(sd, 0, 0, flag);
		return 0;
	}

	storage_delitem(sd, stor, index, amount);
	return 1;
}

BUILDIN_FUNC(storagegetitem)
{
	map_session_data* sd = nullptr;

	if (!script_rid2sd(sd)) {
		script_pushint(st, 0);
		return SCRIPT_CMD_SUCCESS;
	}

	t_itemid nameid = script_getnum(st, 2);
	int32 amount = script_getnum(st, 3);

	if (nameid <= 0 || amount <= 0) {
		script_pushint(st, 0);
		return SCRIPT_CMD_SUCCESS;
	}

	struct item_data* id = itemdb_search(nameid);

	if (id == nullptr) {
		script_pushint(st, 0);
		return SCRIPT_CMD_SUCCESS;
	}

	// 자동 보충에서 허용하는 아이템 종류와 동일하게 제한
	switch (id->type) {
	case IT_HEALING:
	case IT_USABLE:
	case IT_ETC:
	case IT_AMMO:
		break;

	default:
		script_pushint(st, 0);
		return SCRIPT_CMD_SUCCESS;
	}

	if (!itemdb_isstackable2(id)) {
		script_pushint(st, 0);
		return SCRIPT_CMD_SUCCESS;
	}

	s_storage* stor = &sd->storage;

	// 창고 인출 권한 확인
	if (!stor->state.get) {
		script_pushint(st, -1);
		return SCRIPT_CMD_SUCCESS;
	}

	// 다른 창고 UI가 열린 상태에서 기본 창고를 조작하지 않음
	if (sd->state.storage_flag != 0) {
		script_pushint(st, -2);
		return SCRIPT_CMD_SUCCESS;
	}

	// 창고 보급 상점의 대량 지급 등으로 동일 아이템이 여러 스택에 나뉘어
	// 있을 수 있으므로, 단일 스택만 보지 않고 전체 보유량을 합산한다.
	int32 total = 0;

	for (int32 i = 0;
		i < ARRAYLENGTH(stor->u.items_storage);
		i++
	) {
		const struct item& storage_item = stor->u.items_storage[i];

		if (storage_item.nameid != nameid)
			continue;

		total += storage_item.amount;

		if (total >= amount)
			break;
	}

	if (total < amount) {
		script_pushint(st, 0);
		return SCRIPT_CMD_SUCCESS;
	}

	// 여러 스택에서 나눠 꺼내는 도중 인벤토리가 막혀 절반만 인출되는 것을 막기 위해
	// 무게와 인벤토리 공간을 미리 확인한다. (pc_additem 과 동일한 기준)
	if (pc_checkadditem(sd, nameid, amount) == CHKADDITEM_OVERAMOUNT) {
		script_pushint(st, 0);
		return SCRIPT_CMD_SUCCESS;
	}

	if ((double)sd->weight + (double)id->weight * (double)amount > (double)sd->max_weight) {
		script_pushint(st, 0);
		return SCRIPT_CMD_SUCCESS;
	}

	int32 remain = amount;

	for (int32 i = 0;
		i < ARRAYLENGTH(stor->u.items_storage) && remain > 0;
		i++
	) {
		const struct item& storage_item = stor->u.items_storage[i];

		if (storage_item.nameid != nameid)
			continue;

		int32 take = (storage_item.amount < remain) ? storage_item.amount : remain;

		if (storage_storageget_script(sd, stor, i, take, false) != 1)
			break;

		remain -= take;
	}

	if (remain > 0) {
		// 사전 검사를 모두 통과했으므로 정상적으로는 도달하지 않는다.
		ShowError("storagegetitem: partial withdrawal for char %d, item %u, %d/%d taken.\n",
			sd->status.char_id, nameid, amount - remain, amount);

		script_pushint(st, 0);
		return SCRIPT_CMD_SUCCESS;
	}

	script_pushint(st, 1);
	return SCRIPT_CMD_SUCCESS;
}

// =====================================================================
// 창고 보급 상점 (창고 직행 구매)
// 판매 품목 / 가격 / 수량 제한은 모두 src/map/need_storage_shop.cpp 에서
// 관리하며, 스크립트는 메뉴 표시와 결과 안내만 담당한다.
// 디스카운트(MC_DISCOUNT / RG_COMPULSION 등)는 이 경로에 전혀 개입하지 않는다.
// =====================================================================

// 카테고리 개수를 반환한다.
BUILDIN_FUNC(storageshopcategories)
{
	script_pushint(st, need_storage_shop_category_count());
	return SCRIPT_CMD_SUCCESS;
}

// 해당 카테고리에서 현재 판매 중인 품목 수를 반환한다.
BUILDIN_FUNC(storageshopitemcount)
{
	script_pushint(st, need_storage_shop_item_count(script_getnum(st, 2)));
	return SCRIPT_CMD_SUCCESS;
}

// 카테고리 내 index 번째 판매 품목의 아이템 ID를 반환한다. (없으면 0)
BUILDIN_FUNC(storageshopitem)
{
	script_pushint(st, need_storage_shop_item_at(script_getnum(st, 2), script_getnum(st, 3)));
	return SCRIPT_CMD_SUCCESS;
}

// 개당 구매 가격을 반환한다. (판매하지 않는 아이템이면 0)
// item_db 의 Buy 가격 또는 설정된 Override 가격이며 할인은 적용되지 않는다.
BUILDIN_FUNC(storageshopprice)
{
	script_pushint(st, need_storage_shop_price(script_getnum(st, 2)));
	return SCRIPT_CMD_SUCCESS;
}

// 1회 최대 구매 수량을 반환한다. (판매하지 않는 아이템이면 0)
BUILDIN_FUNC(storageshopmaxqty)
{
	script_pushint(st, need_storage_shop_max_quantity(script_getnum(st, 2)));
	return SCRIPT_CMD_SUCCESS;
}

// 창고 직행 구매를 처리한다.
// 세 번째 인자로 목적 창고(0=창고1 / 1=창고2 / 2=창고3)를 지정할 수 있고,
// 생략하면 계정에 저장된 지급 창고를 사용한다.
// 성공 시 @storageshop_price / @storageshop_total 에 실제 청구 금액이,
// @storageshop_amount 에 실제로 창고에 들어간 수량이 들어간다. (실패 시 0)
// 반환값은 e_need_storage_shop_result 참조.
//   1 성공 / 0 실패 / -1 미판매 / -2 수량 오류 / -3 제니 부족
//  -4 창고 공간 부족 / -5 창고 사용 불가 / -6 창고 보관 불가 / -7 가격 오버플로우
//  -8 미개방 창고 / -9 목적 창고 미로드
BUILDIN_FUNC(storageshopbuy)
{
	map_session_data* sd = nullptr;

	if (!script_rid2sd(sd)) {
		script_pushint(st, NEED_STORAGE_SHOP_FAIL);
		return SCRIPT_CMD_SUCCESS;
	}

	int64 nameid = script_getnum64(st, 2);
	int64 amount = script_getnum64(st, 3);

	// 스크립트가 넘긴 창고 번호는 신뢰하지 않는다. 실제 개방 여부와 로드 상태는
	// need_storage_shop_buy() 안에서 다시 검증한다.
	int32 stor_id = script_hasdata(st, 4) ? script_getnum(st, 4) : need_storage_shop_get_target(sd, nullptr);

	// 스크립트에서 넘어온 값이 t_itemid / int32 범위를 벗어나면 그대로 거절한다.
	if (nameid <= 0 || nameid > UINT32_MAX) {
		pc_setreg(sd, add_str("@storageshop_price"), 0);
		pc_setreg(sd, add_str("@storageshop_total"), 0);
		pc_setreg(sd, add_str("@storageshop_amount"), 0);
		script_pushint(st, NEED_STORAGE_SHOP_NOT_SOLD);
		return SCRIPT_CMD_SUCCESS;
	}

	if (amount < 1 || amount > INT32_MAX) {
		pc_setreg(sd, add_str("@storageshop_price"), 0);
		pc_setreg(sd, add_str("@storageshop_total"), 0);
		pc_setreg(sd, add_str("@storageshop_amount"), 0);
		script_pushint(st, NEED_STORAGE_SHOP_BAD_AMOUNT);
		return SCRIPT_CMD_SUCCESS;
	}

	int32 price = 0;
	int32 total = 0;
	int32 stored = 0;

	e_need_storage_shop_result result = need_storage_shop_buy(
		sd,
		stor_id,
		static_cast<t_itemid>(nameid),
		static_cast<int32>(amount),
		&price,
		&total,
		&stored
	);

	pc_setreg(sd, add_str("@storageshop_price"), price);
	pc_setreg(sd, add_str("@storageshop_total"), total);
	pc_setreg(sd, add_str("@storageshop_amount"), stored);

	script_pushint(st, result);
	return SCRIPT_CMD_SUCCESS;
}

// 현재 지급 창고를 반환한다. (0 = 창고1, 1 = 창고2, 2 = 창고3)
// 저장된 창고를 현재 계정이 이용할 수 없으면 창고1로 초기화하고
// @storageshop_target_reset 에 1 을 넣어 알린다.
BUILDIN_FUNC(storageshoptarget)
{
	map_session_data* sd = nullptr;

	if (!script_rid2sd(sd)) {
		script_pushint(st, 0);
		return SCRIPT_CMD_SUCCESS;
	}

	bool was_reset = false;
	int32 stor_id = need_storage_shop_get_target(sd, &was_reset);

	pc_setreg(sd, add_str("@storageshop_target_reset"), was_reset ? 1 : 0);

	script_pushint(st, stor_id);
	return SCRIPT_CMD_SUCCESS;
}

// 지급 창고를 변경한다. 미개방 창고는 거절한다. (1 성공 / 0 실패)
BUILDIN_FUNC(storageshopsettarget)
{
	map_session_data* sd = nullptr;

	if (!script_rid2sd(sd)) {
		script_pushint(st, 0);
		return SCRIPT_CMD_SUCCESS;
	}

	script_pushint(st, need_storage_shop_set_target(sd, script_getnum(st, 2)) ? 1 : 0);
	return SCRIPT_CMD_SUCCESS;
}

// 해당 창고가 이 계정에서 개방되어 있는지 확인한다. (1 / 0)
BUILDIN_FUNC(storageshopunlocked)
{
	map_session_data* sd = nullptr;

	if (!script_rid2sd(sd)) {
		script_pushint(st, 0);
		return SCRIPT_CMD_SUCCESS;
	}

	script_pushint(st, need_storage_shop_is_unlocked(sd, script_getnum(st, 2)) ? 1 : 0);
	return SCRIPT_CMD_SUCCESS;
}

// 목적 창고를 구매 가능한 상태로 준비한다. (창고2/3은 비동기 로드가 필요)
// 반환값: 0 준비완료 / 1 로딩중(재호출 필요) / -1 미개방 / -2 사용 불가 상태 / -3 실패
BUILDIN_FUNC(storageshopprepare)
{
	map_session_data* sd = nullptr;

	if (!script_rid2sd(sd)) {
		script_pushint(st, NEED_STORAGE_SHOP_PREPARE_FAILED);
		return SCRIPT_CMD_SUCCESS;
	}

	int32 stor_id = script_hasdata(st, 2) ? script_getnum(st, 2) : need_storage_shop_get_target(sd, nullptr);

	script_pushint(st, need_storage_shop_prepare(sd, stor_id));
	return SCRIPT_CMD_SUCCESS;
}

// NEED 2026 halloween event: jack game daily reward through the shared daily ledger.
// needhalloweenjack(0) only checks: 1 already rewarded today (account or IP), 0 not yet, -1 ledger unavailable.
// needhalloweenjack(1) pays 10 halloween coins: 1 delivered, 0 account daily limit, -1 ip daily limit,
// -2 inventory unavailable, -3 database error, -4 feature disabled.
BUILDIN_FUNC(needhalloweenjack)
{
	map_session_data* sd = nullptr;

	if (!script_rid2sd(sd)) {
		script_pushint(st, NEED_CHUSEOK_HONEY_ERROR);
		return SCRIPT_CMD_SUCCESS;
	}

	if (script_getnum(st, 2) == 0)
		script_pushint(st, need_halloween_jack_claimed_today(sd));
	else
		script_pushint(st, need_halloween_jack_grant(sd));
	return SCRIPT_CMD_SUCCESS;
}

// NEED 2026 halloween event: Jack's Candy (6532) daily state for the Event Hub.
// needhalloweencandy() : 1 the account or the current IP already got today's candy, 0 not yet, -1 ledger unavailable.
BUILDIN_FUNC(needhalloweencandy)
{
	map_session_data* sd = nullptr;

	if (!script_rid2sd(sd)) {
		script_pushint(st, -1);
		return SCRIPT_CMD_SUCCESS;
	}

	script_pushint(st, need_halloween_candy_claimed_today(sd));
	return SCRIPT_CMD_SUCCESS;
}

// NEED Winter Festival 2026: the event clock and phase seen by C++ (one source for scripts and drops).
// needwinterclock(0) epoch now (test clock offset only when need_winter_test_clock is on)
// needwinterclock(1) phase 0 OFF / 1 PRE / 2 ACTIVE / 3 CLAIM_ONLY / 4 CLOSED
// needwinterclock(2) 1 inside the Christmas or New Year special period, else 0
BUILDIN_FUNC(needwinterclock)
{
	const int64 now = need_winter_now();

	switch (script_getnum(st, 2)) {
		case 0:
			script_pushint(st, now);
			break;
		case 1:
			script_pushint(st, need_winter_phase(now));
			break;
		case 2:
			script_pushint(st, need_winter_special_period(now) ? 1 : 0);
			break;
		default:
			script_pushint(st, -1);
			break;
	}
	return SCRIPT_CMD_SUCCESS;
}

// NEED Winter Festival 2026 (D-18): event boss damage ledger.
// needwinterboss(<gid>, 0) start tracking, 1 copy the rows, 2 stop and forget.
// Mode 1 fills $@wt_cid[], $@wt_dmg[], $@wt_act[] (active seconds in 5 s buckets) and $@wt_secs
// (seconds since tracking started) and returns the row count, -1 when the gid is not tracked.
BUILDIN_FUNC(needwinterboss)
{
	const int32 gid = script_getnum(st, 2);
	const int32 mode = script_getnum(st, 3);
	std::vector<s_need_winter_boss_row> rows;
	int32 seconds = 0;
	const int32 result = need_winter_boss_ledger(gid, mode, rows, seconds);

	if (mode == 1 && result >= 0) {
		const char* names[] = { "$@wt_cid", "$@wt_dmg", "$@wt_act" };
		for (const char* name : names)
			mapreg_setreg(reference_uid(add_str(name), 0), 0);
		for (size_t i = 0; i < rows.size(); i++) {
			mapreg_setreg(reference_uid(add_str("$@wt_cid"), static_cast<uint32>(i)), rows[i].char_id);
			mapreg_setreg(reference_uid(add_str("$@wt_dmg"), static_cast<uint32>(i)), rows[i].damage);
			mapreg_setreg(reference_uid(add_str("$@wt_act"), static_cast<uint32>(i)), rows[i].active_seconds);
		}
		mapreg_setreg(add_str("$@wt_secs"), seconds);
	}
	script_pushint(st, result);
	return SCRIPT_CMD_SUCCESS;
}

#ifdef NEED_WINTER_TEST_BUILD
// NEED Winter Festival 2026 G3 (A14): TEST BUILD ONLY, never compiled into a release build.
// needwinterdroptest(<mob_id>, <base_rate>, <item_id>, <winter 0|1>) -> mob_getdroprate for the attached
// player (1/10000), -1 on bad input. md = nullptr (no size influence) and drop_modifier 100 (no renewal
// level penalty), so the result is exactly: player bonus rounding x winter factor, then the existing caps.
BUILDIN_FUNC(needwinterdroptest)
{
	map_session_data* sd = nullptr;
	if (!script_rid2sd(sd)) {
		script_pushint(st, -1);
		return SCRIPT_CMD_SUCCESS;
	}
	std::shared_ptr<s_mob_db> mob = mob_db.find(script_getnum(st, 2));
	std::shared_ptr<item_data> it = item_db.find(script_getnum(st, 4));
	if (mob == nullptr || it == nullptr) {
		script_pushint(st, -1);
		return SCRIPT_CMD_SUCCESS;
	}
	script_pushint(st, mob_getdroprate(sd, mob, script_getnum(st, 3), 100, nullptr, 1, script_getnum(st, 5) ? it.get() : nullptr));
	return SCRIPT_CMD_SUCCESS;
}
#endif

// NEED Event Hub: resend the Event button state (clif_need_eventhub_state) after the script
// changed $NEED_EVHUB_ON (F_NEED_EventHub_Update in need_event_hub.txt).
// needeventhub_refresh()  -> the attached player only, returns 1 (0 without a player)
// needeventhub_refresh(1) -> every online player, returns how many were sent
BUILDIN_FUNC(needeventhub_refresh)
{
	if (script_hasdata(st, 2) && script_getnum(st, 2) != 0) {
		int32 count = 0;
		s_mapiterator* iter = mapit_getallusers();

		for (map_session_data* pl_sd = (map_session_data*)mapit_first(iter); mapit_exists(iter); pl_sd = (map_session_data*)mapit_next(iter)) {
			clif_need_eventhub_state(*pl_sd);
			count++;
		}
		mapit_free(iter);
		script_pushint(st, count);
		return SCRIPT_CMD_SUCCESS;
	}

	map_session_data* sd = nullptr;

	if (!script_rid2sd(sd)) {
		script_pushint(st, 0);
		return SCRIPT_CMD_SUCCESS;
	}
	clif_need_eventhub_state(*sd);
	script_pushint(st, 1);
	return SCRIPT_CMD_SUCCESS;
}

// NEED daily quest (phase 1): one command = one SQL transaction (spec 4.3).
// needdq_status() fills the @dq_* display variables and returns the state
//   (0 not accepted, 1 accepted, 2 capped, 3 locked out, 4 level changed, 5 not eligible, -8 disabled).
// needdq_accept() / needdq_reaccept() / needdq_submit() return e_need_dq_result;
// needdq_submit() also sets @dq_gained.
BUILDIN_FUNC(needdq_status)
{
	map_session_data* sd = nullptr;

	if (!script_rid2sd(sd)) {
		script_pushint(st, NEED_DQ_ERROR);
		return SCRIPT_CMD_SUCCESS;
	}
	script_pushint(st, need_daily_quest_script_status(sd));
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(needdq_accept)
{
	map_session_data* sd = nullptr;

	if (!script_rid2sd(sd)) {
		script_pushint(st, NEED_DQ_ERROR);
		return SCRIPT_CMD_SUCCESS;
	}
	script_pushint(st, need_daily_quest_script_accept(sd));
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(needdq_reaccept)
{
	map_session_data* sd = nullptr;

	if (!script_rid2sd(sd)) {
		script_pushint(st, NEED_DQ_ERROR);
		return SCRIPT_CMD_SUCCESS;
	}
	script_pushint(st, need_daily_quest_script_reaccept(sd));
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(needdq_submit)
{
	map_session_data* sd = nullptr;

	if (!script_rid2sd(sd)) {
		script_pushint(st, NEED_DQ_ERROR);
		return SCRIPT_CMD_SUCCESS;
	}
	script_pushint(st, need_daily_quest_script_submit(sd));
	return SCRIPT_CMD_SUCCESS;
}

// NEED daily quest phase 3: battleground games.
// needdq_bg_start("<Tierra|Flavius|KVM>", <team1 bg id>, <team2 bg id>, "<battle map>") at the battle start.
// needdq_bg_finish("<type>") at the official end judges every player on the battle map (D2, below).
BUILDIN_FUNC(needdq_bg_start)
{
	script_pushint(st, need_daily_quest_script_bg_start(script_getstr(st, 2), script_getnum(st, 3), script_getnum(st, 4), script_getstr(st, 5)));
	return SCRIPT_CMD_SUCCESS;
}

// needdq_claim(<20|40|60|80>) for the attached player: 10,000 cash of that tier (v1.5 Phase 5-Lite).
BUILDIN_FUNC(needdq_claim)
{
	map_session_data* sd = nullptr;

	if (!script_rid2sd(sd)) {
		script_pushint(st, NEED_DQ_ERROR);
		return SCRIPT_CMD_SUCCESS;
	}
	script_pushint(st, need_daily_quest_script_claim(sd, script_getnum(st, 2)));
	return SCRIPT_CMD_SUCCESS;
}

// needdq_bg_finish "<Tierra|Flavius|KVM>"; at the official end of a battle (no player needs to be attached).
BUILDIN_FUNC(needdq_bg_finish)
{
	script_pushint(st, need_daily_quest_script_bg_finish(script_getstr(st, 2)));
	return SCRIPT_CMD_SUCCESS;
}

// NEED daily quest (phase 4): needdq_inst_clear "<OGH_HARD|OGH|SKY_FORTRESS>"{,<instance id>};
// Call with each player on the boss map attached (F_NEED_DQ_InstClear).
BUILDIN_FUNC(needdq_inst_clear)
{
	map_session_data* sd = nullptr;

	if (!script_rid2sd(sd)) {
		script_pushint(st, NEED_DQ_ERROR);
		return SCRIPT_CMD_SUCCESS;
	}
	int32 instance_id = script_hasdata(st, 3) ? script_getnum(st, 3) : 0;
	script_pushint(st, need_daily_quest_script_inst_clear(sd, script_getstr(st, 2), instance_id));
	return SCRIPT_CMD_SUCCESS;
}

// NEED stylist: change only the hair color by palette number from the NPC menu.
// needstylistcolor(<palette>{,<mode>})
// The purchase goes through clif_parse_stylist_buy_sub with the matching Hair_Color entry index,
// so costs, checks and pay order are the same as the stylist UI (db/re/stylist.yml).
// mode 0 (default): validate only, cost goes to @need_stylist_price/@need_stylist_item/@need_stylist_box.
// mode 1: purchase.
// mode 2: validate, then show the palette on the player's own client only (nothing saved or charged).
//         With the current color it sends the real color back, so
//         needstylistcolor(getlook(LOOK_HAIR_COLOR),2) clears a preview.
// Returns 1 ok, 0 same as the current color (nothing charged), -1 stylist disabled or no player,
// -2 outside 0~263, -3 outside min/max_hair_color, -4 not in the stylist db, -5 job not allowed,
// -6 several stylist entries share the palette, -7 player busy, -8 purchase failed (zeny/item).
BUILDIN_FUNC(needstylistcolor)
{
	constexpr int32 NEED_STYLIST_HAIR_COLOR_LIMIT = 263;
	map_session_data* sd = nullptr;

	if (!script_rid2sd(sd) || !battle_config.feature_stylist) {
		script_pushint(st, -1);
		return SCRIPT_CMD_SUCCESS;
	}

	int32 palette = script_getnum(st, 2);
	int32 mode = script_hasdata(st, 3) ? script_getnum(st, 3) : 0;

	pc_setreg(sd, add_str("@need_stylist_price"), 0);
	pc_setreg(sd, add_str("@need_stylist_item"), 0);
	pc_setreg(sd, add_str("@need_stylist_box"), 0);

	if (palette < 0 || palette > NEED_STYLIST_HAIR_COLOR_LIMIT) {
		script_pushint(st, -2);
		return SCRIPT_CMD_SUCCESS;
	}

	if (palette < MIN_HAIR_COLOR || palette > MAX_HAIR_COLOR) {
		script_pushint(st, -3);
		return SCRIPT_CMD_SUCCESS;
	}

	if (sd->status.hair_color == palette) {
		if (mode == 2)
			clif_sprite_change(sd, sd->id, LOOK_HAIR_COLOR, palette, 0, SELF);
		script_pushint(st, 0);
		return SCRIPT_CMD_SUCCESS;
	}

	// Index is the client option id, Value is the palette (e.g. Index -1 = Value 0)
	std::shared_ptr<s_stylist_list> list = stylist_db.find(LOOK_HAIR_COLOR);
	std::shared_ptr<s_stylist_entry> entry = nullptr;
	int32 matches = 0;

	if (list != nullptr) {
		for (const auto& it : list->entries) {
			if (it.second->value == static_cast<uint32>(palette)) {
				entry = it.second;
				matches++;
			}
		}
	}

	if (entry == nullptr) {
		script_pushint(st, -4);
		return SCRIPT_CMD_SUCCESS;
	}

	// The UI lets the player pick one of them, here we cannot tell which cost applies
	if (matches > 1) {
		ShowWarning("buildin_needstylistcolor: Hair_Color value %d is used by %d stylist entries, refused.\n", palette, matches);
		script_pushint(st, -6);
		return SCRIPT_CMD_SUCCESS;
	}

	if (!entry->required_jobs.empty() && !util::vector_exists(entry->required_jobs, sd->status.class_)) {
		script_pushint(st, -5);
		return SCRIPT_CMD_SUCCESS;
	}

	std::shared_ptr<s_stylist_costs> costs = ((sd->class_ & MAPID_FIRSTMASK) == MAPID_SUMMONER) ? entry->doram : entry->human;

	if (costs != nullptr) {
		pc_setreg(sd, add_str("@need_stylist_price"), costs->price);
		pc_setreg(sd, add_str("@need_stylist_item"), costs->requiredItem);
		pc_setreg(sd, add_str("@need_stylist_box"), costs->requiredItemBox);
	}

	if (pc_cant_act2(sd)) {
		script_pushint(st, -7);
		return SCRIPT_CMD_SUCCESS;
	}

	if (mode == 2) {
		// Client side only, sd->status.hair_color stays as it is
		clif_sprite_change(sd, sd->id, LOOK_HAIR_COLOR, palette, 0, SELF);
		script_pushint(st, 1);
		return SCRIPT_CMD_SUCCESS;
	}

	if (mode != 1) {
		script_pushint(st, 1);
		return SCRIPT_CMD_SUCCESS;
	}

	if (!clif_parse_stylist_buy_sub(sd, LOOK_HAIR_COLOR, entry->index)) {
		script_pushint(st, -8);
		return SCRIPT_CMD_SUCCESS;
	}

	script_pushint(st, 1);
	return SCRIPT_CMD_SUCCESS;
}

// NEED: 라피네 합성을 스크립트에서 실행한다 (쉐도우 뚝딱상자 + 쉐도우 재활용 코인 메뉴용).
// need_laphine_combine(<상자 아이템 ID>, <인벤 idx>, <수량>{, <인벤 idx>, <수량>...})
// 합성 창 패킷과 같은 need_laphine_synthesis_execute 를 타므로 검사·소비·보상·로그가 같다.
// 반환: 0 성공, 5 수량 오류, 7 재료 오류, -1 요청 무시(형식 오류·칸 수 불일치·상자 스크립트 밖 호출)
BUILDIN_FUNC(need_laphine_combine)
{
	map_session_data* sd = nullptr;
	if (!script_rid2sd(sd)) {
		script_pushint(st, -1);
		return SCRIPT_CMD_SUCCESS;
	}

	t_itemid box_id = static_cast<t_itemid>(script_getnum(st, 2));

	// 그 상자의 아이템 스크립트 안에서만 (상자 1개 소비 조건이 sd->itemid == 상자)
	if (sd->itemid != box_id) {
		ShowError("buildin_need_laphine_combine: called outside of item %u script (itemid %u).\n", box_id, sd->itemid);
		script_pushint(st, -1);
		return SCRIPT_CMD_SUCCESS;
	}

	// 합성 창이 열려 있으면 섞지 않는다
	if (sd->state.laphine_synthesis != 0) {
		script_pushint(st, -1);
		return SCRIPT_CMD_SUCCESS;
	}

	int32 last = script_lastdata(st);

	if (last < 4 || ((last - 2) % 2) != 0) {
		ShowError("buildin_need_laphine_combine: arguments must be <box>, <idx>, <count> pairs.\n");
		script_pushint(st, -1);
		return SCRIPT_CMD_SUCCESS;
	}

	std::vector<s_need_laphine_entry> entries;

	for (int32 i = 3; i < last; i += 2) {
		int32 index = script_getnum(st, i);
		int32 count = script_getnum(st, i + 1);

		if (index < 0 || index >= MAX_INVENTORY || count <= 0 || count > MAX_AMOUNT) {
			script_pushint(st, -1);
			return SCRIPT_CMD_SUCCESS;
		}

		entries.push_back({ static_cast<int16>(index), static_cast<int16>(count) });
	}

	script_pushint(st, need_laphine_synthesis_execute(*sd, box_id, entries));
	return SCRIPT_CMD_SUCCESS;
}

// NEED: need_laphine_accepts(<상자 아이템 ID>, <인벤 idx>) -> 그 칸이 재료 조건을 만족하면 Amount, 아니면 0
BUILDIN_FUNC(need_laphine_accepts)
{
	map_session_data* sd = nullptr;
	if (!script_rid2sd(sd)) {
		script_pushint(st, 0);
		return SCRIPT_CMD_SUCCESS;
	}

	script_pushint(st, need_laphine_synthesis_accepts(*sd, static_cast<t_itemid>(script_getnum(st, 2)), static_cast<int16>(script_getnum(st, 3))));
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(need_vicious_mind_list)
{
	map_session_data* sd = nullptr;
	script_pushint(st, script_rid2sd(sd) ? need_vicious_mind_list(st, *sd, script_getnum(st, 2) != 0) : -1);
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(need_vicious_mind_select)
{
	map_session_data* sd = nullptr;
	script_pushint(st, script_rid2sd(sd) ? need_vicious_mind_select(st, *sd, script_getnum(st, 2), script_getnum(st, 3) != 0) : -1);
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(need_vicious_mind_begin)
{
	map_session_data* sd = nullptr;
	script_pushint(st, script_rid2sd(sd) ? need_vicious_mind_begin(st, *sd, script_getnum(st, 2), script_getnum(st, 3)) : -1);
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(need_vicious_mind_finish)
{
	map_session_data* sd = nullptr;
	script_pushint(st, script_rid2sd(sd) ? need_vicious_mind_finish(st, *sd) : -1);
	return SCRIPT_CMD_SUCCESS;
}

//------------------------------------------------------------
// NEED WoE 2.0 test season (src/map/need_woe.cpp, npc/NEED/woe/)
//------------------------------------------------------------
// needwoeset "<key>",<value>; collects the settings, needwoecommit() checks and activates them.
BUILDIN_FUNC(needwoeset)
{
	script_pushint(st, need_woe_config_set(script_getstr(st, 2), script_getnum64(st, 3)) ? 1 : 0);
	return SCRIPT_CMD_SUCCESS;
}

// needwoecastle "<map>","<exit map>",<x>,<y>; adds a castle to the rotation. Characters without a guild are sent to the exit.
BUILDIN_FUNC(needwoecastle)
{
	script_pushint(st, need_woe_config_castle(script_getstr(st, 2), script_getstr(st, 3), script_getnum(st, 4), script_getnum(st, 5)) ? 1 : 0);
	return SCRIPT_CMD_SUCCESS;
}

// needwoemap() : map of the castle of the week (from the draw to the end of the siege), "" otherwise
BUILDIN_FUNC(needwoemap)
{
	script_pushstrcopy(st, need_woe_castle_map());
	return SCRIPT_CMD_SUCCESS;
}

// needwoezone <id>,<x1>,<y1>,<x2>,<y2>; defense zone of the castle added last
BUILDIN_FUNC(needwoezone)
{
	script_pushint(st, need_woe_config_zone(script_getnum(st, 2), script_getnum(st, 3), script_getnum(st, 4), script_getnum(st, 5), script_getnum(st, 6)) ? 1 : 0);
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(needwoecommit)
{
	script_pushint(st, need_woe_config_commit() ? 1 : 0);
	return SCRIPT_CMD_SUCCESS;
}

// Called from OnAgitInit2: the castle data of the char-server is there.
BUILDIN_FUNC(needwoeready)
{
	need_woe_castles_ready();
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(needwoeinfo)
{
	script_pushint(st, need_woe_info(script_getnum(st, 2)));
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(needwoemy)
{
	map_session_data* sd = nullptr;

	script_pushint(st, script_rid2sd(sd) ? need_woe_my_info(sd, script_getnum(st, 2)) : 0);
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(needwoeconfirm)
{
	map_session_data* sd = nullptr;

	script_pushint(st, script_rid2sd(sd) ? need_woe_confirm(sd) : 0);
	return SCRIPT_CMD_SUCCESS;
}

// Pays what is still owed. Returns the number of rows left (-1 error), sets @need_woe_cash / @need_woe_box.
BUILDIN_FUNC(needwoeclaim)
{
	map_session_data* sd = nullptr;
	int32 cash = 0, boxes = 0, left = -1;

	if (script_rid2sd(sd)) {
		left = need_woe_claim(sd, cash, boxes);
		pc_setreg(sd, add_str("@need_woe_cash"), cash);
		pc_setreg(sd, add_str("@need_woe_box"), boxes);
	}
	script_pushint(st, left);
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(needwoerepair)
{
	map_session_data* sd = nullptr;

	if (script_rid2sd(sd))
		need_woe_note_repair(sd);
	return SCRIPT_CMD_SUCCESS;
}

// Saves the attached character (inventory included) right now.
BUILDIN_FUNC(needwoesave)
{
	map_session_data* sd = nullptr;

	if (script_rid2sd(sd))
		chrif_save(sd, CSAVE_NORMAL | CSAVE_INVENTORY);
	return SCRIPT_CMD_SUCCESS;
}

// needwoefit(<item id array>,<amount array>) : 1 when the attached player can hold all of it (distinct ids).
BUILDIN_FUNC(needwoefit)
{
	map_session_data* sd = nullptr;

	if (!script_rid2sd(sd)) {
		script_pushint(st, 0);
		return SCRIPT_CMD_SUCCESS;
	}
	struct script_data* ids = script_getdata(st, 2);
	struct script_data* amounts = script_getdata(st, 3);
	if (!data_isreference(ids) || !data_isreference(amounts) || is_string_variable(reference_getname(ids)) || is_string_variable(reference_getname(amounts))) {
		ShowError("buildin_needwoefit: two integer arrays are needed.\n");
		script_pushint(st, 0);
		return SCRIPT_CMD_FAILURE;
	}
	const uint32 count = script_array_highest_key(st, sd, reference_getname(ids), reference_getref(ids));
	std::vector<std::pair<t_itemid, int32>> items;
	for (uint32 i = 0; i < count; ++i) {
		items.emplace_back(static_cast<t_itemid>(get_val2_num(st, reference_uid(reference_getid(ids), i), reference_getref(ids))),
			static_cast<int32>(get_val2_num(st, reference_uid(reference_getid(amounts), i), reference_getref(amounts))));
	}
	script_pushint(st, count > 0 && need_woe_fit(sd, items) ? 1 : 0);
	return SCRIPT_CMD_SUCCESS;
}

// needwoeitemname(<item id>,<0 KR / 1 EN>) : for broadcasts that carry both languages.
BUILDIN_FUNC(needwoeitemname)
{
	script_pushstrcopy(st, item_display_name(static_cast<t_itemid>(script_getnum(st, 2)), script_getnum(st, 3) != 0 ? NEED_LANG_EN : NEED_LANG_KR));
	return SCRIPT_CMD_SUCCESS;
}

// needwoelog "<action>",<item>,<amount>,<zeny>,"<detail>";
BUILDIN_FUNC(needwoelog)
{
	map_session_data* sd = st->rid != 0 ? map_id2sd(st->rid) : nullptr;

	need_woe_log(sd, script_getstr(st, 2), static_cast<t_itemid>(script_getnum(st, 3)), script_getnum(st, 4), script_getnum64(st, 5), script_getstr(st, 6));
	return SCRIPT_CMD_SUCCESS;
}

// Test servers only (need_woe_test: yes): 1 clock, 2 speed, 3 flush, 4 allow today's siege again
BUILDIN_FUNC(needwoetest)
{
	script_pushint(st, need_woe_test(script_getnum(st, 2), script_getnum64(st, 3)));
	return SCRIPT_CMD_SUCCESS;
}
