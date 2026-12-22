// NEED Q&A bot (@ask) - map-server half
// Licensed under GNU GPL - see LICENCE in the main folder
//
// A player types "@ask <question>" (Korean alias @질문). The map-server sends one ASK frame over
// the loopback link that need_chat_translate already keeps to the local relay process, and shows
// the answer to that one player when it comes back. The map-server never talks to an external
// service and never waits: no answer within need_qa_timeout just prints a "try again" line.
// The bot has no power over the game: its output is only ever text shown to the asker.

#ifndef NEED_QA_HPP
#define NEED_QA_HPP

#include <common/cbasetypes.hpp>

class map_session_data;

void do_init_need_qa( void );
void do_final_need_qa( void );

/// body of @ask (registered in atcommand.cpp)
int32 need_qa_cmd_ask( int32 fd, map_session_data* sd, const char* message );

/// an ANSWER frame arrived from the relay (status: e_need_ct_status)
void need_qa_on_answer( uint32 req_id, uint8 status, const char* text, size_t len );

#endif /* NEED_QA_HPP */
