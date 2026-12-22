# 신규 행운의 알 출시 자동화

사람이 정하는 것은 **신규 알 구성품의 Rate**(`db/re/item_group_db.yml`) 하나뿐이다.
나머지 작업은 아래 두 명령이 처리한다. 둘 다 `--apply` 없이 실행하면 dry-run이다.

## 1단계: 판매 준비 (확률과 무관)

```
python tools/need_lucky_egg_release.py stage1 --new 23095,23106 --retire 23034,23051 --start 2026-10-16 --end 2026-10-29
python tools/need_lucky_egg_release.py stage1 ... --apply
```

| 파일 | 변경 |
| --- | --- |
| `db/re/item_db_usable.yml` | 신규 알: NoTrade/NoCart/NoGuildStorage/NoMail/NoAuction 삭제 (NoDrop·NoSell 유지), `getitem 399905,1;` (행운 포인트) 추가 |
| `db/need/lucky_egg_db.yml` | 신규 알 `ShowRate: false -> true`, `# AegisName` 주석 |
| `db/import/item_cash.yml` | New 탭: 신규 알을 MYSTERIOUS_EGG 바로 아래에 추가 (1,000 캐시), 종료 알 제거 |
| `db/re/item_group_db.yml` | MYSTERIOUS_EGG(의문의 알)에 종료 알 추가 (Rate 1) |
| `npc/NEED/need_past_lucky_egg_shop_full.txt` | 종료 알 `.EggEnabled 0 -> 1` |

- `--new`의 순서가 캐시샵 표시 순서다.
- 사전 검사: lucky_egg_db 행, 아이템 그룹, item_name_en, 추억의 알 상점 행
- 바꿀 파일에 커밋 안 된 수정이 있으면 멈춘다 (`--allow-dirty`로 진행 가능)
- 저장 후 다시 읽어 검증하고, 실패하면 `tools/lucky_egg_release_backup/<시각>/`에서 원본을 복원한다.
- 출시 정보는 `md/lucky_egg_release/<start>.json`에 남고, 2단계가 이 파일을 읽는다.

## 2단계: 확률 확정 후

```
python tools/need_lucky_egg_release.py stage2 --release 2026-10-16
python tools/need_lucky_egg_release.py stage2 --release 2026-10-16 --apply
python tools/need_lucky_egg_release.py stage2 --release 2026-10-16 --only wiki --apply     (일부만 다시)
```

| 순서 | 대상 | 도구 |
| --- | --- | --- |
| 1 | 시즌 천장 `npc/NEED/need_lucky_ceiling.txt` | `tools/need_lucky_egg_ceiling_sync.py --egg <id> --apply` (정책 `tools/need_lucky_egg_ceiling_policy.json`) |
| 2 | KR 확률 정보 `NEEDResoruce/data/luafiles514/lua files/probabilityinfo/{packageitem,simplecashshopscript}.lub` + `probability_targets.yml` | `tools/need_lucky_egg_probability.py` (ProbabilityTool을 GUI 없이 호출, staging 거쳐 설치) |
| 3 | EN 확률 정보 `NEEDResoruce_EN/.../packageitem.lub` | `NEEDResoruce_EN/en_build/egg_release/egg_packageitem_resync.py --install` (P1~P5 / I1·I2 / 변조 3종, Phase 4.10 stamp 갱신) + `build_english.py --check` |
| 4 | 위키 KR/EN | `NeedWiki/tools/wiki_egg_release.py --apply --check` (KR 문서, egg_list, manifest, 색인, EN 오버레이, `wiki_build.py check`, partial EN 빌드 한글 0) |

- 위키 배지: +9 이상 **제련 보장권 / 제련 상품권**은 HOT이 자동으로 붙는다 (2026-10-12 운영자 결정).
  - 다른 아이템은 `--hot <id,...>`로 HOT을, `--new-badge <id,...>`로 NEW를 붙인다.
- 위키 행 순서: 배지 있는 행 → 확률 오름차순 → 이름(`[` → 한글 → 그 밖).
  - 기존 행알 문서 37개 중 34개가 바이트까지 똑같이 재현된다. 나머지 3개는 원래 수작업 예외다.
