// The prototype accepts only isolated accounts and an explicitly seeded fixture ledger.
// The fixture inventory save records a receipt in the same SQL transaction as the item.

using DonationFixtureSql = std::unique_ptr<Sql, decltype(&Sql_Free)>;

static map_session_data* donation_fixture_actor(script_state* st)
{
	npc_data* npc = map_id2nd(st->oid);
	if( !npc || std::strcmp(npc->exname, "Donation Egg Clerk#need_m4_donation") != 0 )
		return nullptr;
	return map_id2sd(st->rid);
}

static bool donation_fixture_reconcile(Sql* db, uint32 account)
{
	return SQL_SUCCESS == Sql_Query(db,
		"UPDATE need_donation_fixture.claims c JOIN need_donation_fixture.inventory_receipts r ON r.claim_id=c.id "
		"SET c.state='granted',c.updated=UNIX_TIMESTAMP() "
		"WHERE c.account_id=%u AND c.state IN ('reserved','awaiting_save') "
		"AND c.quantity=(SELECT SUM(a.quantity) FROM need_donation_fixture.claim_allocations a WHERE a.claim_id=c.id)",
		account);
}

BUILDIN_FUNC(need_donation_fixture_enabled)
{
	script_pushint(st, map_donation_fixture_enabled());
	return SCRIPT_CMD_SUCCESS;
}

BUILDIN_FUNC(need_donation_fixture_refresh)
{
	map_session_data* sd = donation_fixture_actor(st);
	DonationFixtureSql db(sd ? map_open_donation_fixture_sql() : nullptr, Sql_Free);
	script_pushint(st, db && donation_fixture_reconcile(db.get(), sd->status.account_id));
	return SCRIPT_CMD_SUCCESS;
}

static uint64 donation_fixture_reserve(Sql* db, const map_session_data& sd, uint32 item, uint32 amount)
{
	if( SQL_SUCCESS != Sql_QueryStr(db, "START TRANSACTION") )
		return 0;
	const auto rollback = [db]() -> uint64 {
		Sql_QueryStr(db, "ROLLBACK");
		return 0;
	};
	// Same lock order as the fixture bridge. An accepted reservation precedes a later freeze.
	if( SQL_SUCCESS != Sql_QueryStr(db,
		"SELECT id FROM need_donation_fixture.control WHERE id=1 AND enabled=1 FOR UPDATE") )
		return rollback();
	const bool enabled = Sql_NextRow(db) == SQL_SUCCESS;
	Sql_FreeResult(db);
	if( !enabled )
		return rollback();

	const auto account = sd.status.account_id;
	if( SQL_SUCCESS != Sql_Query(db,
		"SELECT e.transaction_id,e.policy,e.remaining FROM need_donation_fixture.entitlements e "
		"JOIN need_donation_fixture.choices p ON p.policy=e.policy AND p.item_id=%u AND p.max_per_claim>=%u "
		"WHERE e.account_id=%u AND e.state='ready' AND e.remaining>0 AND NOT EXISTS "
		"(SELECT 1 FROM need_donation_fixture.claims c WHERE c.active_account=%u) "
		"ORDER BY e.created,e.transaction_id FOR UPDATE", item, amount, account, account) )
		return rollback();
	struct Allocation { std::string transaction, policy; uint32 quantity; };
	std::vector<Allocation> available;
	std::unordered_map<std::string, uint32> totals;
	while( Sql_NextRow(db) == SQL_SUCCESS ){
		char* transaction = nullptr;
		char* policy = nullptr;
		char* remaining = nullptr;
		Sql_GetData(db, 0, &transaction, nullptr);
		Sql_GetData(db, 1, &policy, nullptr);
		Sql_GetData(db, 2, &remaining, nullptr);
		if( !transaction || !policy || !remaining ){
			Sql_FreeResult(db);
			return rollback();
		}
		std::string key(transaction);
		if( key.empty() || key.size() > 80 ||
			key.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") != std::string::npos ){
			Sql_FreeResult(db);
			return rollback();
		}
		const auto units = static_cast<uint32>(std::strtoul(remaining, nullptr, 10));
		available.push_back({key, policy, units});
		totals[policy] = std::min(amount, totals[policy] + units);
	}
	Sql_FreeResult(db);
	const auto first = std::find_if(available.begin(), available.end(), [&](const Allocation& row){
		return totals.at(row.policy) >= amount;
	});
	if( first == available.end() || SQL_SUCCESS != Sql_Query(db,
		"INSERT INTO need_donation_fixture.claims(transaction_id,account_id,char_id,item_id,quantity,state,created,updated) "
		"VALUES('%s',%u,%u,%u,%u,'reserved',UNIX_TIMESTAMP(),UNIX_TIMESTAMP())",
		first->transaction.c_str(), account, sd.status.char_id, item, amount) )
		return rollback();

	const uint64 claim = Sql_LastInsertId(db);
	// Normal rAthena UIDs use the positive char_id as the high word.
	const uint64 marker = (UINT64_C(1) << 63) | claim;
	if( !claim || claim >= (UINT64_C(1) << 63) || SQL_SUCCESS != Sql_Query(db,
		"UPDATE need_donation_fixture.claims SET unique_item=%" PRIu64 " WHERE id=%" PRIu64 " AND @@in_transaction=1",
		marker, claim) || Sql_NumRowsAffected(db) != 1 )
		return rollback();
	uint32 remaining = amount;
	for( auto row = first; row != available.end() && remaining > 0; ++row ){
		if( row->policy != first->policy )
			continue;
		const auto units = std::min(remaining, row->quantity);
		if( SQL_SUCCESS != Sql_Query(db,
			"UPDATE need_donation_fixture.entitlements SET remaining=remaining-%u "
			"WHERE transaction_id='%s' AND account_id=%u AND state='ready' AND remaining>=%u",
			units, row->transaction.c_str(), account, units) || Sql_NumRowsAffected(db) != 1 ||
			SQL_SUCCESS != Sql_Query(db,
			"INSERT INTO need_donation_fixture.claim_allocations VALUES(%" PRIu64 ",'%s',%u)",
			claim, row->transaction.c_str(), units) )
			return rollback();
		remaining -= units;
	}
	if( remaining )
		return rollback();
	// If a COMMIT response is lost, the reserved row is never replayed.
	if( SQL_SUCCESS != Sql_QueryStr(db, "COMMIT") )
		return 0;
	return claim;
}

