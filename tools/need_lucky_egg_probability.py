#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
행운의 알 출시 - KR 클라이언트 확률 정보(probabilityinfo) 생성

ProbabilityTool(E:\\tools\\tool\\ProbabilityTool) 을 GUI 없이 호출한다. GUI 의 LoadWorker /
analyze_candidates / generate 와 같은 순서이며, 설정(DB 경로)은 config/settings.json 을 그대로 쓴다.

  1. NEEDResoruce/probability_targets.yml 에 신규 알을 Enabled: true 로 추가
  2. 선택 상자 전용 packageitem.lub / simplecashshopscript.lub 를 staging 폴더에 생성
  3. 현재 KR 파일과 상자 단위로 비교 (추가 / 변경 / 삭제)
  4. install 이면 lub 2개를 data/luafiles514/lua files/probabilityinfo/ 에,
     probability_targets.yml / probability_validation.txt 를 NEEDResoruce 루트에 복사

ProbabilityTool 의 write_outputs 는 output_dir 바로 아래에 쓰므로 staging 을 거쳐 옮긴다.
"""

import copy
import os
import re
import shutil
import sys
from collections import OrderedDict
from pathlib import Path

PTOOL = Path(r"E:\tools\tool\ProbabilityTool")
KR_CLIENT = Path(r"E:\tools\Need\NEEDResoruce")
PROB_DIR = "data/luafiles514/lua files/probabilityinfo"
PK_NAME = "packageitem.lub"
SC_NAME = "simplecashshopscript.lub"
TARGETS = "probability_targets.yml"
VALIDATION = "probability_validation.txt"


class ProbFail(Exception):
    pass


def _import_tool():
    if str(PTOOL) not in sys.path:
        sys.path.insert(0, str(PTOOL))
    from app.models import BoxCandidate
    from app.parsers.packageitem_parser import PackageDocument
    from app.parsers.simplecashshop_parser import SimpleCashshopDocument
    from app.parsers.item_group_parser import load_item_group_index
    from app.services.cache_service import load_cached_item_data
    from app.services.target_service import SettingsStore, load_targets
    from app.services.output_service import build_plan, plan_summary, write_outputs
    return dict(BoxCandidate=BoxCandidate, PackageDocument=PackageDocument,
                SimpleCashshopDocument=SimpleCashshopDocument, load_item_group_index=load_item_group_index,
                load_cached_item_data=load_cached_item_data, SettingsStore=SettingsStore,
                load_targets=load_targets, build_plan=build_plan, plan_summary=plan_summary,
                write_outputs=write_outputs)


def package_blocks(path):
    """packageitem.lub -> {box_id: 블록 텍스트}"""
    if not os.path.exists(path):
        return OrderedDict()
    text = open(path, "rb").read().decode("cp949").replace("\r\n", "\n")
    out = OrderedDict()
    for m in re.finditer(r"^\t\[(\d+)\] = \{\n(.*?)^\t\}", text, re.M | re.S):
        out[int(m.group(1))] = m.group(2)
    return out


def generate(new_ids, staging, expect_root=None):
    """staging 에 4개 파일을 만들고 현재 KR 파일과의 상자 단위 차이를 돌려준다."""
    T = _import_tool()
    settings = T["SettingsStore"](PTOOL / "config" / "settings.json").load()
    if expect_root:
        want = os.path.normcase(os.path.abspath(os.path.join(expect_root, "db")))
        got = os.path.normcase(os.path.abspath(os.path.dirname(os.path.dirname(settings["item_group_db"]))))
        if want != got:
            raise ProbFail("ProbabilityTool 설정의 DB 경로(%s)가 이 서버(%s)와 다릅니다" % (got, want))
    package = T["PackageDocument"].load(settings["packageitem"])
    cash = T["SimpleCashshopDocument"].load(settings["simplecashshop"])
    data = T["load_cached_item_data"](settings["item_db_equip_path"], settings["item_db_usable_path"],
                                      settings["item_db_etc_path"], settings["import_item_db_paths"],
                                      PTOOL / "cache")
    if data.index.errors:
        raise ProbFail("Item DB 오류 %d건: %s" % (len(data.index.errors), data.index.errors[0].message[:200]))
    groups = T["load_item_group_index"](settings["item_group_db"])
    targets = T["load_targets"](KR_CLIENT / TARGETS)
    # 목록이 없으면 load_targets 는 빈 값을 돌려주고, 그대로 두면 기존 상자가 전부 지워진다.
    if not targets:
        raise ProbFail("상자 목록이 없거나 비어 있습니다: %s\n"
                       "이전 작업 PC나 tools/lucky_egg_release_stage/<최근 출시>/kr_probabilityinfo/ 에서 복사하세요"
                       % (KR_CLIENT / TARGETS))
    added_targets = []
    for iid in new_ids:
        if iid not in targets or not targets[iid].get("Enabled", True):
            targets[iid] = dict(targets.get(iid, {}), Enabled=True)
            added_targets.append(iid)
    pool = {c.item.item_id: copy.deepcopy(c) for c in data.candidates
            if c.item.source_type in {"usable", "import"}}
    for iid, t in targets.items():
        if iid in data.index.by_id and iid not in pool:
            pool[iid] = T["BoxCandidate"](data.index.by_id[iid], (), "")
        if iid in pool:
            pool[iid].enabled = t.get("Enabled", True)
            pool[iid].manual_group = t.get("Group")
    cands = sorted(pool.values(), key=lambda c: c.item.item_id)
    plan = T["build_plan"](cands, data.index, groups, None, package, cash)
    missing = [i for i in new_ids if i not in plan.blocks]
    if plan.excluded or missing:
        raise ProbFail("확률 정보 생성에서 빠진 상자: %s / 신규 누락 %s\n%s"
                       % (plan.excluded, missing, T["plan_summary"](plan, include_info=False)[-2000:]))
    rows = [dict(ItemId=c.item.item_id, Enabled=c.enabled, **({"Group": c.manual_group} if c.manual_group else {}))
            for c in cands if c.item.item_id in set(targets) or c.enabled]
    if os.path.isdir(staging):
        shutil.rmtree(staging)
    os.makedirs(staging)
    T["write_outputs"](staging, plan, package, cash, rows)

    cur = package_blocks(KR_CLIENT / PROB_DIR / PK_NAME)
    new = package_blocks(os.path.join(staging, PK_NAME))
    diff = OrderedDict(
        added=[i for i in new if i not in cur],
        removed=[i for i in cur if i not in new],
        changed=[i for i in new if i in cur and new[i] != cur[i]],
    )
    # 삭제는 목록에서 Enabled: false 로 끈 상자만 허용한다.
    lost = [i for i in diff["removed"] if targets.get(i, {}).get("Enabled", True)]
    if lost:
        raise ProbFail("끄지 않은 기존 상자 %d개가 삭제됩니다: %s\n"
                       "%s 에 상자가 빠졌는지 확인하세요. 일부러 지우려면 Enabled: false 로 적으세요"
                       % (len(lost), lost, KR_CLIENT / TARGETS))
    return dict(staging=staging, targets_added=added_targets, blocks=len(new), diff=diff)


def install(staging):
    """staging -> KR 클라이언트. 덮어쓴 원본 바이트를 돌려준다 (롤백용)."""
    dests = [
        (os.path.join(staging, PK_NAME), KR_CLIENT / PROB_DIR / PK_NAME),
        (os.path.join(staging, SC_NAME), KR_CLIENT / PROB_DIR / SC_NAME),
        (os.path.join(staging, TARGETS), KR_CLIENT / TARGETS),
        (os.path.join(staging, VALIDATION), KR_CLIENT / VALIDATION),
    ]
    before = OrderedDict()
    for src, dst in dests:
        before[str(dst)] = open(dst, "rb").read() if os.path.exists(dst) else None
        shutil.copyfile(src, dst)
    return before


def restore(before):
    for dst, b in before.items():
        if b is None:
            if os.path.exists(dst):
                os.remove(dst)
        else:
            open(dst, "wb").write(b)
