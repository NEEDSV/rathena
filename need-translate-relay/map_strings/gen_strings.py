#!/usr/bin/env python3
"""NEED Chat Translate v1 - generate src/map/need_chat_translate_strings.inc.

The map-server talks to the client in CP949, and atcommand.cpp-style sources are compiled by
MSVC with the cp949 code page, so Korean literals in C++ are kept as octal escapes of their
CP949 bytes. The readable text lives here; run this script after editing it:

    python need-translate-relay/map_strings/gen_strings.py

Each entry: C identifier -> (Korean text, English text). Both are emitted as
`static const char* const NCT_S_<ID>[2] = { "<kr cp949>", "<en>" };`
"""
import os
import sys

STRINGS = [
    # display prefixes of a translated line
    ("PREFIX", "[번역]", "[TL]"),
    ("CH_SAY", "", ""),
    ("CH_CHATROOM", "(채팅방) ", "(Chat room) "),
    ("CH_CHANNEL", "", ""),
    ("CH_PARTY", "(파티) ", "(Party) "),
    ("CH_GUILD", "(길드) ", "(Guild) "),
    ("CH_BG", "(전장) ", "(BG) "),
    ("CH_CLAN", "(클랜) ", "(Clan) "),
    ("CH_WHISPER", "(귓속말) ", "(Whisper) "),
    # language names
    ("LANG_AUTO", "자동(클라이언트 언어)", "auto (client language)"),
    ("LANG_KO", "한국어", "Korean"),
    ("LANG_EN", "영어", "English"),
    # @translate / @번역
    ("RECV_ON", "[번역] 자동번역 받기: 켜짐 / 표시 언어: %s", "[TL] Auto-translate: ON / display language: %s"),
    ("RECV_OFF", "[번역] 자동번역 받기: 꺼짐", "[TL] Auto-translate: OFF"),
    ("RECV_DEFAULT", "[번역] (아직 직접 설정하지 않아 서버 기본값을 따릅니다)", "[TL] (not set yet - the server default applies)"),
    ("BLOCK_ON", "[번역] 내 채팅 번역 거부: 켜짐 - 내 채팅은 번역되거나 외부로 전송되지 않습니다", "[TL] Translation opt-out: ON - your chat is never translated or sent out"),
    ("BLOCK_OFF", "[번역] 내 채팅 번역 거부: 꺼짐", "[TL] Translation opt-out: OFF"),
    ("SERVICE_ON", "[번역] 번역 서비스: 운영 중", "[TL] Translation service: running"),
    ("SERVICE_OFF", "[번역] 번역 서비스: 일시 중지 (%s)", "[TL] Translation service: paused (%s)"),
    ("CHANNELS", "[번역] 번역 대상 채팅: %s", "[TL] Translated chats: %s"),
    ("NOTICE", "[번역] 안내: 자동번역이 켜지면 내가 받는 다른 언어 채팅 원문이 외부 번역 서비스로 전송되어 번역됩니다. 이름과 계정 정보는 전송되지 않습니다.",
               "[TL] Notice: with auto-translate on, chat you receive in the other language is sent to an external translation service. Names and account data are never sent."),
    ("NOTICE_BLOCK", "[번역] 내 채팅이 번역되지 않게 하려면: @번역거부 켜기", "[TL] To keep your own chat from being translated: @translateblock on"),
    ("USAGE", "[번역] 사용법: @번역 켜기 | 끄기 | 상태 | 한국어 | 영어 | 자동", "[TL] Usage: @translate on | off | status | ko | en | auto"),
    ("USAGE_BLOCK", "[번역] 사용법: @번역거부 켜기 | 끄기 | 상태", "[TL] Usage: @translateblock on | off | status"),
    ("NOT_READY", "[번역] 캐릭터 정보를 불러오는 중입니다. 잠시 후 다시 시도해 주세요.", "[TL] Character data is still loading. Please try again shortly."),
    ("REASON_MASTER", "서버 설정 꺼짐", "server switch off"),
    ("REASON_RELAY", "번역 중계 연결 없음", "relay not connected"),
    ("REASON_RELAY_OFF", "번역 중계 중지", "relay paused"),
    ("CHN_SAY", "주변", "nearby"),
    ("CHN_CHATROOM", "채팅방", "chat room"),
    ("CHN_CHANNEL", "채널", "channel"),
    ("CHN_PARTY", "파티", "party"),
    ("CHN_GUILD", "길드", "guild"),
    ("CHN_BG", "전장", "battleground"),
    ("CHN_CLAN", "클랜", "clan"),
    ("CHN_WHISPER", "귓속말", "whisper"),
    ("CHN_NONE", "없음", "none"),
]


