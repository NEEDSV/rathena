# -*- coding: utf-8 -*-
"""락 릿지 1차 개방 + 2차 보완 정적 검사. 서버/DB 없이 저장소 파일만 읽습니다.

  python -X utf8 tools/need_rockridge/check_static.py [저장소 경로]

드롭 17쌍 제거와 58행 유지, NPC 고유명 중복, 코인 보상 합계, 교환가, 인챈트 추첨표(원본 커밋 대조),
고정 코인 지급 잔존, 일일 초기화 시각, 세트 7조합, 인코딩, 승강기 전투 기록, 정예 경험치, 히피 기타를 확인하고 하나라도 어긋나면 종료 코드 1을 냅니다.
드롭은 db/re + db/import 를 읽은 값입니다. 최소 드롭률 보정까지 반영된 값은 맵서버의 @mobinfo 로 따로 확인하세요.
"""
import csv
import os
import re
import subprocess
import sys

ROOT = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
HERE = os.path.dirname(os.path.abspath(__file__))
BASE = 'a192740c2'      # 작업 기준 커밋 (인챈트 원본 추첨표)
GENERAL = [9459, 12404, 12382, 12411, 12390, 1329, 1332, 9461, 16079]     # 점검표의 '일반 9개'
COIN = {9459: 1, 12404: 2, 12382: 1, 12411: 2, 12390: 2, 12398: 3, 1329: 1, 1332: 2, 9461: 1, 16079: 2, 1299: 3, 14673: 3}
PRICE = {15176: 24, 15177: 24, 15178: 24, 15179: 24, 15180: 24, 20834: 150, 22131: 150, 16060: 180, 26107: 300}
FILES = ['npc/NEED/need_rockridge_manager.txt', 'npc/NEED/need_rockridge_npcname_en.txt', 'npc/re/guides/guides_rockridge.txt',
         'npc/re/merchants/enchan_rockridge.txt', 'npc/re/quests/quests_rockridge.txt', 'npc/re/mobs/dungeons/rockridge.txt']
SETS = [('Hippie_Guitar', 'Hippie_Cloth', 'Hippie_Feather'), ('Hippie_Cloth', 'Hippie_Rope', 'Hippie_Feather'),
        ('Huuma_Hundred_Petal', 'Golden_Ninja_Suit', 'Golden_Scarf'), ('Vigilante_Suits', 'Vigilante_Bow', 'Vigilante_Bedge'),
        ('Robe_Of_Elemental', 'Cloak_Of_Elemental', 'Origin_Of_Elemental'), ('Golden_Ninja_Suit', 'Golden_Scarf', 'Monokage'),
        ('Mine_Worker_Vest', 'Mine_Worker_Backpack', 'Mine_Worker_Pickax')]
fails = 0


def check(name, ok, detail=''):
    global fails
    fails += not ok
    print('%s  %-14s %s' % ('PASS' if ok else 'FAIL', name, detail))


def raw(path):
    with open(os.path.join(ROOT, path), 'rb') as f:
        return f.read()


def text(path, enc='cp949'):
    return raw(path).decode(enc, 'replace').replace('\r\n', '\n')


def code(s):
    """줄 주석을 지운 스크립트"""
    return re.sub(r'(?m)(^|\s)//[^\n]*', '', s)


def entries(path):
    """YAML 목록을 {Id: 블록}으로 나눔"""
    if not os.path.exists(os.path.join(ROOT, path)):
        return {}
    s = text(path, 'latin1')
    r = {}
    for m in re.finditer(r'(?ms)^  - Id: (\d+)\s*\n(.*?)(?=^  - |\Z)', s):
        r[int(m[1])] = m[2]
    return r


def drops(block, kind='Drops'):
    m = re.search(r'(?ms)^    %s:\n(.*?)(?=^    \w|\Z)' % kind, block)     # MvpDrops 와 Drops 를 구분
    block = m[1] if m else ''
    return [(m[1], int(m[2])) for m in re.finditer(r'(?m)^      - Item: (\S+)[^\n]*\n(?:        (?!Rate)[^\n]*\n)*        Rate: (\d+)', block)]