static bool donation_fixture_reject(Sql* db, uint64 claim)
{
	if( SQL_SUCCESS != Sql_QueryStr(db, "START TRANSACTION") )
		return false;
	if( SQL_SUCCESS == Sql_Query(db,
		"SELECT COUNT(*),SUM(a.quantity)=c.quantity FROM need_donation_fixture.claims c "
		"JOIN need_donation_fixture.claim_allocations a ON a.claim_id=c.id "
		"WHERE c.id=%" PRIu64 " AND c.state='reserved' GROUP BY c.id,c.quantity", claim) ){
		char* count = nullptr;
		char* balanced = nullptr;
		if( Sql_NextRow(db) == SQL_SUCCESS ){
			Sql_GetData(db, 0, &count, nullptr);
			Sql_GetData(db, 1, &balanced, nullptr);
		}
		const auto size = count && balanced && std::strcmp(balanced, "1") == 0 ?
			static_cast<uint32>(std::strtoul(count, nullptr, 10)) : 0;
		Sql_FreeResult(db);
		if( size && SQL_SUCCESS == Sql_Query(db,
			"UPDATE need_donation_fixture.entitlements e JOIN need_donation_fixture.claim_allocations a USING(transaction_id) "
			"JOIN need_donation_fixture.claims c ON c.id=a.claim_id AND c.account_id=e.account_id "
			"SET e.remaining=e.remaining+a.quantity WHERE c.id=%" PRIu64
			" AND c.state='reserved' AND e.remaining+a.quantity<=e.total", claim) &&
			Sql_NumRowsAffected(db) == size && SQL_SUCCESS == Sql_Query(db,
			"UPDATE need_donation_fixture.claims SET state='rejected',updated=UNIX_TIMESTAMP() "
			"WHERE id=%" PRIu64 " AND state='reserved'", claim) && Sql_NumRowsAffected(db) == 1 )
			return SQL_SUCCESS == Sql_QueryStr(db, "COMMIT");
	}
	Sql_QueryStr(db, "ROLLBACK");
	return false;
}

BUILDIN_FUNC(need_donation_fixture_claim)
{
	map_session_data* sd = donation_fixture_actor(st);
	const auto item_input = script_getnum(st, 2);
	const auto qty_input = script_getnum(st, 3);
	if( !sd || !map_donation_fixture_enabled() || item_input <= 0 || item_input > UINT32_MAX ||
		qty_input <= 0 || qty_input > 5 ){
		script_pushint(st, -1);
		return SCRIPT_CMD_SUCCESS;
	}
	const auto item_id = static_cast<t_itemid>(item_input);
	const auto amount = static_cast<uint32>(qty_input);
	if( !need_lucky_egg_db.exists(item_id) || !item_db.find(item_id) ){
		script_pushint(st, -1);
		return SCRIPT_CMD_SUCCESS;
	}
	DonationFixtureSql db(map_open_donation_fixture_sql(), Sql_Free);
	if( !db || !donation_fixture_reconcile(db.get(), sd->status.account_id) ){
		script_pushint(st, -4);
		return SCRIPT_CMD_SUCCESS;
	}
	const uint64 claim = donation_fixture_reserve(db.get(), *sd, item_id, amount);
	if( !claim ){
		script_pushint(st, -2);
		return SCRIPT_CMD_SUCCESS;
	}
	struct item item{};
	item.nameid = item_id;
	item.unique_id = (UINT64_C(1) << 63) | claim;
	const auto result = pc_additem(sd, &item, amount, LOG_TYPE_NPC);
	if( result != ADDITEM_SUCCESS ){
		script_pushint(st, donation_fixture_reject(db.get(), claim) ? -3 : -4);
		return SCRIPT_CMD_SUCCESS;
	}
	Sql_Query(db.get(), "UPDATE need_donation_fixture.claims SET state='awaiting_save',updated=UNIX_TIMESTAMP() "
		"WHERE id=%" PRIu64 " AND state='reserved'", claim);
	chrif_save(sd, CSAVE_INVENTORY);
	script_pushint(st, 1);
	return SCRIPT_CMD_SUCCESS;
}