# @ask (src/map/need_qa.cpp), emitted as NQA_S_<ID> into need_qa_strings.inc
QA_STRINGS = [
    ("PREFIX", "[AI도우미]", "[AI Help]"),
    ("USAGE", "[AI도우미] 사용법: @질문 궁금한 내용", "[AI Help] Usage: @ask your question"),
    ("NOTICE", "[AI도우미] 안내: 질문 내용은 외부 AI 서비스로 전송됩니다. 개인정보는 적지 마세요. AI 답변은 틀릴 수 있습니다.",
               "[AI Help] Notice: your question is sent to an external AI service. Do not include personal data. AI answers can be wrong."),
    ("SENT", "[AI도우미] 질문을 보냈습니다. 잠시만 기다려 주세요.", "[AI Help] Question sent. One moment..."),
    ("OFF", "[AI도우미] 지금은 질문 기능을 사용할 수 없습니다.", "[AI Help] Questions are not available right now."),
    ("UNAVAILABLE", "[AI도우미] 지금은 답변할 수 없습니다. 나중에 다시 시도해 주세요.", "[AI Help] Cannot answer right now. Please try again later."),
    ("TOO_LONG", "[AI도우미] 질문이 너무 깁니다. 한글 100자 안팎으로 줄여 주세요.", "[AI Help] The question is too long. Keep it under 200 characters."),
    ("WAITING", "[AI도우미] 앞선 질문의 답변을 기다리는 중입니다.", "[AI Help] Still answering your previous question."),
    ("COOLDOWN", "[AI도우미] 잠시 후에 다시 질문해 주세요.", "[AI Help] Please wait a moment before asking again."),
    ("BUSY", "[AI도우미] 질문이 몰려 있습니다. 잠시 후 다시 시도해 주세요.", "[AI Help] Too many questions right now. Please try again shortly."),
    ("LIMIT", "[AI도우미] 질문 횟수 제한에 걸렸습니다. 나중에 다시 시도해 주세요.", "[AI Help] Question limit reached. Please try again later."),
    ("REFUSED", "[AI도우미] 답변할 수 없는 질문입니다.", "[AI Help] That question cannot be answered."),
    ("TIMEOUT", "[AI도우미] 답변이 늦어지고 있습니다. 다시 질문해 주세요.", "[AI Help] No answer in time. Please ask again."),
    ("ERROR", "[AI도우미] 답변을 만들지 못했습니다. 다시 시도해 주세요.", "[AI Help] Could not produce an answer. Please try again."),
]


def c_escape_bytes(b: bytes) -> str:
    out = []
    for ch in b:
        if ch == 0x22:
            out.append('\\"')
        elif ch == 0x5C:
            out.append('\\\\')
        elif 0x20 <= ch < 0x7F:
            out.append(chr(ch))
        else:
            # always three digits: an octal escape stops after three, so a following
            # digit can never merge into it (unlike a hex escape)
            out.append('\\%03o' % ch)
    return ''.join(out)


def write_inc(root, name, title, prefix, guard, strings):
    dst = os.path.join(root, 'src', 'map', name)
    lines = [
        '// %s - GENERATED by need-translate-relay/map_strings/gen_strings.py. Do not edit.' % title,
        '// [0] = Korean (CP949 bytes as octal escapes), [1] = English.',
        '#ifndef %s' % guard,
        '#define %s' % guard,
        '',
    ]
    for ident, kr, en in strings:
        krb = kr.encode('cp949')
        enb = en.encode('ascii')
        lines.append('static const char* const %s_%s[2] = { "%s", "%s" };' % (prefix, ident, c_escape_bytes(krb), c_escape_bytes(enb)))
    lines += ['', '#endif // %s' % guard, '']
    data = '\n'.join(lines).encode('ascii')
    with open(dst, 'wb') as f:
        f.write(data)
    print('wrote', dst, len(strings), 'strings')


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    root = os.path.abspath(os.path.join(here, '..', '..'))
    write_inc(root, 'need_chat_translate_strings.inc', 'NEED Chat Translate v1', 'NCT_S', 'NEED_CHAT_TRANSLATE_STRINGS_INC', STRINGS)
    write_inc(root, 'need_qa_strings.inc', 'NEED Q&A bot', 'NQA_S', 'NEED_QA_STRINGS_INC', QA_STRINGS)
    return 0


if __name__ == '__main__':
    sys.exit(main())
