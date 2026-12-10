#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
NEED 신규 행운의 알 출시 자동화

행알 구성품 확률(item_group_db.yml 의 Rate)만 사람이 정하고, 나머지 반복 작업을 처리한다.

  stage1  (확률과 무관 - 판매 시작 준비)
    서버  db/re/item_db_usable.yml      신규 알 거래 제한 해제 + getitem 399905,1 (행운 포인트)
          db/need/lucky_egg_db.yml       신규 알 ShowRate false -> true
          db/import/item_cash.yml        New 탭: 신규 알 추가 (MYSTERIOUS_EGG 바로 아래), 종료 알 제거
          db/re/item_group_db.yml        MYSTERIOUS_EGG(의문의 알) 에 종료 알 추가 (Rate 1)
          npc/NEED/need_past_lucky_egg_shop_full.txt  종료 알 .EggEnabled 0 -> 1

  stage2  (확률 확정 후)
    서버  npc/NEED/need_lucky_ceiling.txt   need_lucky_egg_ceiling_sync.py --egg <id> --apply
    클라  probabilityinfo/packageitem.lub / simplecashshopscript.lub (KR + EN)
    위키  KR 문서 + egg_list + 색인 + manifest + EN 빌드
    Donation  현행 알·역대 구성품 및 배포용 아이콘 생성

사용법

  python tools/need_lucky_egg_release.py stage1 --new 23095,23106 --retire 23034,23051 \
         --start 2026-10-16 --end 2026-10-29            (dry-run)
  python tools/need_lucky_egg_release.py stage1 ... --apply

  python tools/need_lucky_egg_release.py stage2 --release 2026-10-16 [--apply]
  python tools/need_lucky_egg_release.py gpf --release 2026-10-16 [--with md/patch/<다른 패치>] [--apply]
      KR 패치(packageitem + simplecashshopscript) / EN 패치(EN packageitem) -> md/patch/lucky_egg_<release>/

stage1 --apply 는 출시 정보를 md/lucky_egg_release/<start>.json 에 남기고 stage2 가 그것을 읽는다.

파일 인코딩
  item_db_usable / lucky_egg_db / past shop 은 CP949, item_group_db / item_cash 는 UTF-8 이다.
  이 도구가 바꾸는 줄은 전부 ASCII(거래 플래그, 스크립트, AegisName, 숫자)라서 파일을
  디코딩하지 않고 바이트 줄 단위로 고친다. 줄 끝의 CR 은 줄마다 그대로 남긴다.
