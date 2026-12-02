#ifndef NEED_VICIOUS_MIND_PERSISTENCE_HPP
#define NEED_VICIOUS_MIND_PERSISTENCE_HPP

#include <string_view>

#include "sql.hpp"

inline bool need_vicious_mind_table(std::string_view name) {
	return !name.empty() && name.size() <= 63 &&
		name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_") == name.npos;
}

inline bool need_vicious_mind_lock(Sql* sql, uint32 cid) {
	if (Sql_Query(sql, "SELECT GET_LOCK('need_vicious_mind_%u', 2)", cid) != SQL_SUCCESS)
		return false;

	char* value = nullptr;
	const bool locked = Sql_NextRow(sql) == SQL_SUCCESS &&
		Sql_GetData(sql, 0, &value, nullptr) == SQL_SUCCESS && value && *value == '1';
	Sql_FreeResult(sql);
	return locked;
}

inline bool need_vicious_mind_unlock(Sql* sql, uint32 cid) {
	if (Sql_Query(sql, "SELECT RELEASE_LOCK('need_vicious_mind_%u')", cid) != SQL_SUCCESS)
		return false;

	char* value = nullptr;
	const bool unlocked = Sql_NextRow(sql) == SQL_SUCCESS &&
		Sql_GetData(sql, 0, &value, nullptr) == SQL_SUCCESS && value && *value == '1';
	Sql_FreeResult(sql);
	return unlocked;
}

#endif
