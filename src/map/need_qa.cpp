// NEED Q&A bot (@ask) - map-server half
// Licensed under GNU GPL - see LICENCE in the main folder
//
// See need_qa.hpp for the design. Everything runs on the map-server main loop.

#include "need_qa.hpp"

#include <algorithm>
#include <cstring>
#include <string>
#include <unordered_map>

#include <common/nullpo.hpp>
#include <common/socket.hpp>
#include <common/strlib.hpp>
#include <common/timer.hpp>

#include "battle.hpp"
#include "clif.hpp"
#include "map.hpp"
#include "need_chat_translate.hpp"
#include "pc.hpp"
#include "pc_groups.hpp"

#include "need_qa_strings.inc"

static constexpr size_t NQA_MAX_QUESTION = 200;	// CP949 bytes
static constexpr size_t NQA_MAX_INFLIGHT = 32;	// questions waiting for an answer, whole map-server
static constexpr int32 NQA_MAX_LINES = 8;		// answer lines shown (the relay already wraps and caps)

struct s_nqa_pending {
	uint32 account_id;	// limits count per account, so that changing characters does not reset them
	uint32 char_id;		// the answer goes only to the character that asked
	t_tick expire;
};

static std::unordered_map<uint32, s_nqa_pending> nqa_pending;	// req_id -> asker
static std::unordered_map<uint32, t_tick> nqa_last;				// account_id -> when it last asked
static uint32 nqa_next_req_id = 1;

static int32 nqa_ui_lang( const map_session_data* sd ){
	return sd->need_lang == NEED_LANG_EN ? 1 : 0;
}

static bool nqa_is_waiting( uint32 account_id ){
	for( const auto& pair : nqa_pending ){
		if( pair.second.account_id == account_id )
			return true;
	}
	return false;
}

int32 need_qa_cmd_ask( int32 fd, map_session_data* sd, const char* message ){
	nullpo_retr( -1, sd );

	// every refusal returns 0: the line printed here already explains it, "@ask failed." would not
	int32 l = nqa_ui_lang( sd );

	if( !battle_config.need_qa || pc_get_group_level( sd ) < battle_config.need_qa_min_level ){
		clif_displaymessage( fd, NQA_S_OFF[l] );
		return 0;
	}

	const char* text = message != nullptr ? message : "";

	while( *text == ' ' )
		text++;

	size_t len = strlen( text );

	while( len > 0 && text[len - 1] == ' ' )
		len--;

	if( len == 0 ){
		clif_displaymessage( fd, NQA_S_USAGE[l] );
		clif_displaymessage( fd, NQA_S_NOTICE[l] );
		return 0;
	}
	if( len > NQA_MAX_QUESTION ){
		clif_displaymessage( fd, NQA_S_TOO_LONG[l] );
		return 0;
	}

	uint32 aid = sd->status.account_id;
	t_tick now = gettick();

	if( nqa_is_waiting( aid ) ){
		clif_displaymessage( fd, NQA_S_WAITING[l] );
		return 0;
	}

	auto last = nqa_last.find( aid );

	if( last != nqa_last.end() && DIFF_TICK( now, last->second ) < static_cast<t_tick>( battle_config.need_qa_cooldown ) * 1000 ){
		clif_displaymessage( fd, NQA_S_COOLDOWN[l] );
		return 0;
	}

	int32 relay = need_ct_relay_fd();

	if( relay < 0 ){
		clif_displaymessage( fd, NQA_S_UNAVAILABLE[l] );
		return 0;
	}
	if( nqa_pending.size() >= NQA_MAX_INFLIGHT ){
		clif_displaymessage( fd, NQA_S_BUSY[l] );
		return 0;
	}

	uint32 req_id = nqa_next_req_id++;

	if( nqa_next_req_id == 0 )
		nqa_next_req_id = 1;

	const uint16 flen = static_cast<uint16>( NCT_ASK_HEADER + len );

	WFIFOHEAD( relay, flen );
	WFIFOW( relay, 0 ) = NCT_CMD_ASK;
	WFIFOW( relay, 2 ) = flen;
	WFIFOL( relay, 4 ) = req_id;
	WFIFOL( relay, 8 ) = aid;
	WFIFOL( relay, 12 ) = battle_config.need_qa_timeout;
	WFIFOB( relay, 16 ) = static_cast<uint8>( l );
	WFIFOB( relay, 17 ) = 0;
	WFIFOW( relay, 18 ) = 0;
	memcpy( WFIFOP( relay, NCT_ASK_HEADER ), text, len );
	WFIFOSET( relay, flen );

	nqa_pending[req_id] = { aid, sd->status.char_id, now + battle_config.need_qa_timeout };
	nqa_last[aid] = now;
	clif_displaymessage( fd, NQA_S_SENT[l] );
	return 0;
}