"""

import argparse
import datetime as dt
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from collections import OrderedDict

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TOOLS = os.path.join(ROOT, "tools")

F_USABLE = "db/re/item_db_usable.yml"
F_LUCKY = "db/need/lucky_egg_db.yml"
F_CASH = "db/import/item_cash.yml"
F_GROUP = "db/re/item_group_db.yml"
F_PAST = "npc/NEED/need_past_lucky_egg_shop_full.txt"
F_NAME_EN = "db/need/item_name_en.yml"
F_CEILING = "npc/NEED/need_lucky_ceiling.txt"

RELEASE_DIR = os.path.join(ROOT, "md", "lucky_egg_release")
BACKUP_DIR = os.path.join(TOOLS, "lucky_egg_release_backup")

LUCKY_POINT_ITEM = 399905
EGG_PRICE = 1000
CASH_TAB = "New"
CASH_ANCHOR = "MYSTERIOUS_EGG"
MYSTERIOUS_GROUP = "MYSTERIOUS_EGG"
MYSTERIOUS_ITEM_ID = 12610          # 의문의 알 (getgroupitem(IG_MYSTERIOUS_EGG))
# 운영자가 신규 알마다 지워 온 거래 제한 (NoDrop / NoSell 은 유지)
TRADE_UNLOCK = ("NoTrade", "NoCart", "NoGuildStorage", "NoMail", "NoAuction")
# 알 정책상 반드시 남아야 하는 제한. 원본에 Trade 블록이 없는 알(23195, 23205 등)은 새로 넣는다 (2026-12-10 QA EG-02)
TRADE_KEEP = ("NoDrop", "NoSell")

CR = b"\x0d"
LF = b"\x0a"
CRLF = CR + LF


class Fail(Exception):
    pass


# ---------------------------------------------------------------------------
# 바이트 줄 파일
# ---------------------------------------------------------------------------
class LineFile:
    """파일을 디코딩하지 않고 줄 단위로 다룬다. 줄 끝 CR 은 각 줄에 그대로 남는다."""

    def __init__(self, rel):
        self.rel = rel
        self.path = os.path.join(ROOT, rel)
        self.raw = open(self.path, "rb").read()
        self.crlf = self.raw.count(CRLF) > self.raw.count(LF) // 2
        self.lines = self.raw.split(LF)
        self.changes = []           # 사람이 읽을 변경 설명

    def mk(self, text):
        """새로 넣는 줄. 파일 줄바꿈이 CRLF 면 CR 을 붙인다."""
        b = text if isinstance(text, bytes) else text.encode("ascii")
        return b + (CR if self.crlf else b"")

    def bytes(self):
        return LF.join(self.lines)

    def changed(self):
        return self.bytes() != self.raw

    def note(self, msg):
        self.changes.append(msg)

    def save(self):
        with open(self.path, "wb") as f:
            f.write(self.bytes())


def ascii_line(s):
    return s.encode("ascii")


def indent_of(line):
    return len(line) - len(line.lstrip(b" \t"))


def lone_lf(raw):
    return raw.count(LF) - raw.count(CRLF)


# ---------------------------------------------------------------------------
# 조회
# ---------------------------------------------------------------------------
def find_item_block(lf, item_id):
    """item_db 계열 yml 에서 '  - Id: <id>' 블록의 [시작, 끝) 줄 번호."""
    head = ascii_line("  - Id: %d" % item_id)
    start = None
    for i, line in enumerate(lf.lines):
        if line.rstrip() == head:
            start = i
            break
    if start is None:
        return None
    end = start + 1
    while end < len(lf.lines):
        line = lf.lines[end]
        if line.startswith(b"  - Id: "):
            break
        if line.strip() and not line.startswith(b" "):
            break
        end += 1
    return start, end


def block_value(lf, rng, key):
    for i in range(*rng):
        m = re.match(rb"^\s+" + key.encode() + rb":\s*(.+?)\s*$", lf.lines[i])
        if m:
            return m.group(1).decode("ascii", "replace")
    return None


def load_egg_info(item_id, usable=None):
    """item_db_usable 에서 AegisName 과 연결 그룹을 읽는다."""
    lf = usable or LineFile(F_USABLE)
    rng = find_item_block(lf, item_id)
    if rng is None:
        raise Fail("%s 에 Id %d 가 없습니다" % (F_USABLE, item_id))
    aegis = block_value(lf, rng, "AegisName")
    group = None
    for i in range(*rng):
        m = re.search(rb"getgroupitem\(\s*IG_(\w+)\s*\)", lf.lines[i], re.I)
        if m:
            group = m.group(1).decode()
            break
    if not group:
        raise Fail("Id %d (%s) 스크립트에 getgroupitem(IG_...) 이 없습니다" % (item_id, aegis))
    return OrderedDict([("id", item_id), ("aegis", aegis), ("group", group)])


def group_range(lf, group):
    head = ascii_line("- Group: %s" % group)
    for i, line in enumerate(lf.lines):
        if line.rstrip() == head:
            j = i + 1
            while j < len(lf.lines) and not lf.lines[j].startswith(b"- Group: "):
                j += 1
            return i, j
    return None


def group_entries(lf, group):
    """[{sub, algo, index, item, rate}]  (그룹이 없으면 None)"""
    rng = group_range(lf, group)
    if rng is None:
        return None
    out, sub, algo, cur = [], None, "Random", None
    for i in range(*rng):
        s = lf.lines[i].strip()
        m = re.match(rb"^-?\s*SubGroup:\s*(\d+)", s)
        if m:
            sub, algo = int(m.group(1)), "Random"
            continue
        m = re.match(rb"^Algorithm:\s*(\w+)", s)
        if m:
            algo = m.group(1).decode()
            continue
        m = re.match(rb"^-\s*Index:\s*(\d+)", s)
        if m:
            cur = dict(sub=sub, algo=algo, index=int(m.group(1)), item=None, rate=1)
            out.append(cur)
            continue
        m = re.match(rb"^Item:\s*(\S+)", s)
        if m and cur is not None:
            cur["item"] = m.group(1).decode()
            continue
        m = re.match(rb"^Rate:\s*(\d+)", s)
        if m and cur is not None:
            cur["rate"] = int(m.group(1))
    return out


def lucky_egg_rows(lf):
    """lucky_egg_db.yml -> {id: {head, showrate}} (줄 번호)"""
    rows = OrderedDict()
    cur = None
    for i, line in enumerate(lf.lines):
        m = re.match(rb"^\s+- ItemID:\s*(\d+)", line)
        if m:
            cur = int(m.group(1))
            rows[cur] = dict(head=i, showrate=None)
            continue
        if cur is not None and re.match(rb"^\s+ShowRate:", line):
            rows[cur]["showrate"] = i
    return rows


def name_en_ids():
    ids = set()
    for line in open(os.path.join(ROOT, F_NAME_EN), "rb"):
        m = re.match(rb"^\s+- Id:\s*(\d+)", line)
        if m:
            ids.add(int(m.group(1)))
    return ids


def cash_tab_items(lf, tab):
    """탭의 [(줄번호, AegisName)]."""
    head = None
    for i, line in enumerate(lf.lines):
        if line.strip() == ascii_line("- Tab: %s" % tab):
            head = i
            break
    if head is None:
        raise Fail("%s 에 Tab: %s 가 없습니다" % (F_CASH, tab))
    end = head + 1
    while end < len(lf.lines) and not lf.lines[end].strip().startswith(b"- Tab:") \
            and (lf.lines[end].startswith(b" ") or not lf.lines[end].strip()):
        end += 1
    items = []
    for i in range(head, end):
        m = re.match(rb"^\s+- Item:\s*(\S+)", lf.lines[i])
        if m:
            items.append((i, m.group(1).decode()))
    return items


def cash_all_items(lf):
    out = []
    for line in lf.lines:
        m = re.match(rb"^\s+- Item:\s*(\S+)", line)
        if m:
            out.append(m.group(1).decode())
    return out


# ---------------------------------------------------------------------------
# stage1 편집
# ---------------------------------------------------------------------------
def edit_usable(lf, egg):
    start, end = find_item_block(lf, egg["id"])
    removed = []
    i = start
    in_trade = False
    while i < end:
        line = lf.lines[i]
        s = line.strip()
        if indent_of(line) == 4 and s:
            in_trade = (s == b"Trade:")
        m = re.match(rb"^(\w+):\s*true$", s)
        if in_trade and m and m.group(1).decode() in TRADE_UNLOCK:
            removed.append(m.group(1).decode())
            del lf.lines[i]
            end -= 1
            continue
        i += 1
    if removed:
        lf.note("%d %s: 거래 제한 해제 %s" % (egg["id"], egg["aegis"], ", ".join(removed)))
    ensure_trade_keep(lf, egg, start, end)
    start, end = find_item_block(lf, egg["id"])
    has_point = any(re.search(rb"getitem\s+%d\s*,\s*1\s*;" % LUCKY_POINT_ITEM, lf.lines[k])
                    for k in range(start, end))
    if not has_point:
        for k in range(start, end):
            if re.search(rb"getgroupitem\(\s*IG_", lf.lines[k], re.I):
                ind = lf.lines[k][:indent_of(lf.lines[k])]
                lf.lines.insert(k + 1, lf.mk(ind + ascii_line("getitem %d,1;" % LUCKY_POINT_ITEM)))
                lf.note("%d %s: getitem %d,1; 추가" % (egg["id"], egg["aegis"], LUCKY_POINT_ITEM))
                break


def ensure_trade_keep(lf, egg, start, end):
    """Trade 블록에 TRADE_KEEP 이 모두 있게 한다. 블록이 없으면 Script 앞(없으면 블록 끝)에 만든다."""
    trade = None
    for k in range(start, end):
        if indent_of(lf.lines[k]) == 4 and lf.lines[k].strip() == b"Trade:":
            trade = k
            break
    if trade is None:
        at = end
        for k in range(start, end):
            if indent_of(lf.lines[k]) == 4 and lf.lines[k].strip().startswith(b"Script:"):
                at = k
                break
        lf.lines[at:at] = [lf.mk(b"    Trade:")] + [lf.mk(ascii_line("      %s: true" % f)) for f in TRADE_KEEP]
        lf.note("%d %s: Trade 블록 추가 %s" % (egg["id"], egg["aegis"], ", ".join(TRADE_KEEP)))
        return
    present = set()
    k = trade + 1
    while k < end and (indent_of(lf.lines[k]) > 4 or not lf.lines[k].strip()):
        m = re.match(rb"^(\w+):\s*true$", lf.lines[k].strip())
        if m:
            present.add(m.group(1).decode())
        k += 1
    missing = [f for f in TRADE_KEEP if f not in present]
    if missing:
        lf.lines[trade + 1:trade + 1] = [lf.mk(ascii_line("      %s: true" % f)) for f in missing]
        lf.note("%d %s: 거래 제한 유지 항목 추가 %s" % (egg["id"], egg["aegis"], ", ".join(missing)))


def edit_lucky(lf, rows, egg):
    row = rows[egg["id"]]
    k = row["showrate"]
    line = lf.lines[k]
    if line.strip() == b"ShowRate: false":
        lf.lines[k] = line.replace(b"false", b"true")
        lf.note("%d %s: ShowRate false -> true" % (egg["id"], egg["aegis"]))
    comment = ascii_line("# %s" % egg["aegis"])
    nxt = lf.lines[k + 1].strip() if k + 1 < len(lf.lines) else b""
    in_block = [lf.lines[j].strip() for j in range(row["head"], k)]
    if nxt != comment and comment not in in_block:
        lf.lines.insert(k + 1, lf.mk(comment))
        lf.note("%d: '# %s' 주석 추가" % (egg["id"], egg["aegis"]))


def edit_cash(lf, new_eggs, retire_eggs):
    # 종료 알 제거 (뒤에서부터)
    for egg in retire_eggs:
        for i, n in reversed(cash_tab_items(lf, CASH_TAB)):
            if n == egg["aegis"]:
                if i + 1 < len(lf.lines) and lf.lines[i + 1].strip().startswith(b"Price:"):
                    del lf.lines[i + 1]
                del lf.lines[i]
                lf.note("New 탭 제거: %s (%d)" % (egg["aegis"], egg["id"]))
    items = cash_tab_items(lf, CASH_TAB)
    anchor = [i for i, n in items if n == CASH_ANCHOR]
    if not anchor:
        raise Fail("%s New 탭에 %s 가 없습니다" % (F_CASH, CASH_ANCHOR))
    pos = anchor[0] + 1
    if pos < len(lf.lines) and lf.lines[pos].strip().startswith(b"Price:"):
        pos += 1
    item_ind = lf.lines[anchor[0]][:indent_of(lf.lines[anchor[0]])]
    price_ind = item_ind + b"  "
    present = set(n for _, n in items)
    for egg in new_eggs:
        if egg["aegis"] in present:
            continue
        lf.lines[pos:pos] = [lf.mk(item_ind + ascii_line("- Item: %s" % egg["aegis"])),
                             lf.mk(price_ind + ascii_line("Price: %d" % EGG_PRICE))]
        pos += 2
        lf.note("New 탭 추가: %s (%d) %d 캐시" % (egg["aegis"], egg["id"], EGG_PRICE))


def edit_mysterious(lf, retire_eggs):
    rng = group_range(lf, MYSTERIOUS_GROUP)
    if rng is None:
        raise Fail("item_group_db 에 %s 가 없습니다" % MYSTERIOUS_GROUP)
    entries = group_entries(lf, MYSTERIOUS_GROUP)
    if len(set(e["sub"] for e in entries)) != 1:
        raise Fail("%s SubGroup 이 여러 개입니다. 어디에 넣을지 정해야 합니다" % MYSTERIOUS_GROUP)
    have = set(e["item"] for e in entries)
    idx_line = max(i for i in range(*rng) if re.match(rb"^\s*-\s*Index:", lf.lines[i]))
    idx_ind = lf.lines[idx_line][:indent_of(lf.lines[idx_line])]
    key_ind = lf.lines[idx_line + 1][:indent_of(lf.lines[idx_line + 1])]
    last = rng[1] - 1
    while last > rng[0] and not lf.lines[last].strip():
        last -= 1
    pos = last + 1
    next_index = max(e["index"] for e in entries) + 1
    for egg in retire_eggs:
        if egg["aegis"] in have:
            continue
        lf.lines[pos:pos] = [lf.mk(idx_ind + ascii_line("- Index: %d" % next_index)),
                             lf.mk(key_ind + ascii_line("Item: %s" % egg["aegis"])),
                             lf.mk(key_ind + b"Rate: 1")]
        lf.note("%s Index %d 추가: %s (%d) Rate 1" % (MYSTERIOUS_GROUP, next_index, egg["aegis"], egg["id"]))
        pos += 3
        next_index += 1


def past_enabled_rows(lf):
    """.EggEnabled 블록 -> {egg_id: 줄번호}"""
    head = None
    for i, line in enumerate(lf.lines):
        if re.match(rb"^\s*setarray\s+\.EggEnabled\[0\]", line):
            head = i
            break
    if head is None:
        raise Fail("%s 에 .EggEnabled 가 없습니다" % F_PAST)
    rows = OrderedDict()
    k = head + 1
    while k < len(lf.lines):
        m = re.match(rb"^\s*[01]\s*([,;])\s*//\s*(\d+)\b", lf.lines[k])
        if not m:
            break
        rows[int(m.group(2))] = k
        if m.group(1) == b";":
            break
        k += 1
    return rows


def edit_past_shop(lf, retire_eggs):
    rows = past_enabled_rows(lf)
    for egg in retire_eggs:
        if egg["id"] not in rows:
            raise Fail("%s .EggEnabled 에 %d 행이 없습니다. 목록(.EggId/.EggEnabled) 끝에 새로 등록해야 합니다"
                       % (F_PAST, egg["id"]))
        k = rows[egg["id"]]
        m = re.match(rb"^(\s*)([01])", lf.lines[k])
        if m.group(2) == b"0":
            lf.lines[k] = m.group(1) + b"1" + lf.lines[k][m.end(2):]
            lf.note(".EggEnabled %d %s: 0 -> 1" % (egg["id"], egg["aegis"]))


# ---------------------------------------------------------------------------
# 검사
# ---------------------------------------------------------------------------
def precheck(new_ids, retire_ids):
    errors, warns = [], []
    usable = LineFile(F_USABLE)
    rows = lucky_egg_rows(LineFile(F_LUCKY))
    glf = LineFile(F_GROUP)
    en_ids = name_en_ids()
    clf = LineFile(F_CASH)
    tab_names = [n for _, n in cash_tab_items(clf, CASH_TAB)]
    all_cash = cash_all_items(clf)
    past = past_enabled_rows(LineFile(F_PAST))
    new, retire = [], []
    for kind, ids, out in (("신규", new_ids, new), ("종료", retire_ids, retire)):
        for i in ids:
            try:
                egg = load_egg_info(i, usable)
            except Fail as e:
                errors.append(str(e))
                continue
            out.append(egg)
            tag = "%s %d %s" % (kind, i, egg["aegis"])
            if i not in rows:
                errors.append("%s: lucky_egg_db.yml 에 행이 없습니다" % tag)
            ents = group_entries(glf, egg["group"])
            if ents is None:
                errors.append("%s: item_group_db 에 그룹 %s 가 없습니다" % (tag, egg["group"]))
            elif not ents:
                errors.append("%s: 그룹 %s 구성품이 0개입니다" % (tag, egg["group"]))
            if i not in en_ids:
                warns.append("%s: item_name_en.yml 에 영문 이름이 없습니다 (EN 위키/천장 표시)" % tag)
            if kind == "종료":
                if egg["aegis"] not in tab_names:
                    warns.append("%s: 캐시샵 New 탭에 없습니다 (이미 내려간 상태)" % tag)
                if i not in past:
                    errors.append("%s: 추억의 알 상점 .EggEnabled 에 행이 없습니다" % tag)
            else:
                if egg["aegis"] in tab_names:
                    warns.append("%s: 이미 캐시샵 New 탭에 있습니다" % tag)
                elif egg["aegis"] in all_cash:
                    warns.append("%s: 캐시샵 다른 탭에 이미 있습니다" % tag)
    both = set(new_ids) & set(retire_ids)
    if both:
        errors.append("신규와 종료에 같은 알이 있습니다: %s" % sorted(both))
    if len(set(new_ids)) != len(new_ids) or len(set(retire_ids)) != len(retire_ids):
        errors.append("같은 ID 가 두 번 들어 있습니다")
    return new, retire, errors, warns


# 운영 규칙 (2026-11-28, 운영자): 행알에 대장장이의 축복(6635)이 들어가면 확률은 반드시 5%.
# 다른 확률이면 stage2 / gpf 가 [경고] 로 크게 알린다 (작업은 멈추지 않는다 - 운영자가 판단).
BLESSING_ITEMS = ("Blacksmith_Blessing", "6635")
BLESSING_PERCENT = 5


def blessing_rate_check(glf, egg):
    """(상태, 설명). 상태: OK / WARN / NONE(대축 없음)."""
    subs = OrderedDict()
    for e in group_entries(glf, egg["group"]) or []:
        subs.setdefault(e["sub"], []).append(e)
    hits = []
    for sub, es in subs.items():
        total = sum(e["rate"] for e in es)
        for e in es:
            if e["item"] in BLESSING_ITEMS:
                hits.append((sub, e["rate"], total))
    if not hits:
        return "NONE", "%d %s: 대장장이의 축복 없음" % (egg["id"], egg["aegis"])
    bad = [(s, r, t) for s, r, t in hits if r * 100 != t * BLESSING_PERCENT]
    desc = ", ".join("SubGroup %s Rate %d/%d = %s%%" % (s, r, t, ("%.4f" % (r * 100.0 / t)).rstrip("0").rstrip("."))
                     for s, r, t in hits)
    if bad or len(hits) > 1:
        return "WARN", "%d %s: 대장장이의 축복 %s  <- 규칙은 %d%% (1개 SubGroup, Rate = 합계의 %d%%)" % (
            egg["id"], egg["aegis"], desc, BLESSING_PERCENT, BLESSING_PERCENT)
    return "OK", "%d %s: 대장장이의 축복 %s" % (egg["id"], egg["aegis"], desc)


def print_blessing_check(glf, eggs):
    """신규 알 전부를 검사해 출력하고 WARN 목록을 돌려준다."""
    print("\n대장장이의 축복 %d%% 규칙:" % BLESSING_PERCENT)
    warns = []
    for e in eggs:
        st, msg = blessing_rate_check(glf, e)
        print("    %-4s %s" % (st, msg))
        if st == "WARN":
            warns.append(msg)
    if warns:
        bar = "!" * 78
        print("\n" + bar)
        print("[경고] 대장장이의 축복이 %d%% 가 아닌 행알이 있습니다. 출시 전에 item_group_db Rate 를 확인하세요" % BLESSING_PERCENT)
        for m in warns:
            print("    " + m)
        print(bar)
    return warns


def group_rate_summary(glf, egg):
    subs = OrderedDict()
    for e in group_entries(glf, egg["group"]):
        subs.setdefault((e["sub"], e["algo"]), []).append(e)
    out = []
    for (sub, algo), es in subs.items():
        out.append("SubGroup %s %s: %d개, Rate 합계 %d" % (sub, algo, len(es), sum(e["rate"] for e in es)))
    return out


def verify_stage1(files, new, retire, originals=None):
    """편집 결과(또는 저장 후 다시 읽은 파일)가 기대 상태인지 확인한다."""
    fails = []
    ulf = files[F_USABLE]
    for egg in new:
        rng = find_item_block(ulf, egg["id"])
        blk = LF.join(ulf.lines[rng[0]:rng[1]])
        for flag in TRADE_UNLOCK:
            if re.search(rb"\n\s+" + flag.encode() + rb":\s*true", blk):
                fails.append("%d %s 가 남아 있음" % (egg["id"], flag))
        for flag in TRADE_KEEP:
            if not re.search(rb"\n\s+" + flag.encode() + rb":\s*true", blk):
                fails.append("%d %s 가 없음" % (egg["id"], flag))
        if len(re.findall(rb"getitem\s+%d\s*,\s*1\s*;" % LUCKY_POINT_ITEM, blk)) != 1:
            fails.append("%d getitem %d 가 정확히 1개가 아님" % (egg["id"], LUCKY_POINT_ITEM))
        if not re.search(rb"getgroupitem\(\s*IG_" + egg["group"].encode() + rb"\s*\)", blk, re.I):
            fails.append("%d getgroupitem 이 사라짐" % egg["id"])
    llf = files[F_LUCKY]
    rows = lucky_egg_rows(llf)
    for egg in new:
        if llf.lines[rows[egg["id"]]["showrate"]].strip() != b"ShowRate: true":
            fails.append("%d ShowRate 가 true 가 아님" % egg["id"])
    names = [n for _, n in cash_tab_items(files[F_CASH], CASH_TAB)]
    for egg in new:
        if names.count(egg["aegis"]) != 1:
            fails.append("캐시샵 New 탭 %s 가 %d개" % (egg["aegis"], names.count(egg["aegis"])))
    for egg in retire:
        if egg["aegis"] in names:
            fails.append("캐시샵 New 탭에 종료 알 %s 가 남아 있음" % egg["aegis"])
    if not names or names[0] != CASH_ANCHOR:
        fails.append("New 탭 첫 상품이 %s 가 아님" % CASH_ANCHOR)
    ents = group_entries(files[F_GROUP], MYSTERIOUS_GROUP)
    idx = [e["index"] for e in ents]
    if len(idx) != len(set(idx)):
        fails.append("%s Index 중복" % MYSTERIOUS_GROUP)
    have = [e["item"] for e in ents]
    for egg in retire:
        if have.count(egg["aegis"]) != 1:
            fails.append("%s 에 %s 가 %d개" % (MYSTERIOUS_GROUP, egg["aegis"], have.count(egg["aegis"])))
    plf = files[F_PAST]
    prow = past_enabled_rows(plf)
    for egg in retire:
        if not re.match(rb"^\s*1", plf.lines[prow[egg["id"]]]):
            fails.append("추억의 알 .EggEnabled %d 가 1 이 아님" % egg["id"])
    if originals:
        for rel, orig in originals.items():
            raw = files[rel].raw
            if files[rel].crlf and lone_lf(raw) != lone_lf(orig):
                fails.append("%s: CR 없는 줄 수 %d -> %d" % (rel, lone_lf(orig), lone_lf(raw)))
            if not files[rel].crlf and raw.count(CRLF) != orig.count(CRLF):
                fails.append("%s: CRLF 수 %d -> %d" % (rel, orig.count(CRLF), raw.count(CRLF)))
    if fails:
        for f in fails:
            print("[FAIL] " + f)
        raise Fail("stage1 검증 실패")
    print("stage1 검증 PASS%s" % (" (저장 후 다시 읽어 확인)" if originals else ""))


# ---------------------------------------------------------------------------
# stage1
# ---------------------------------------------------------------------------
def git_dirty(paths):
    r = subprocess.run(["git", "status", "--porcelain", "--"] + list(paths),
                       cwd=ROOT, capture_output=True)
    return [l.decode("utf-8", "replace") for l in r.stdout.splitlines() if l.strip()]


def parse_ids(text):
    if not text:
        return []
    return [int(x) for x in re.split(r"[,\s]+", text.strip()) if x]


def stage1(args):
    new_ids, retire_ids = parse_ids(args.new), parse_ids(args.retire)
    if not new_ids:
        raise Fail("--new 가 비어 있습니다")
    start = dt.date.fromisoformat(args.start)
    end = dt.date.fromisoformat(args.end)
    if end < start:
        raise Fail("--end 가 --start 보다 빠릅니다")

    new, retire, errors, warns = precheck(new_ids, retire_ids)
    print("[NEED Lucky Egg Release] stage1  %s" % ("APPLY" if args.apply else "DRY-RUN"))
    print("판매 기간 %s ~ %s" % (start, end))
    for egg in new:
        print("신규 %d %s (IG_%s)" % (egg["id"], egg["aegis"], egg["group"]))
    for egg in retire:
        print("종료 %d %s" % (egg["id"], egg["aegis"]))
    for w in warns:
        print("[WARN] " + w)
    if errors:
        for e in errors:
            print("[ERROR] " + e)
        raise Fail("사전 검사 실패. 아무 파일도 바꾸지 않았습니다")

    files = OrderedDict((rel, LineFile(rel)) for rel in (F_USABLE, F_LUCKY, F_CASH, F_GROUP, F_PAST))
    rows = lucky_egg_rows(files[F_LUCKY])

    for egg in new:
        edit_usable(files[F_USABLE], egg)
    # lucky_egg_db 는 주석 줄이 끼어들므로 아래쪽 행부터 처리
    for egg in sorted(new, key=lambda e: -rows[e["id"]]["head"]):
        edit_lucky(files[F_LUCKY], rows, egg)
    edit_cash(files[F_CASH], new, retire)
    if retire:
        edit_mysterious(files[F_GROUP], retire)
        edit_past_shop(files[F_PAST], retire)

    print()
    for rel, lf in files.items():
        if not lf.changes:
            print("%-46s 변경 없음" % rel)
            continue
        print("%-46s %d건" % (rel, len(lf.changes)))
        for c in lf.changes:
            print("    - " + c)

    print()
    print("신규 알 구성품 (Rate 는 stage2 전에 수동 확정):")
    for egg in new:
        for s in group_rate_summary(files[F_GROUP], egg):
            print("    %d %s  %s" % (egg["id"], egg["aegis"], s))
    print()
    verify_stage1(files, new, retire)

    if not args.apply:
        print("\nNo files changed. Run with --apply to write.")
        return 0

    changed = [rel for rel, lf in files.items() if lf.changed()]
    dirty = git_dirty(changed)
    if dirty and not args.allow_dirty:
        print("\n[ERROR] 바꿀 파일에 커밋 안 된 수정이 있습니다:")
        for d in dirty:
            print("    " + d)
        raise Fail("--allow-dirty 로 진행할지 먼저 확인하세요")

    stamp = dt.datetime.now().strftime("%Y%m%d_%H%M%S")
    bdir = os.path.join(BACKUP_DIR, stamp)
    os.makedirs(bdir, exist_ok=True)
    originals = OrderedDict()
    for rel in changed:
        shutil.copy2(os.path.join(ROOT, rel), os.path.join(bdir, rel.replace("/", "__")))
        originals[rel] = files[rel].raw
    try:
        for rel in changed:
            files[rel].save()
        reread = OrderedDict((rel, LineFile(rel)) for rel in files)
        verify_stage1(reread, new, retire, originals)
    except Exception:
        for rel in changed:
            shutil.copy2(os.path.join(bdir, rel.replace("/", "__")), os.path.join(ROOT, rel))
        print("[ROLLBACK] 검증 실패로 원본을 복원했습니다 (%s)" % bdir)
        raise

    spec_path = os.path.join(RELEASE_DIR, "%s.json" % start)
    spec = OrderedDict()
    if os.path.exists(spec_path):
        spec = json.load(open(spec_path, encoding="utf-8"), object_pairs_hook=OrderedDict)
    spec.update(OrderedDict([
        ("release", str(start)),
        ("start", str(start)),
        ("end", str(end)),
        ("price", EGG_PRICE),
        ("new", new),
        ("retire", retire),
        ("stage1_applied", stamp),
        ("stage1_backup", os.path.relpath(bdir, ROOT).replace("\\", "/")),
        ("stage1_files", changed),
    ]))
    os.makedirs(RELEASE_DIR, exist_ok=True)
    with open(spec_path, "w", encoding="utf-8", newline="\n") as f:
        json.dump(spec, f, ensure_ascii=False, indent=2)
        f.write("\n")
    print("\nApplied. 백업: %s" % os.path.relpath(bdir, ROOT))
    print("출시 정보: %s" % os.path.relpath(spec_path, ROOT))
    print("다음: item_group_db.yml 에서 신규 알 구성품 Rate 확정 -> stage2 --release %s" % start)
    return 0


# ---------------------------------------------------------------------------
# stage2
# ---------------------------------------------------------------------------
EN_CLIENT = r"E:\tools\Need\NEEDResoruce_EN"
WIKI = r"E:\tools\Need\NeedWiki"
STAGE_DIR = os.path.join(TOOLS, "lucky_egg_release_stage")
PARTS = ("ceiling", "kr", "en", "wiki", "donation")


def donation_assets(release, apply):
    workspace = os.environ.get("NEED_DONATION_WORKSPACE", os.path.dirname(ROOT))
    deploy = os.path.join(workspace, "web", "need-donation", "deploy")
    client = os.path.join(workspace, "NEEDResoruce")
    env = os.environ.copy()
    project_paths = [os.path.join(workspace, "web", folder) for folder in ("need-donation", "need-gm-tools")]
    env["PYTHONPATH"] = os.pathsep.join(filter(None, [*project_paths, env.get("PYTHONPATH")]))
    target = os.path.join(STAGE_DIR, release, "donation")
    history = os.path.join(deploy, "final-catalog-history.json")
    exclusions = os.environ.get("NEED_DONATION_EXCLUSIONS", os.path.join(deploy, "donation-exclusions.json"))
    archives = [os.path.join(deploy, "final-catalog-evidence.json")]
    if os.path.isdir(PATCH_DIR):
        for folder in sorted(os.listdir(PATCH_DIR)):
            prior = os.path.join(PATCH_DIR, folder, "donation", "game-catalog.json")
            if folder.startswith("lucky_egg_") and folder < "lucky_egg_" + release and os.path.isfile(prior):
                archives.append(prior)
    grfs = [os.path.join(client, "need_data.grf"), os.environ.get("NEED_DONATION_BASE_GRF",
            os.path.join(workspace, "mhtest", "client_MHTEST", "data.grf"))]
    with tempfile.TemporaryDirectory(dir=STAGE_DIR if os.path.isdir(STAGE_DIR) else None) as work:
        catalog = os.path.join(work, "game-catalog.json")
        icons = os.path.join(work, "item-icons.zip")
        def run(script, *args):
            result = subprocess.run([sys.executable, os.path.join(deploy, script), *args], cwd=workspace, env=env)
            if result.returncode:
                raise Fail("Donation 카탈로그/아이콘 생성 실패: " + script)

        run("refresh-game-catalog.py", ROOT, catalog, "--exclusions", exclusions, "--changes", history,
            *(value for path in archives for value in ("--archive", path)))
        run("build-item-icons.py", "--client", client, "--catalog", catalog, "--grf", *grfs, "--out", icons)
        if apply:
            os.makedirs(target, exist_ok=True)
            # Publish the manifest last so readers never see a new catalog before its assets.
            for source in (icons, catalog):
                dst = os.path.join(target, os.path.basename(source))
                with tempfile.NamedTemporaryFile(dir=target, delete=False) as stream:
                    pending = stream.name
                    try:
                        with open(source, "rb") as original:
                            shutil.copyfileobj(original, stream)
                        stream.close()
                        os.replace(pending, dst)
                    finally:
                        if os.path.exists(pending):
                            os.unlink(pending)
    return target if apply else "미리보기"


def run_cmd(cmd, cwd, tail=60):
    print("$ " + " ".join('"%s"' % c if " " in c else c for c in cmd))
    env = dict(os.environ, PYTHONIOENCODING="utf-8")
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, env=env)
    out = (r.stdout + r.stderr).decode("utf-8", "replace")
    lines = out.splitlines()
    for line in lines[-tail:]:
        print("    " + line)
    return r.returncode, out


def load_spec(release):
    path = os.path.join(RELEASE_DIR, "%s.json" % release)
    if not os.path.exists(path):
        raise Fail("%s 가 없습니다. stage1 --apply 를 먼저 실행하세요" % os.path.relpath(path, ROOT))
    return path, json.load(open(path, encoding="utf-8"), object_pairs_hook=OrderedDict)


def stage2(args):
    spec_path, spec = load_spec(args.release)
    only = set(p.strip() for p in args.only.split(",")) if args.only else set(PARTS)
    unknown = only - set(PARTS)
    if unknown:
        raise Fail("--only 에 모르는 항목: %s (가능: %s)" % (sorted(unknown), ", ".join(PARTS)))
    new = spec["new"]
    ids = [e["id"] for e in new]
    print("[NEED Lucky Egg Release] stage2  %s  %s" % (spec["release"], "APPLY" if args.apply else "DRY-RUN"))
    print("판매 기간 %s ~ %s / 신규 %s / 종료 %s" % (spec["start"], spec["end"],
          ", ".join("%d %s" % (e["id"], e["aegis"]) for e in new),
          ", ".join("%d %s" % (e["id"], e["aegis"]) for e in spec.get("retire", [])) or "-"))

    # stage1 이 적용된 상태인지 (ShowRate:true 가 천장 sync 의 대상 조건이다)
    lucky = LineFile(F_LUCKY)
    rows = lucky_egg_rows(lucky)
    off = [e["id"] for e in new if lucky.lines[rows[e["id"]]["showrate"]].strip() != b"ShowRate: true"]
    if off:
        raise Fail("ShowRate 가 true 가 아닌 신규 알: %s. stage1 --apply 를 먼저 실행하세요" % off)
    glf = LineFile(F_GROUP)
    print("\n구성품 Rate (수동 확정 값):")
    for e in new:
        for s in group_rate_summary(glf, e):
            print("    %d %s  %s" % (e["id"], e["aegis"], s))
    blessing_warns = print_blessing_check(glf, new)

    results = OrderedDict()
    py = sys.executable

    if "donation" in only:
        print("\n== Donation 알 목록과 아이콘")
        results["Donation"] = ("PASS", donation_assets(spec["release"], args.apply))

    if "ceiling" in only:
        print("\n== 1. 시즌 천장 (need_lucky_ceiling.txt)")
        ok = True
        for k, e in enumerate(new):
            cmd = [py, "tools/need_lucky_egg_ceiling_sync.py", "--egg", str(e["id"])]
            if k:
                cmd.append("--skip-pipeline")       # 1~4차 분석은 알과 무관하게 전체를 한 번에 돈다
            if args.apply:
                cmd.append("--apply")
            code, out = run_cmd(cmd, ROOT, tail=14)
            m = re.search(r"New products:\s*(\d+)", out)
            ok &= code == 0
            results["ceiling %d" % e["id"]] = ("PASS" if code == 0 else "FAIL",
                                               "신규 %s건" % (m.group(1) if m else "?"))
        if not ok:
            raise Fail("천장 sync 실패. 위 출력을 확인하세요")

    staging = os.path.join(STAGE_DIR, spec["release"], "kr_probabilityinfo")
    kr_installed = False
    if "kr" in only or "en" in only:
        print("\n== 2. KR 확률 정보 (packageitem.lub / simplecashshopscript.lub)")
        import need_lucky_egg_probability as P
        try:
            r = P.generate(ids, staging, expect_root=ROOT)
        except P.ProbFail as e:
            raise Fail(str(e))
        d = r["diff"]
        print("    상자 %d개 / targets 추가 %s" % (r["blocks"], r["targets_added"] or "-"))
        print("    추가 %s / 변경 %s / 삭제 %s" % (d["added"] or "-", d["changed"] or "-", d["removed"] or "-"))
        mysterious = [i for i in d["changed"] if i == MYSTERIOUS_ITEM_ID and spec.get("retire")]
        if mysterious:
            print("    %d 의문의 알: 종료 알 %d종 추가로 바뀜 (stage1)" % (MYSTERIOUS_ITEM_ID, len(spec["retire"])))
        other = [i for i in d["changed"] + d["removed"] if i not in ids and i not in mysterious]
        if other:
            print("    [NOTE] 이번 신규 알이 아닌 상자도 바뀝니다 (서버 구성품이 클라 확률 표시보다 최신): %s" % other)
        if "kr" in only:
            if args.apply:
                P.install(staging)
                kr_installed = True
            results["kr lub"] = ("PASS", "추가 %d / 변경 %d / 삭제 %d%s" % (
                len(d["added"]), len(d["changed"]), len(d["removed"]), "" if args.apply else " (staging)"))

    if "en" in only:
        print("\n== 3. EN 확률 정보 (client-en packageitem.lub)")
        script = os.path.join(EN_CLIENT, "en_build", "egg_release", "egg_packageitem_resync.py")
        if args.apply:
            if "kr" not in only:
                print("    KR 파일은 이미 설치된 상태를 기준으로 합니다")
            code, out = run_cmd([py, script, "--release", spec["release"], "--install"], EN_CLIENT, tail=25)
            if code == 0:
                code2, out2 = run_cmd([py, os.path.join("en_build", "build_english.py"), "--check"], EN_CLIENT, tail=12)
                results["en lub"] = ("PASS" if code2 == 0 else "FAIL", "resync PASS, build_english --check %s"
                                     % ("PASS" if code2 == 0 else "FAIL"))
            else:
                results["en lub"] = ("FAIL", "resync 실패 (EN 파일 복원됨)")
        else:
            code, out = run_cmd([py, script, "--release", spec["release"], "--kr-file",
                                 os.path.join(staging, "packageitem.lub")], EN_CLIENT, tail=8)
            results["en lub"] = ("PASS" if code == 0 else "FAIL", "미리보기")

    if "wiki" in only:
        print("\n== 4. 위키 (KR 문서 / egg_list / manifest / 색인 / EN 오버레이)")
        cmd = [py, os.path.join("tools", "wiki_egg_release.py"), "--spec", spec_path, "--rathena", ROOT]
        if args.hot:
            cmd += ["--hot", args.hot]
        if args.new_badge:
            cmd += ["--new-badge", args.new_badge]
        if args.apply:
            cmd += ["--apply", "--check"]
        code, out = run_cmd(cmd, WIKI, tail=200 if not args.apply else 45)
        results["wiki"] = ("PASS" if code == 0 else "FAIL", "check 23/23" if args.apply and code == 0 else "")

    results["대축 %d%%" % BLESSING_PERCENT] = (
        "WARN" if blessing_warns else "PASS",
        ("%d개 알이 규칙과 다름 (아래 경고)" % len(blessing_warns)) if blessing_warns else "규칙대로이거나 대축 없음")
    print("\n== 결과")
    for k, (st, note) in results.items():
        print("    %-16s %s  %s" % (k, st, note))
    if args.apply:
        spec.setdefault("stage2", OrderedDict())
        for k, (st, note) in results.items():
            spec["stage2"][k] = dict(result=st, note=note, at=dt.datetime.now().strftime("%Y-%m-%d %H:%M:%S"))
        with open(spec_path, "w", encoding="utf-8", newline="\n") as f:
            json.dump(spec, f, ensure_ascii=False, indent=2)
            f.write("\n")
    if blessing_warns:        # 긴 출력 끝에서 놓치지 않게 한 번 더
        print("\n[경고] 대장장이의 축복이 %d%% 가 아닙니다:" % BLESSING_PERCENT)
        for m in blessing_warns:
            print("    " + m)
    bad = [k for k, (st, _) in results.items() if st not in ("PASS", "WARN")]
    if bad:
        raise Fail("실패: %s  (--only 로 해당 단계만 다시 실행할 수 있습니다)" % ", ".join(bad))
    if args.apply:
        print("\n남은 일: 서버/KR 클라/client-en/위키 커밋 -> gpf --release %s (KR/EN 클라 패치)," % spec["release"])
        print("        위키 운영 서버 pull + build-en --deploy, 판매 2주차 @ceiladmin 으로 천장 ON")
    return 0


# ---------------------------------------------------------------------------
# gpf (KR / EN 클라 패치)
# ---------------------------------------------------------------------------
KR_CLIENT = r"E:\tools\Need\NEEDResoruce"
PATCH_DIR = os.path.join(ROOT, "md", "patch")
BS = "\\"
PROB = BS.join(["data", "luafiles514", "lua files", "probabilityinfo"])
# KR 패치(patch_main.txt -> need_data.grf)는 EN 클라도 받는다. need_english.grf 에는 packageitem 만 있다
# (simplecashshopscript 는 글자가 없어 EN 빌드 대상이 아님 - Phase 4.28). 그래서 EN 패치는 packageitem 하나.
EGG_ENTRIES = {"KR": [PROB + BS + "packageitem.lub", PROB + BS + "simplecashshopscript.lub"],
               "EN": [PROB + BS + "packageitem.lub"]}
SIDE_REPO = {"KR": KR_CLIENT, "EN": EN_CLIENT}


def repo_bytes(side, name):
    """클라 저장소의 파일 바이트. 커밋 안 된 수정이 있으면 멈춘다 (패치 = 커밋된 내용)."""
    repo = SIDE_REPO[side]
    rel = name.replace(BS, "/")
    st = subprocess.run(["git", "-C", repo, "status", "--porcelain", "--", rel], capture_output=True).stdout
    if st.strip():
        raise Fail("%s %s 에 커밋 안 된 수정이 있습니다. 커밋한 뒤 다시 실행하세요" % (side, rel))
    return open(os.path.join(repo, name), "rb").read()


def gpf(args):
    import hashlib
    spec_path, spec = load_spec(args.release)
    en_build = os.path.join(EN_CLIENT, "en_build")
    for p in (en_build, os.path.join(en_build, "kr_split_429")):
        if p not in sys.path:
            sys.path.insert(0, p)
    import build_english as BE
    import make_en_gpf as MG

    entries = {"KR": OrderedDict(), "EN": OrderedDict()}
    origin = {}
    for side, names in EGG_ENTRIES.items():
        for n in names:
            entries[side][n] = repo_bytes(side, n)
            origin[(side, n)] = "행알 %s" % spec["release"]
    for wdir in args.with_:
        wdir = os.path.abspath(wdir)
        tag = os.path.basename(wdir.rstrip(BS + "/"))
        found = 0
        for side in ("KR", "EN"):
            base = os.path.join(wdir, side)
            for dp, _, fs in os.walk(base):
                for f in fs:
                    n = os.path.relpath(os.path.join(dp, f), base).replace("/", BS)
                    data = open(os.path.join(dp, f), "rb").read()
                    if data != repo_bytes(side, n):
                        raise Fail("--with %s: %s %s 가 지금 %s 저장소 파일과 다릅니다 (오래된 패치). 그 패치를 다시 만드세요"
                                   % (tag, side, n, side))
                    if n in entries[side] and entries[side][n] != data:
                        raise Fail("%s %s: 행알 파일과 --with %s 파일이 다릅니다" % (side, n, tag))
                    entries[side][n] = data
                    origin[(side, n)] = tag
                    found += 1
        if not found:
            raise Fail("--with %s: KR\\ / EN\\ 아래 파일이 없습니다 (make_gpf.py 가 만든 패치 폴더를 주세요)" % wdir)

    ymd = dt.date.fromisoformat(spec["release"]).strftime("%y%m%d")
    name = args.name or ("%s_egg" % ymd + "".join("_" + re.sub(r"_\d{8}$", "", os.path.basename(w.rstrip(BS + "/")))
                                                  for w in args.with_))
    date, _, rest = name.partition("_")
    names = {"KR": name + ".gpf", "EN": "%s_en_%s.gpf" % (date, rest)}
    out = os.path.join(PATCH_DIR, "lucky_egg_%s" % spec["release"])
    print("[NEED Lucky Egg Release] gpf  %s  %s" % (spec["release"], "APPLY" if args.apply else "DRY-RUN"))
    for side in ("KR", "EN"):
        print("\n%s  %s  (%s)" % (side, names[side], "patch_main.txt -> need_data.grf" if side == "KR"
                                  else "patch_en.txt -> need_english.grf"))
        for n, d in entries[side].items():
            print("    %-62s %9d bytes  %s" % (n, len(d), origin[(side, n)]))
    # 패치 직전에 다시 본다: stage2 뒤에 Rate 가 바뀐 적이 있다 (2026-11-28 카프라)
    print_blessing_check(LineFile(F_GROUP), spec["new"])
    if not args.apply:
        print("\n쓰지 않음. --apply 로 %s 에 만듭니다" % os.path.relpath(out, ROOT))
        return 0

    donation = donation_assets(spec["release"], True)
    if os.path.exists(out):
        shutil.rmtree(out)
    os.makedirs(out)
    shutil.copytree(donation, os.path.join(out, "donation"))
    report, files = OrderedDict(), []
    for side in ("KR", "EN"):
        path = os.path.join(out, names[side])
        ents = list(entries[side].items())
        BE.build_grf(path, [(n.encode("cp949"), d) for n, d in ents])
        BE.verify_grf(path)
        back = MG.entries(path)
        if set(back) != {n.encode("cp949") for n, _ in ents} or any(back[n.encode("cp949")] != d for n, d in ents):
            raise Fail("%s: 다시 읽은 내용이 다릅니다" % names[side])
        for n, d in ents:
            dst = os.path.join(out, side, n)
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            open(dst, "wb").write(d)
            files.append("%s  %s  %d bytes  sha256 %s  (%s)" % (side, n, len(d), hashlib.sha256(d).hexdigest(),
                                                                origin[(side, n)]))
        raw = open(path, "rb").read()
        report[names[side]] = OrderedDict(bytes=len(raw), sha256=hashlib.sha256(raw).hexdigest(),
                                          entries=OrderedDict((n, OrderedDict(bytes=len(d), sha256=hashlib.sha256(d).hexdigest(),
                                                                              source=origin[(side, n)])) for n, d in ents))
    heads = {s: subprocess.run(["git", "-C", r, "rev-parse", "--short", "HEAD"], capture_output=True).stdout.decode().strip()
             for s, r in SIDE_REPO.items()}
    with open(os.path.join(out, "gpf_report.json"), "w", encoding="utf-8") as f:
        json.dump(report, f, ensure_ascii=False, indent=1)
    with open(os.path.join(out, "files.txt"), "w", encoding="utf-8") as f:
        f.write("\n".join(files) + "\n")
    new = ", ".join("%s(%d)" % (e.get("name") or e["aegis"], e["id"]) for e in spec["new"])
    retire = ", ".join("%s(%d)" % (e.get("name") or e["aegis"], e["id"]) for e in spec.get("retire", [])) or "-"
    readme = [
        "NEED 행운의 알 클라 패치 (판매 %s ~ %s)" % (spec["start"], spec["end"]),
        "",
        "신규 %s / 종료 %s (의문의 알 구성 추가)" % (new, retire),
        "함께 묶은 패치: %s" % (", ".join(os.path.basename(w.rstrip(BS + "/")) for w in args.with_) or "없음"),
        "",
    ]
    for side in ("KR", "EN"):
        readme.append("[%s] %s  -> %s" % ("KR / 공통 목록 patch_main.txt" if side == "KR" else "EN / EN 목록 patch_en.txt",
                                          names[side], "need_data.grf" if side == "KR" else "need_english.grf"))
        readme += ["  %s   (%s)" % (n, origin[(side, n)]) for n in entries[side]]
    readme += [
        "",
        "EN 클라도 KR 목록 패치를 받으므로 simplecashshopscript.lub 는 KR 패치 하나로 KR/EN 모두 적용된다.",
        "같은 파일을 이미 올린 패치가 있어도 같은 바이트로 덮어쓸 뿐이라 안전하다.",
        "번호: 실제 patch_main.txt / patch_en.txt 마지막 번호 + 1. 파일을 서버 /patch/ 에 먼저 올리고 목록에 추가.",
        "Donation: 같은 게임 DB 배포 묶음의 donation/ 파일을 사용 (게임 재로드와 함께 배포).",
        "출처: KR %s, EN %s (커밋된 파일). 작성기 tools/need_lucky_egg_release.py gpf --release %s"
        % (heads["KR"], heads["EN"], spec["release"]),
        "KR\\, EN\\ 폴더: gpf 안의 파일을 풀어 둔 것(확인용). 해시: files.txt, gpf_report.json",
    ]
    with open(os.path.join(out, "README.txt"), "w", encoding="utf-8") as f:
        f.write("\n".join(readme) + "\n")
    spec["gpf"] = OrderedDict(dir=os.path.relpath(out, ROOT), files=list(names.values()),
                              donation=os.path.relpath(os.path.join(out, "donation"), ROOT),
                              with_=[os.path.basename(w.rstrip(BS + "/")) for w in args.with_],
                              kr_head=heads["KR"], en_head=heads["EN"], at=dt.datetime.now().strftime("%Y-%m-%d %H:%M:%S"))
    with open(spec_path, "w", encoding="utf-8", newline="\n") as f:
        json.dump(spec, f, ensure_ascii=False, indent=2)
        f.write("\n")
    print("\n작성 + 다시 읽기 확인 PASS: %s" % out)
    for k, v in report.items():
        print("    %-44s %8d bytes  sha256 %s" % (k, v["bytes"], v["sha256"][:16]))
    return 0


# ---------------------------------------------------------------------------
def main(argv=None):
    ap = argparse.ArgumentParser(description="NEED 신규 행운의 알 출시 자동화")
    sub = ap.add_subparsers(dest="cmd", required=True)
    p1 = sub.add_parser("stage1", help="서버 판매 준비 (확률 무관)")
    p1.add_argument("--new", required=True, help="신규 알 ItemID 목록 (쉼표 구분, 캐시샵 표시 순서)")
    p1.add_argument("--retire", default="", help="판매 종료할 알 ItemID 목록")
    p1.add_argument("--start", required=True, help="판매 시작일 YYYY-MM-DD")
    p1.add_argument("--end", required=True, help="판매 종료일 YYYY-MM-DD")
    p1.add_argument("--apply", action="store_true")
    p1.add_argument("--allow-dirty", action="store_true",
                    help="바꿀 파일에 커밋 안 된 수정이 있어도 진행")
    p2 = sub.add_parser("stage2", help="확률 확정 후: 천장 / KR·EN 확률 lub / 위키")
    p2.add_argument("--release", required=True, help="stage1 의 --start (md/lucky_egg_release/<release>.json)")
    p2.add_argument("--only", default="", help="일부만: %s (쉼표 구분)" % ",".join(PARTS))
    p2.add_argument("--hot", default="", help="위키 HOT 배지 추가 아이템 ID (자동: +9 이상 제련 보장권·상품권)")
    p2.add_argument("--new-badge", default="", help="위키 NEW 배지 아이템 ID")
    p2.add_argument("--apply", action="store_true")
    p3 = sub.add_parser("gpf", help="stage2 커밋 후: KR / EN 클라 패치(.gpf) 작성")
    p3.add_argument("--release", required=True)
    p3.add_argument("--with", dest="with_", action="append", default=[],
                    help="함께 묶을 다른 패치 폴더 (KR\\ EN\\ 아래 파일; 지금 저장소 파일과 같아야 함). 여러 번 가능")
    p3.add_argument("--name", default="", help="KR 패치 이름 (.gpf 제외). 기본 <yymmdd>_egg[_with 이름]")
    p3.add_argument("--apply", action="store_true")
    args = ap.parse_args(argv)
    if TOOLS not in sys.path:
        sys.path.insert(0, TOOLS)
    try:
        if args.cmd == "stage1":
            return stage1(args)
        if args.cmd == "stage2":
            return stage2(args)
        if args.cmd == "gpf":
            return gpf(args)
    except Fail as e:
        print("\n[STOP] %s" % e)
        return 2
    return 0


if __name__ == "__main__":
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    sys.exit(main())