# 1. 드롭 -------------------------------------------------------------
rows = list(csv.DictReader(open(os.path.join(HERE, 'drops_before.csv'), encoding='utf-8-sig')))
mob, imp = entries('db/re/mob_db.yml'), entries('db/import/mob_db.yml')
left, lost, extra = [], [], []
mobs = sorted({int(r['mob_id']) for r in rows})
for m in mobs:
    now = drops(mob[m]) + drops(imp.get(m, ''))
    want = [(r['aegis'], int(r['rate'])) for r in rows if int(r['mob_id']) == m and r['action'] == '유지']
    gone = {r['aegis'] for r in rows if int(r['mob_id']) == m and r['action'] != '유지'}
    left += [(m, a) for a, _ in now if a in gone]
    lost += [(m, w) for w in want if w not in now]
    extra += [(m, n) for n in now if n not in want and n[0] not in gone]
n_rm = sum(r['action'] != '유지' for r in rows)
check('드롭 제거', n_rm == 17 and not left, '%d쌍, 남은 것 %s' % (n_rm, left))
check('드롭 유지', len(rows) - n_rm == 58 and not lost and not extra, '%d행, 사라짐 %s, 추가 %s' % (len(rows) - n_rm, lost, extra))
mvp = drops(mob[3741], 'MvpDrops') + drops(imp.get(3741, ''), 'MvpDrops')
check('거미전차 MVP', mvp == [('Old_Violet_Box', 5000)] * 2, '보상 %s' % mvp)
gone_all = {r['aegis'] for r in rows if r['action'] != '유지'}
other = [(m, a) for db in (mob, imp) for m, b in db.items() for a, _ in drops(b) + drops(b, 'MvpDrops') if a in gone_all]
check('다른 몬스터', not other, '같은 아이템을 떨어뜨리는 다른 몬스터 %s' % other)

# 2. NPC 고유명 -------------------------------------------------------
loaded, seen_conf = [], set()


def read_conf(path):
    if path in seen_conf or not os.path.exists(os.path.join(ROOT, path)):
        return
    seen_conf.add(path)
    for ln in raw(path).decode('cp949', 'replace').splitlines():
        m = re.match(r'\s*(npc|import|delnpc):\s*(\S+)', ln)
        if m and m[1] == 'npc':
            loaded.append(m[2])
        elif m and m[1] == 'import':
            read_conf(m[2])


read_conf('npc/re/scripts_main.conf')
for f in FILES:
    check('로드 등록', loaded.count(f) == 1, '%s %d회' % (f, loaded.count(f)))
names = {}
for f in loaded:
    if not os.path.exists(os.path.join(ROOT, f)):
        continue
    for m in re.finditer(r'(?m)^[^\s/][^\t\n]*\t(?:script|duplicate\([^)\n]*\)|shop|cashshop|itemshop|pointshop|marketshop)\t([^\t\n]+)\t', text(f)):
        n = m[1].split('::')[-1]
        names.setdefault(n, []).append(f)
mine = {n: fs for n, fs in names.items() if any(f in FILES for f in fs)}
dup = {n: fs for n, fs in mine.items() if len(fs) > 1}
check('NPC 고유명', len(mine) > 200 and not dup, '락 릿지 NPC %d개, 중복 %s' % (len(mine), dup))
en = re.findall(r'setnpcnameen\s+"[^"]*",\s*"([^"]*)"', text(FILES[1]))
miss = [n for n in en if n not in names]
check('영문 이름 대상', en and not miss, '%d개, 없는 NPC %s' % (len(en), miss))

# 3. 코인 -------------------------------------------------------------
man = code(text(FILES[0]))


def arr(src, name):
    m = re.search(r'setarray\s+%s\[0\]\s*,(.*?);' % re.escape(name), src, re.S)
    return [int(x) for x in re.findall(r'\d+', m[1])] if m else []