void need_qa_on_answer( uint32 req_id, uint8 status, const char* text, size_t len ){
	auto it = nqa_pending.find( req_id );

	if( it == nqa_pending.end() )
		return;	// expired, the player already got the timeout line

	uint32 cid = it->second.char_id;

	nqa_pending.erase( it );

	map_session_data* sd = map_charid2sd( cid );

	if( sd == nullptr || !session_isActive( sd->fd ) )
		return;

	int32 l = nqa_ui_lang( sd );

	switch( status ){
		case NCT_ST_OK:
		case NCT_ST_CACHED:
			break;
		case NCT_ST_SKIP:
			clif_displaymessage( sd->fd, NQA_S_USAGE[l] );
			return;
		case NCT_ST_QUOTA:
			clif_displaymessage( sd->fd, NQA_S_LIMIT[l] );
			return;
		case NCT_ST_BUDGET:
		case NCT_ST_DISABLED:
			clif_displaymessage( sd->fd, NQA_S_UNAVAILABLE[l] );
			return;
		case NCT_ST_REFUSED:
			clif_displaymessage( sd->fd, NQA_S_REFUSED[l] );
			return;
		case NCT_ST_TIMEOUT:
			clif_displaymessage( sd->fd, NQA_S_TIMEOUT[l] );
			return;
		default:
			clif_displaymessage( sd->fd, NQA_S_ERROR[l] );
			return;
	}

	// '\n' separates display lines; every other control byte is dropped
	std::string line;
	int32 shown = 0;

	for( size_t i = 0; i <= len && shown < NQA_MAX_LINES; i++ ){
		uint8 c = i < len ? static_cast<uint8>( text[i] ) : '\n';

		if( c == '\0' )
			c = '\n';
		if( c != '\n' ){
			if( c >= 0x20 && c != 0x7F )
				line += static_cast<char>( c );
			continue;
		}
		if( line.empty() )
			continue;

		char out[CHAT_SIZE_MAX];

		safesnprintf( out, sizeof( out ), "%s %s", NQA_S_PREFIX[l], line.c_str() );
		clif_displaymessage( sd->fd, out );
		line.clear();
		shown++;
	}
	if( shown == 0 )
		clif_displaymessage( sd->fd, NQA_S_ERROR[l] );
}

static TIMER_FUNC( nqa_timer ){
	for( auto it = nqa_pending.begin(); it != nqa_pending.end(); ){
		if( DIFF_TICK( tick, it->second.expire ) <= 0 ){
			++it;
			continue;
		}

		map_session_data* sd = map_charid2sd( it->second.char_id );

		if( sd != nullptr && session_isActive( sd->fd ) )
			clif_displaymessage( sd->fd, NQA_S_TIMEOUT[nqa_ui_lang( sd )] );
		it = nqa_pending.erase( it );
	}

	// forget cooldowns that are over
	for( auto it = nqa_last.begin(); it != nqa_last.end(); ){
		if( DIFF_TICK( tick, it->second ) >= static_cast<t_tick>( battle_config.need_qa_cooldown ) * 1000 )
			it = nqa_last.erase( it );
		else
			++it;
	}
	return 0;
}

void do_init_need_qa( void ){
	add_timer_func_list( nqa_timer, "need_qa_timer" );
	add_timer_interval( gettick() + 1000, nqa_timer, 0, 0, 1000 );
}

void do_final_need_qa( void ){
	nqa_pending.clear();
	nqa_last.clear();
}
