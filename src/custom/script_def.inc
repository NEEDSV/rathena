// Copyright (c) rAthena Dev Teams - Licensed under GNU GPL
// For more information, see LICENCE in the main folder

/**
 * Custom Script Commands
 * Place the definition of custom script commands in this file.
 * Format:
 *	BUILDIN_DEF(command_name,"parameters"),
 **/

//BUILDIN_DEF(example,""),

#ifdef NEED_DONATION_FIXTURE_BUILD
BUILDIN_DEF(need_donation_fixture_enabled,""),
BUILDIN_DEF(need_donation_fixture_refresh,""),
BUILDIN_DEF(need_donation_fixture_claim,"ii"),
#endif

BUILDIN_DEF(need_register_equipment_build,"iss"),
BUILDIN_DEF(need_get_equipment_build_count,""),
BUILDIN_DEF(need_show_last_equipment_build,""),
BUILDIN_DEF(need_equipment_build_category_name,"i"),
BUILDIN_DEF(need_equipment_build_status_name,"i"),
BUILDIN_DEF(need_equipment_build_is_admin,""),
BUILDIN_DEF(need_get_admin_equipment_build_list,"ii"),
BUILDIN_DEF(need_search_admin_equipment_builds,"isi"),
BUILDIN_DEF(need_get_public_equipment_build_jobs,"i"),
BUILDIN_DEF(need_get_public_equipment_build_list,"iiii"),
BUILDIN_DEF(need_get_my_equipment_build_list,"i"),
BUILDIN_DEF(need_show_admin_equipment_build,"i"),
BUILDIN_DEF(need_show_public_equipment_build,"i"),
BUILDIN_DEF(need_show_my_equipment_build,"i"),
BUILDIN_DEF(need_open_equipment_build_window,"ii"),
BUILDIN_DEF(need_review_equipment_build,"iis"),
BUILDIN_DEF(need_approve_equipment_build,"iii"),
BUILDIN_DEF(need_cancel_equipment_build,"i"),
BUILDIN_DEF(need_toggle_equipment_build_like,"i"),
BUILDIN_DEF(need_get_my_equipment_build_reward_list,"i"),
BUILDIN_DEF(need_show_my_equipment_build_reward,"i"),
BUILDIN_DEF(need_claim_equipment_build_reward,"i"),

BUILDIN_DEF(clearmapskillunits, "s"),

// NEED 2026 halloween event: jack game reward and Jack's Candy (6532) through the shared daily ledger.
BUILDIN_DEF(needhalloweenjack,"i"),
BUILDIN_DEF(needhalloweencandy,""),
// NEED Winter Festival 2026: event clock / phase and the event boss damage ledger.
BUILDIN_DEF(needwinterclock,"i"),
BUILDIN_DEF(needwinterboss,"ii"),
#ifdef NEED_WINTER_TEST_BUILD
BUILDIN_DEF(needwinterdroptest,"iiii"),
#endif
BUILDIN_DEF(needeventhub_refresh,"?"),

// NEED daily quest (phase 1): status / accept / re-accept / submit.
BUILDIN_DEF(needdq_status,""),
BUILDIN_DEF(needdq_accept,""),
BUILDIN_DEF(needdq_reaccept,""),
BUILDIN_DEF(needdq_submit,""),
BUILDIN_DEF(needdq_bg_start,"siis"),
BUILDIN_DEF(needdq_bg_finish,"s"),
BUILDIN_DEF(needdq_claim,"i"),
BUILDIN_DEF(needdq_inst_clear,"s?"),

// NEED stylist: hair color by palette number, paid through the stylist UI purchase routine.
BUILDIN_DEF(needstylistcolor,"i?"),

BUILDIN_DEF(instance_ip_complete,"i"),
BUILDIN_DEF(instance_ip_reward_remaining,"?"),
BUILDIN_DEF(instance_ip_reward_limit,"?"),

BUILDIN_DEF(skillselectmenu,"*"),
BUILDIN_DEF(skillselectmenuarray,"r"),
BUILDIN_DEF(getskillname,"v"),
BUILDIN_DEF(getskilldesc,"v"),
BUILDIN_DEF(getplagiarizedskill,"?"),
BUILDIN_DEF(getplagiarizedskilllv,"?"),
BUILDIN_DEF(getskillid,"s"),
BUILDIN_DEF(storagegetitem, "ii"),

BUILDIN_DEF(storageshopcategories, ""),
BUILDIN_DEF(storageshopitemcount, "i"),
BUILDIN_DEF(storageshopitem, "ii"),
BUILDIN_DEF(storageshopprice, "i"),
BUILDIN_DEF(storageshopmaxqty, "i"),
BUILDIN_DEF(storageshopbuy, "ii?"),
BUILDIN_DEF(storageshoptarget, ""),
BUILDIN_DEF(storageshopsettarget, "i"),
BUILDIN_DEF(storageshopunlocked, "i"),
BUILDIN_DEF(storageshopprepare, "?"),
BUILDIN_DEF(need_laphine_combine, "iii*"),
BUILDIN_DEF(need_laphine_accepts, "ii"),

BUILDIN_DEF(need_vicious_mind_list,"i"),
BUILDIN_DEF(need_vicious_mind_select,"ii"),
BUILDIN_DEF(need_vicious_mind_begin,"ii"),
BUILDIN_DEF(need_vicious_mind_finish,""),

BUILDIN_DEF(needwoeset,"sv"),
BUILDIN_DEF(needwoecastle,"ssii"),
BUILDIN_DEF(needwoezone,"iiiii"),
BUILDIN_DEF(needwoemap,""),
BUILDIN_DEF(needwoecommit,""),
BUILDIN_DEF(needwoeready,""),
BUILDIN_DEF(needwoeinfo,"i"),
BUILDIN_DEF(needwoemy,"i"),
BUILDIN_DEF(needwoeconfirm,""),
BUILDIN_DEF(needwoeclaim,""),
BUILDIN_DEF(needwoerepair,""),
BUILDIN_DEF(needwoesave,""),
BUILDIN_DEF(needwoefit,"rr"),
BUILDIN_DEF(needwoeitemname,"ii"),
BUILDIN_DEF(needwoelog,"siiis"),
BUILDIN_DEF(needwoetest,"ii"),