- KR lub 비교에서 이번 알이 아닌 상자가 바뀌면 `[NOTE]`로 알려 준다. 서버 구성품이 클라 표시보다 최신이라는 뜻이다.
- 상자 목록 `NEEDResoruce/probability_targets.yml`이 없거나 비어 있으면, 또는 기존 상자가 지워지게 되면 KR/EN 단계가 멈춘다. 일부러 지울 상자는 목록에서 `Enabled: false`로 적는다. 이 파일은 git에 없으니 PC를 옮길 때 따로 복사한다.
- 기본 실행에 Donation 목록과 아이콘 생성이 포함된다. 이 부분만 재생성할 때는 `stage2 --release <시작일> --only donation --apply`를 사용한다. `lucky_egg_db`에서 `ShowRate: true`인 알과 기존 출시 묶음의 역대 구성품을 사용한다. 기본 GRF가 다른 위치에 있으면 `NEED_DONATION_BASE_GRF`를 작업 PC 환경에 한 번 설정한다.
- **대장장이의 축복(6635)은 5% 규칙** (2026-11-28 운영자): 신규 알 그룹에 대축이 있으면 Rate가 그 SubGroup 합계의 정확히 5%여야 한다.
  - 다르면 stage2와 gpf가 `[경고]`를 크게 출력하고, stage2 결과표에 `대축 5%  WARN`이 남는다. 작업은 멈추지 않는다.
  - 대축이 없는 알은 `NONE`으로만 표시한다.

## 3단계: 클라 패치 (.gpf) — 2단계 커밋 후

```
python tools/need_lucky_egg_release.py gpf --release <start> [--with md/patch/<같이 나갈 패치 폴더>] [--apply]
```

- 결과: `md/patch/lucky_egg_<start>/`
  - KR `<yymmdd>_egg.gpf` (patch_main.txt → need_data.grf): packageitem.lub + simplecashshopscript.lub
  - EN `<yymmdd>_en_egg.gpf` (patch_en.txt → need_english.grf): EN packageitem.lub
  - README.txt, files.txt, gpf_report.json, 그리고 확인용으로 풀어 둔 `KR\`, `EN\`
  - `donation/game-catalog.json`, `donation/item-icons.zip`. 기존 게임 DB 배포에서 같은 리비전의 두 파일을 함께 적용한다. 개별 알 등록은 필요 없다.
- EN 클라도 KR 목록 패치를 받는다. simplecashshopscript는 need_english.grf에 없으므로 KR 패치 하나로 KR/EN 모두 적용된다.
- 파일은 KR/EN 저장소의 **커밋된** 상태에서 가져온다. 커밋 안 된 수정이 있으면 멈춘다.
- `--with`: 같은 업데이트에 나갈 다른 패치 폴더를 하나로 묶는다 (예: 인챈트 V2 `make_gpf.py` 결과).
  - 그 폴더의 `KR\`·`EN\` 파일이 지금 저장소 파일과 다르면 오래된 패치로 보고 멈춘다.
  - 이미 올린 패치와 겹쳐도 같은 바이트로 덮어쓸 뿐이다.
- 2026-11-09 첫 사용: `--with md/patch/enchant_v2_ep162_20261109` → `261114_egg_enchant_v2_ep162.gpf` / `261114_en_egg_enchant_v2_ep162.gpf`.

## 도구가 하지 않는 것 (운영자)

- 커밋 / push
  - 서버 need-server
  - KR 클라 NEEDResoruce
  - client-en (`en_build/egg_release/`)
  - NeedWiki
- 패치 업로드: `.gpf`를 서버 `/patch/`에 올리고 patch_main.txt / patch_en.txt에 번호 추가 (만드는 것은 3단계)
- 위키 운영 서버: `git pull --ff-only` 후 `build-en --mode partial --overlay i18n/en --output en --deploy`
- 판매 2주차: `@ceiladmin`으로 천장 상품 판매 ON
- 의상 인챈트 스톤 상자 행알
  - `npc/re/merchants/malangdo_costume.txt` (box_list, `.CurrentCostumeGroup`)
  - 위키 `costume_enchant.json`