coin = dict(zip(arr(man, '$@rr_cd'), arr(man, '$@rr_coin')))
check('일일 12경로', coin == COIN and sum(coin.values()) == 23, '합계 %d' % sum(coin.values()))
check('일반 9개', sum(coin.get(i, 0) for i in GENERAL) == 14, '합계 %d' % sum(coin.get(i, 0) for i in GENERAL))
check('교환가', dict(zip(arr(man, '$@rr_shop_id'), arr(man, '$@rr_shop_price'))) == PRICE, '9종')
check('의상 분리', re.search(r'set\s+\$@RR_COSTUME\s*,\s*0|\$@RR_COSTUME\s*=\s*0\s*;', man) is not None, '기본값 0 = 판매 목록에서 제외')
q = code(text(FILES[4]))
give = re.findall(r'getitem\s*\(?\s*(?:25250|"?Coin_Of_Rr"?)\s*,\s*([^;]+);', q)
paid = set()
fixed = []
for g in give:
    m = re.match(r'callfunc\("F_NEED_RR_DailyCoin",\s*(\d+)\)$', g.strip())
    if m:
        paid.add(int(m[1]))
    elif g.strip() != '$@RR_MAIN_COIN':
        fixed.append(g)
check('코인 지급', paid == set(COIN) and not fixed, '설정값을 쓰지 않는 지급 %s' % fixed)

# 4. 인챈트 추첨표 ----------------------------------------------------
ids = {}
for f in ('db/re/item_db_etc.yml', 'db/re/item_db_equip.yml', 'db/re/item_db_usable.yml'):
    for i, b in entries(f).items():
        m = re.search(r'AegisName: (\S+)', b)
        if m:
            ids[m[1]] = i
org = subprocess.run(['git', '-C', ROOT, 'show', BASE + ':npc/re/merchants/enchan_rockridge.txt'], capture_output=True).stdout.decode('cp949', 'replace')
tables = []
for part in re.split(r'\.@r = rand\(1,', org)[1:]:
    total = int(re.match(r'\d+', part)[0])
    t, prev = [], 1
    for m in re.finditer(r'(else )?(?:if \(\.@r < (\d+)\) )?\.@card\[[^\]]+\] = getiteminfo\("(\w+)", ITEMINFO_ID\);', part):
        up = int(m[2]) if m[2] else total + 1
        t.append((ids.get(m[3]), up - prev))
        prev = up
        if up == total + 1:
            break
    tables.append(t)
e = code(text(FILES[3]))
for k, t, s in (('hi', 0, 215), ('lo', 1, 206), ('acc', 2, 236)):
    now = list(zip(arr(e, '.%s_id' % k), arr(e, '.%s_w' % k)))
    ok = len(tables) == 3 and sorted(now) == sorted(tables[t]) and sum(w for _, w in now) == s
    check('추첨표 ' + k, ok, '%d종, 합 %d' % (len(now), sum(w for _, w in now)))
check('인챈트 대상', (arr(e, '.armor_id'), arr(e, '.garment_id'), arr(e, '.accessory_id')) == ([15176, 15177, 15178, 15179, 15180], [20820, 20821, 20822], [28441, 28442]), '10종')

# 5. 초기화 시각, 세트 ------------------------------------------------
qdb = entries('db/re/quest_db.yml')
bad = [i for i in COIN if not re.search(r'(?m)^    TimeLimit: 4h\s*$', qdb.get(i, ''))]
check('매일 04시', not bad, '대기 퀘스트 12개, 어긋남 %s' % bad)
combo = text('db/re/item_combos.yml', 'latin1')
blocks = [set(re.findall(r'(?m)^          - (\w+)', b)) for b in combo.split('      - Combo:')[1:]]
bad = [s for s in SETS if set(s) not in blocks]
check('세트 7조합', not bad, '없음 %s' % bad)

# 6. 파일 형식 --------------------------------------------------------
for f in FILES[:5]:
    b = raw(f)
    try:
        b.decode('cp949')
        ok = b.count(b'\r\n') in (0, b.count(b'\n'))   # Windows 작업본은 CRLF, 서버는 LF. 섞이면 실패
    except UnicodeDecodeError as x:
        ok = False
    # CP949 두 번째 바이트 뒤의 \" 는 서버가 이스케이프로 읽지 않음
    esc = len(re.findall(rb'[\x81-\xfe][\x41-\xfe]\\"', b))
    check('인코딩', ok and not esc, '%s CP949, 위험한 \\" %d' % (f, esc))
