// Fixed allowlisted game-host queue consumer. Included by int_mail.cpp.
static Sql* gm_sql_handle = nullptr;
static int32 need_gm_mail_timer = INVALID_TIMER;

static bool need_gm_mail_transactional()
{
	if( SQL_ERROR == Sql_Query(gm_sql_handle,
		"SELECT COUNT(*) FROM information_schema.TABLES WHERE ENGINE='InnoDB' "
		"AND ((TABLE_SCHEMA=DATABASE() AND TABLE_NAME IN ('%s','%s')) "
		"OR (TABLE_SCHEMA='need_gm' AND TABLE_NAME IN ('jobs','control','allowed_items')))",
		schema_config.mail_db, schema_config.mail_attachment_db) )
		return false;
	char* values = nullptr;
	bool valid = SQL_SUCCESS == Sql_NextRow(gm_sql_handle) &&
		SQL_SUCCESS == Sql_GetData(gm_sql_handle, 0, &values, nullptr) &&
		values && std::strcmp(values, "5") == 0;
	Sql_FreeResult(gm_sql_handle);
	return valid;
}

static std::string need_gm_field(int32 column)
{
	char* data = nullptr;
	size_t length = 0;
	if( SQL_SUCCESS == Sql_GetData(gm_sql_handle, column, &data, &length) && data )
		return std::string(data, length);
	return {};
}

static uint32 need_gm_number(int32 column)
{
	return static_cast<uint32>(std::strtoul(need_gm_field(column).c_str(), nullptr, 10));
}

static void need_gm_reject(const std::string& id, const char* reason)
{
	Sql_Query(gm_sql_handle, "UPDATE need_gm.jobs SET state='failed',error_code='%s',finished=UNIX_TIMESTAMP() "
		"WHERE id='%s' AND state='processing'", reason, id.c_str());
}

static TIMER_FUNC(need_gm_mail_tick)
{
	if( SQL_ERROR == Sql_QueryStr(gm_sql_handle,
		"SELECT j.id,j.account_id,j.char_id,j.title,j.body,j.item_id,j.amount,j.zeny "
		"FROM need_gm.jobs j JOIN need_gm.control ctl ON ctl.id=1 AND ctl.enabled=1 "
		"AND ctl.charset=j.charset AND ctl.charset=@@character_set_client "
		"WHERE j.state='queued' AND j.expires>=UNIX_TIMESTAMP() ORDER BY j.created,j.id LIMIT 1") )
		return 0;
	if( SQL_SUCCESS != Sql_NextRow(gm_sql_handle) ){
		Sql_FreeResult(gm_sql_handle);
		return 0;
	}
	const std::string job_id = need_gm_field(0);
	const uint32 account = need_gm_number(1), character = need_gm_number(2);
	const std::string title = need_gm_field(3), text = need_gm_field(4);
	const uint32 item_id = need_gm_number(5), quantity = need_gm_number(6), zeny = need_gm_number(7);
	Sql_FreeResult(gm_sql_handle);
	if( job_id.size() != 32 || job_id.find_first_not_of("0123456789abcdef") != std::string::npos )
		return 0;
	if( SQL_ERROR == Sql_Query(gm_sql_handle,
		"UPDATE need_gm.jobs j JOIN need_gm.control ctl ON ctl.id=1 AND ctl.enabled=1 "
		"AND ctl.charset=j.charset AND ctl.charset=@@character_set_client "
		"SET j.state='processing',j.started=UNIX_TIMESTAMP() "
		"WHERE j.id='%s' AND j.state='queued' AND j.expires>=UNIX_TIMESTAMP()", job_id.c_str()) ||
		Sql_NumRowsAffected(gm_sql_handle) != 1 )
		return 0;

	const std::string body = text + "\n\n[NEED-GM " + job_id + "]";
	if( account == 0 || character == 0 || character > INT32_MAX || title.empty() || text.empty() ||
		title.size() >= MAIL_TITLE_LENGTH || body.size() >= MAIL_BODY_LENGTH ||
		title.find('\0') != std::string::npos || body.find('\0') != std::string::npos ||
		(item_id == 0) != (quantity == 0) || quantity > MAX_AMOUNT || zeny > MAX_ZENY ){
		need_gm_reject(job_id, "invalid");
		return 0;
	}
	if( !need_gm_mail_transactional() ){
		need_gm_reject(job_id, "engine");
		return 0;
	}
	if( SQL_ERROR == Sql_Query(gm_sql_handle,
		"SELECT ctl.max_zeny,COALESCE(a.max_quantity,0) FROM need_gm.control ctl "
		"LEFT JOIN need_gm.allowed_items a ON a.item_id=%u WHERE ctl.id=1 AND ctl.enabled=1", item_id) )
		return 0;
	bool allowed = SQL_SUCCESS == Sql_NextRow(gm_sql_handle) &&
		zeny <= need_gm_number(0) && quantity <= need_gm_number(1);
	Sql_FreeResult(gm_sql_handle);
	if( !allowed ){
		need_gm_reject(job_id, "policy");
		return 0;
	}
	if( SQL_ERROR == Sql_Query(gm_sql_handle,
		"SELECT c.name FROM `%s` c JOIN login a ON a.account_id=c.account_id "
		"WHERE c.char_id=%u AND c.account_id=%u AND c.delete_date=0 AND a.sex IN ('M','F') "
		"AND a.state=0 AND a.unban_time<=UNIX_TIMESTAMP() "
		"AND (a.expiration_time=0 OR a.expiration_time>=UNIX_TIMESTAMP())",
		schema_config.char_db, character, account) )
		return 0;
	std::string name;
	if( SQL_SUCCESS == Sql_NextRow(gm_sql_handle) )
		name = need_gm_field(0);
	Sql_FreeResult(gm_sql_handle);
	if( name.empty() || name.size() >= NAME_LENGTH ){
		need_gm_reject(job_id, "recipient");
		return 0;
	}
	if( SQL_ERROR == Sql_Query(gm_sql_handle,
		"SELECT COUNT(*) FROM `%s` WHERE dest_id=%u AND status<3",
		schema_config.mail_db, character) )
		return 0;
	bool slot = SQL_SUCCESS == Sql_NextRow(gm_sql_handle) && need_gm_number(0) < MAIL_MAX_INBOX;
	Sql_FreeResult(gm_sql_handle);
	if( !slot ){
		need_gm_reject(job_id, "mailbox_full");
		return 0;
	}
	mail_message message{};
	safestrncpy(message.send_name, "NEED GM", NAME_LENGTH);
	message.dest_id = character;
	safestrncpy(message.dest_name, name.c_str(), NAME_LENGTH);
	safestrncpy(message.title, title.c_str(), MAIL_TITLE_LENGTH);
	safestrncpy(message.body, body.c_str(), MAIL_BODY_LENGTH);
	message.zeny = zeny;
	message.timestamp = time(nullptr);
	message.type = MAIL_INBOX_NORMAL;
	message.status = MAIL_NEW;
	message.item[0].nameid = item_id;
	message.item[0].amount = quantity;
	message.item[0].identify = item_id != 0;
	if( mail_save_transaction(gm_sql_handle, &message, job_id.c_str()) > 0 ){
		mapif_Mail_new(&message);
		ShowInfo("NEED GM job %s committed as mail %d.\n", job_id.c_str(), message.id);
	}else{
		// The claim is irreversible. A broken connection can hide a successful COMMIT.
		ShowWarning("NEED GM job %s needs reconciliation.\n", job_id.c_str());
	}
	return 0;
}