# 7. 2차, 3차 보완 회귀 (승강기 전투 생략, 정예 경험치, 히피 기타) ---------
m = re.search(r'(?ms)^rockmi2,97,120,\d+\tscript\t[^\n]*#rrevt10\t.*?^}', q)
el = m[0] if m else ''
gives = re.findall(r'getitem 25248,\s*(\d+)', el)
st18 = el[el.find('if (rock_main_quest == 18) {'):el.find('if (rock_main_quest == 19')]
gate = st18.find('if (!getd("$rr_elev_ok_" + .@cid)) {')
check('승강기 성공 조건', 0 <= gate < st18.find('getitem 25248') and st18.count('rock_main_quest = 19;') == 1, '처치 완료 기록을 확인한 뒤에만 상자 지급')
m = re.search(r'(?ms)^-\tscript\trrelev#0\t-1,\{.*?^}', q)
dead = m[0] if m else ''
m = re.search(r'(?ms)^function\tscript\tF_NEED_RR_ElevClose\t\{.*?^}', q)
shut = m[0] if m else ''
ok_on = re.findall(r'setd "\$rr_elev_ok_" \+ \S+ 1;', q)
lone = dead[dead.find('if (!playerattached()) {'):dead.find('.@kill =')]
check('승강기 처치 기록', len(ok_on) == 1 and 0 <= dead.find('if (.@kill != 7) {') < dead.find(ok_on[0]) and '$@rr_elev_void_' in lone and lone.rstrip().endswith('}') and 'end;' in lone, '성공 표시는 소환분의 사망 이벤트 3건이 모였을 때만, 처치자 없는 소멸은 제외')
check('승강기 소멸 추정 금지', 'unitexists(killedgid)' not in q and '!unitexists' not in dead and 'killedgid' not in el + dead, '사라진 개체를 처치로 짐작하는 조건 없음')
check('승강기 소환', len(re.findall(r'\bmonster\b', el)) == 1 and '"rrelev#" + .@slot + "::OnDead" + (.@i + 1)' in el and [arr(el, '.@' + k) for k in ('mob', 'x', 'y')] == [[3736, 3737, 3738], [95, 101, 99], [116, 116, 110]], '3종, 좌표, 칸별 사망 이벤트')
dup = [int(x) for x in re.findall(r'(?m)^-\tduplicate\(rrelev#0\)\trrelev#(\d+)\t-1$', q.replace('\r', ''))]
check('승강기 기록 칸', dup == list(range(1, 30)) and '.@i <= 30' in el and el.count('% 30') == 1 and re.findall(r'(?m)^OnDead(\d):', dead) == ['1', '2', '3'], '칸 0~29 = 원본 1 + 복제 %d' % len(dup))
t = el[el.find('detachrid;'):el.find('S_Remove:')]
check('승강기 만료', el.count('.@limit = 300;') == 1 and re.search(r'sleep \.@limit \* 1000;\s*if \(getd\("\$@rr_elev_try_" \+ \.@cid\) != \.@try\)\s*end;', t) is not None and 0 <= t.rfind('"F_NEED_RR_ElevClose"') < t.rfind('callsub S_Remove') and 'getitem' not in t and 'rock_main_quest' not in t, '300초, 시도 번호 확인, 기록을 닫은 뒤 정리, 지급 없음')
check('승강기 상자', gives == ['1', '1'] or gives == ['1'], '지급 %s' % gives)
mdb = entries('db/re/mob_db.yml')
for quest, mob, coin in ((12399, 3747, 3), (12400, 3748, 3), (12401, 3749, 3), (12402, 3740, 3)):
    m = re.search(r'case %d:(?:(?!case ).)*?getexp (\d+),\s*(\d+);\s*\.@mob_id = (\d+);' % quest, q, re.S)
    want = tuple(int(re.search(r'(?m)^    %s: (\d+)' % k, mdb.get(mob, ''))[1]) * 10 for k in ('BaseExp', 'JobExp'))
    got = tuple(map(int, m.groups())) if m else None
    check('정예 경험치 %d' % quest, got == want + (mob,), '%s, 기준은 몬스터 %d 기본 경험치 x 10 = %s' % (got, mob, want))
edb = entries('db/re/item_db_equip.yml')
for item, name in ((1944, '히피 기타'), (26200, '히피 로프')):
    b = edb.get(item, '')
    check(name, re.findall(r'getskilllv\("?(\w+)"?\)', b) == ['WM_LESSON'] and 'bonus bAspdRate,.@lvl;' in b, '레슨(WM_LESSON) 레벨 기준')
print('\n결과: %s' % ('모두 통과' if not fails else '%d건 실패' % fails))
sys.exit(1 if fails else 0)
