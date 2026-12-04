# NEED 사념의 무기 랜덤 옵션 재설정 개발 보고서

작성일 2026-12-02

브랜치 `feature/need-vicious-mind-reroll` · 기준 커밋 `92fa4fdfbf`

공중요새 사념의 무기 17종을 대상으로, 대상 무기 1개의 랜덤 옵션 3개를 다시 뽑는 NPC를 구현했다. 재료는 플레이어가 지정한 별도 인스턴스 3개이며, 초기 비용은 1,000,000 Zeny다. 개발과 QA는 별도 워크트리, 루프백 게임 서버, 테스트 캐릭터 및 독립 MariaDB 스키마에서 진행했다. 본서버 적용과 재시작은 운영자 승인 대기 상태다.

## 대상 무기 및 획득 경로

한국어 표기는 `db/re/item_db_equip.yml`, 영어 표기는 `db/need/item_name_en.yml`의 `NameEN`을 사용한다. `npc/NEED/instances/SkyFortress.txt`가 소환하고 `db/re/mob_db.yml`에서 옵션 그룹을 부여하는 몹 여섯 종을 대조했다. 표의 괄호 값은 런타임 드롭률 보정에 앞선 DB 원본 `Rate`다.

| ID | AegisName | 한국어 | 영어 | 그룹 | 몹 ID (원본 Rate) |
| ---: | --- | --- | --- | --- | --- |
| 1400 | `Sinister_Spear` | 사념의 스피어 | Vicious Mind Spear | `AS_WEAPON_5` | 3477 (10), 3483 (15) |
| 1450 | `Sinister_Lance` | 사념의 랜스 | Vicious Mind Lance | `AS_WEAPON_5` | 3477 (10), 3483 (15) |
| 1600 | `Sinister_Rod` | 사념의 로드 | Vicious Mind Rod | `AS_WEAPON_1` | 3480 (10), 3482 (15) |
| 1800 | `Sinister_Fist` | 사념의 피스트 | Vicious Mind Fist | `AS_WEAPON_5` | 3479 (10), 3481 (15) |
| 1900 | `Sinister_Viollin` | 사념의 바이올린 | Vicious Mind Violin | `AS_WEAPON_2` | 3480 (10), 3482 (15) |
| 1996 | `Sinister_Wire` | 사념의 와이어 | Vicious Mind Wire | `AS_WEAPON_2` | 3480 (10), 3482 (15) |
| 2026 | `Sinister_Staff` | 사념의 스태프 | Vicious Mind Staff | `AS_WEAPON_1` | 3480 (10), 3482 (15) |
| 13128 | `Sinister_Revolver` | 사념의 리볼버 | Vicious Mind Revolver | `AS_WEAPON_2` | 3480 (10), 3482 (15) |
| 13328 | `Sinister_Huuma` | 사념의 풍마수리검 | Vicious Mind Huuma Shuriken | `AS_WEAPON_4` | 3479 (10), 3481 (15) |
| 13455 | `Sinister_Saber` | 사념의 세이버 | Vicious Mind Saber | `AS_WEAPON_3` | 3477 (10), 3483 (15) |
| 16041 | `Sinister_Mace` | 사념의 메이스 | Vicious Mind Mace | `AS_WEAPON_3` | 3479 (10), 3481 (15) |
| 18121 | `Sinister_Bow` | 사념의 보우 | Vicious Mind Bow | `AS_WEAPON_2` | 3480 (10), 3482 (15) |
| 21016 | `Sinister_Twohand_Sword` | 사념의 투핸드소드 | Vicious Mind Two-Handed Sword | `AS_WEAPON_5` | 3477 (10), 3483 (15) |
| 28008 | `Sinister_Katar` | 사념의 카타르 | Vicious Mind Katar | `AS_WEAPON_5` | 3479 (10), 3481 (15) |
| 28107 | `Sinister_Twohand_Axe` | 사념의 투핸드액스 | Vicious Mind Two-Handed Axe | `AS_WEAPON_3` | 3479 (10), 3481 (15) |
| 28605 | `Sinister_Book` | 사념의 북 | Vicious Mind Book | `AS_WEAPON_4` | 3479 (10), 3481 (15) |
| 28706 | `Sinister_Dagger` | 사념의 대거 | Vicious Mind Dagger | `AS_WEAPON_4` | 3477 (10), 3483 (15) |

`3477 AS_IMMORTAL_CORPS`, `3479 AS_ZOMBIE_MASTER`, `3480 AS_CURSED_SOLDIER`는 요새 내부 일반 몹이다. `3481–3483 AS_EVIL_SHADOW1–3`은 요새 그림자 몹이다. 같은 무기의 두 출처에 지정된 옵션 그룹은 모두 일치했다. `db/import/wiki_item_group.yml`의 사념 무기 항목과 17종 목록이 일치한다. 별도 AegisName을 쓰는 일본판 `_J` 계열은 이 공중요새 드롭 목록에 포함되지 않는다.

## 드롭 옵션 생성과 재사용

- 기존 경로는 `mob.cpp`에서 `s_mob_drop::randomopt_group`으로 로드된 옵션 그룹을 찾아 `s_random_opt_group::apply`를 호출한다. 재설정도 대상 무기의 실제 몹 드롭 항목에서 해당 그룹을 찾아 같은 함수를 호출한다. 같은 무기의 유효 드롭에서 그룹이 누락되거나 서로 다르면 중단한다.
- `apply`는 옵션 저장 슬롯 5개의 ID·값·파라미터를 먼저 비운다. 각 필수 슬롯에 대해 후보를 균등하게 하나 뽑고 그 항목의 `Chance/10000`을 검사한다. 최대 후보 수의 3배만큼 시도한 뒤에도 성공이 없으면 동일 후보 목록에서 균등 폴백을 한다. 선택된 수치 범위 안에서 정수 값을 균등하게 뽑는다.
- 현재 그룹 5개는 필수 슬롯 1–3만 있고 `MaxRandom`은 0이다. 동일 ID의 후보 행이 다른 수치 구간으로 중복되어 있는 경우에도 원본 행을 모두 유지한다. 추첨은 슬롯별로 독립이며, 같은 옵션이 다시 나오거나 수치가 낮아질 수 있다. 지원 형태를 벗어난 설정이나 결과는 소모 전에 거부한다.

| 그룹 (DB ID) | 슬롯별 후보 행 수 | 값 범위 요약 (슬롯 1 / 2 / 3) | Param |
| --- | --- | --- | --- |
| AS_WEAPON_1 (7) | 13 / 24 / 9 | 1–20 / 1–30 / 1–50 | 0 |
| AS_WEAPON_2 (8) | 14 / 24 / 9 | 0–20 / 1–30 / 1–50 | 0 |
| AS_WEAPON_3 (9) | 19 / 24 / 9 | 0–20 / 1–30 / 1–50 | 0 |
| AS_WEAPON_4 (10) | 19 / 24 / 10 | 0–20 / 1–20 / 1–50 | 0 |
| AS_WEAPON_5 (11) | 20 / 24 / 9 | 0–20 / 1–30 / 1–50 | 0 |

범위는 슬롯에 속한 여러 옵션의 최솟값과 최댓값을 요약한 것이다. 항목별 범위와 가중치의 기준은 `db/re/item_randomopt_group.yml`과 `db/re/item_randomopt_db.yml`에 있다. [슬롯별 ID·수치 구간·추첨 가중치 조사 출력](E:/tools/Need/outputs/vicious-mind-qa/profiles.out)

## NPC와 설정

- **사념 무기 재설정 / Vicious Mind Reroll** · `lasa_in01,172,68` · 내부 이름 `Vicious Mind#needvm`. 같은 구역의 통합 인챈트 `172,64`, 초심자 인챈트 `172,66`와 인접한다. 저장소 맵 캐시에서 NPC 셀과 인접 `171,68`은 모두 통행 가능했고, QA 캐릭터가 해당 자리에서 대화했다.
- `needtr`, 언어별 `getitemname`, `setnpcnameen`을 사용한다. 대상·재료 목록은 페이지 단위로 표시하며, 화면을 전환할 때 이전 문구를 지운다. 대상 미리보기에서 현재 옵션을 보여 주고 빈 옵션은 한 줄로 안내한다. 재료 3개는 각 목록에서 직접 선택한 뒤 최종 화면에서 대상, 재료, 금액, 소모 경고를 확인한다. 성공하면 새 옵션을 보여 준다.
- 통합 인챈트 NPC의 인벤토리 선택 흐름과 장비 변경 후 클라이언트 갱신 방식을 참고했다. 기존 `setrandomoption`은 장착 슬롯을 대상으로 하고, 기존 인챈트의 슬롯/재료 처리는 이 기능이 요구하는 동시 저장을 제공하지 않는다. NPC의 명령은 선택 검증 및 새 트랜잭션 경로로 연결했다.
- 비용 설정은 `npc/NEED/need_vicious_mind_reroll.txt`의 `OnInit`에 있다. `.MaterialCount`는 기본 3개, 지원 범위 1–12개다. `.ZenyCost` 기본값은 `1000000`이다. 재료 종류는 자유이며, 동일 아이템 ID라도 인벤토리 인스턴스가 서로 달라야 한다.
- 대상은 인벤토리에 있는 비장착 무기다. 유효한 제련·카드·귀속·즐겨찾기·등급·파손 상태를 가진 대상의 속성은 보존한다. 재료는 즐겨찾기, 귀속, 제련, 카드, 등급, 파손이 하나라도 있으면 거부한다. 대여·기간제, 장착 전환 등록, 고유 ID가 없거나 중복된 인스턴스, 비정상 형식이나 수량을 가진 장비는 거부한다. 거래·노점·창고·제련·기존 인챈트 등 조작 상태와 우편 첨부 및 처리 중 상태도 검사한다.

## 원자성 및 장애 처리

1. NPC 대화의 서버 측 상태에 선택 시점의 인벤토리 슬롯, 캐릭터 세션, 아이템 전체 스냅샷과 고유 ID를 기록한다. 확정 후 현재 인벤토리·재화·적격성을 다시 비교한다. 같은 대상이나 재료는 목록에서 제외하고 서버에서도 중복 검증한다.
2. 플레이어가 대상 선택을 시작하면 Map 서버가 인벤토리·카트·캐릭터를 일반 저장한다. 새로운 무기나 잔액을 먼저 기록하는 단계이며, 재설정 비용은 확정 트랜잭션에서 처리한다. 확정 후 Map 서버가 Char 서버에 저장 순서 확인 요청을 보낸다. Char 서버는 같은 연결로 앞서 도착한 저장을 처리한 뒤 현재 캐릭터와 담당 Map 서버를 검증하고 고유 감사 레코드를 반환한다. 이 사이에 새 캐릭터 저장이 시작되거나 DB에 있는 무기·제니가 현재 메모리와 다르면 처리하지 않는다. 확인 대기 중 들어오는 같은 NPC의 중복 확정 클릭은 무시한다.
3. 옵션은 인메모리 복사본에서 기존 드롭 함수로 먼저 생성한다. 독립 SQL 연결은 자동 재연결을 끄고 캐릭터 잠금과 관련 행 잠금을 획득한다. Char·Inventory·감사 테이블이 InnoDB이고 `innodb_flush_log_at_trx_commit=1`인지 확인한다. 하나의 트랜잭션으로 대상 행의 옵션 열만 갱신하고, 지정 재료 행을 삭제하고, Zeny를 차감하고, 감사 레코드를 성공으로 기록한다. 확정 저장이 실패하면 미커밋 작업 전체가 롤백된다.
4. 확정 저장이 확인되면 동일 Map 이벤트에서 기존 `pc_delitem`, `pc_payzeny`로 메모리 및 클라이언트를 갱신한다. 대상 인스턴스는 옵션 배열만 덮어쓴 뒤 인벤토리 표시를 새로 보낸다. Char 서버는 다음 일반 저장에서 Zeny 캐시가 우연히 현재 값과 같아도 SQL을 갱신한다.
5. SQL `COMMIT` 응답을 놓치면 새 연결에서 같은 캐릭터 잠금을 획득하고 감사 레코드로 결과를 확인한다. 결과 확인까지 실패하면 기존 메모리 스냅샷 저장을 차단하고 세션을 종료한다. Char 서버가 재접속용 캐릭터를 읽기 전 이전 SQL 세션이 잠금을 해제했는지 확인한다. 재접속 시 DB의 확정 결과를 읽는다. 감사 레코드가 `prepared` 상태면 그 레코드에 확정 저장된 재설정이 없음을 뜻하며 자동 재실행하지 않는다. 자산 변경 직전까지 도달한 시도는 `prepared`에도 선택한 자산과 추첨 내역을 남긴다.

성공 감사 기록에는 DB 생성/완료 시각, 계정·캐릭터 ID, 대상·재료의 아이템 ID와 고유 ID, 옵션 전체의 변경 전후 ID·값·파라미터, Zeny, 결과와 사유가 들어간다. 장비·제니 일반 로그는 `LOG_TYPE_ENCHANT`를 사용한다. 어떤 작업에서 발생했는지는 감사 번호, 시각, 캐릭터 및 아이템 ID로 대조할 수 있다. SQL 커밋 뒤 Map이 메모리 갱신 전에 중단된 경우에는 트랜잭션 안의 감사 기록으로 확정 결과를 조회한다. DB에 기록할 수 없는 실패는 Map 경고 로그에 남긴다.

## 변경 파일

| 경로 | 주요 내용 |
| --- | --- |
| `npc/NEED/need_vicious_mind_reroll.txt`, `npc/scripts_need.conf` | NPC, KR/EN 문구, 대상 및 재료 선택, 비용, 로드 목록 |
| `src/map/need_vicious_mind.cpp/.hpp` | 드롭 그룹 조회, 스냅샷 검증, 추첨, SQL 확정, 메모리 및 감사 동기화 |
| `src/custom/script.inc`, `src/custom/script_def.inc`, `src/map/script.cpp` | 전용 스크립트 명령 및 대화 종료 정리 |
| `src/map/pc.hpp`, `src/map/clif.cpp`, `src/map/chrif.cpp`, `src/map/map.cpp` | 플레이어 작업 상태, 메뉴 중복 처리, 저장 순서 확인, SQL 연결 |
| `src/char/char.cpp/.hpp`, `src/char/char_mapif.cpp` | 저장 순서 확인 응답, Zeny 캐시 갱신, 재접속 잠금 확인 |
| `src/common/sql.cpp/.hpp`, `src/common/need_vicious_mind_persistence.hpp` | SQL 자동 재연결 제어, 타임아웃, 캐릭터 잠금 |
| `sql-files/need_vicious_mind_reroll.sql` | Char·Inventory InnoDB 전환, 작업별 감사 테이블 |
| `src/map/map-server*.vcxproj*` | Windows 프로젝트에 새 소스 등록 |

## 검증 결과

2026-12-04 재검증에서 사념의 로드 4개를 생성한 직후 기존 버전이 `persisted_snapshot_differs`로 거부하는 상황을 재현했다. 같은 조건에서 수정본은 첫 시도에 성공했다. DB에서 대상 로드 1개, 새 옵션 3개, 100만 Zeny 차감을 확인했다. [수정 전 재현](E:/tools/Need/outputs/vicious-mind-qa/presave-before.out) · [수정 후 재현](E:/tools/Need/outputs/vicious-mind-qa/presave-after.out)

| 검증 항목 | 결과 | 확인 내용 |
| --- | --- | --- |
| Release x64 Char·Map 빌드 및 NPC 로드 | PASS | 대상 서버 프로젝트 빌드와 루프백 로그인·NPC 로드 |
| 대상 17종 | PASS | 실제 인벤토리에서 전종이 2페이지에 표시됨 |
| 정상, 동일/다른 종류 혼합 재료 | PASS | 대상 세이버를 유지하고 별개 세이버·스피어·스태프 3개와 100만 Zeny만 차감 |
| 대상 속성 및 옵션 초기화 | PASS | SQL 행의 비옵션 필드를 전수 비교. 행 ID, UID, 제련, 카드 4칸, 귀속·식별·파손·즐겨찾기·등급 보존, 옵션 1–3 생성, 4–5 초기화 |
| 대상/재료 중복 | PASS | 대상과 이미 선택한 재료는 다음 메뉴에서 제외. 같은 UID를 가진 두 DB 인스턴스를 테스트에 넣어 거부 확인 |
| 재료·Zeny 부족, 장착 및 보호 | PASS | 장착, 즐겨찾기·제련·귀속·카드 재료를 제외하고 비용 또는 재료가 부족한 시도는 무변경 |
| 취소 및 확정 전 접속 종료 | PASS | 확정 취소와 대화 중 연결 종료에서 대상 옵션·재료·Zeny 유지 |
| 선택 후 상태 변경 | PASS | 실제 인벤토리 탭 변경으로 선택된 재료를 즐겨찾기에 등록하자 최종 검증에서 거부. SQL에 저장된 옵션과 메모리 스냅샷이 다를 때도 거부 |
| 4옵션으로 바꾼 그룹 및 잘못된 슬롯 구성 | PASS | 테스트 DB 설정을 바꾼 실제 NPC 시도는 `invalid_drop_options`로 거부. 고정 시드 검증기는 필수 슬롯 누락·빈 후보도 거부 |
| SQL 중간 오류 | PASS | 두 번째 재료 삭제에서 강제로 SQL 오류를 발생시켜 대상 옵션과 첫 번째 재료 삭제까지 롤백 |
| 중복 확정 클릭 | PASS | 같은 확정 메뉴 응답을 연달아 전달했을 때 성공 감사, 재료 및 Zeny 차감 각 1회 |
| COMMIT 직전 Map 프로세스 강제 종료 | PASS | DB로 COMMIT을 전달하기 직전에 테스트 Map을 종료하고 재접속. 모든 자산 및 이전 옵션 유지 |
| COMMIT 응답 유실 | PASS | DB의 성공 응답만 차단한 경우 감사 레코드로 결과를 복구. 새 DB 연결도 차단한 경우 세션 종료 후 재접속에서 확정된 자산만 확인 |
| 접속 종료 및 Map 재시작 후 조회 | PASS | 재접속 및 테스트 Map 재시작 이후 처리 결과와 대상의 모든 속성 보존 |
| 일반 저장의 Zeny 캐시 갱신 | PASS | 재설정 뒤 테스트 명령으로 Zeny를 이전 캐시 값까지 되돌리고 종료했을 때, 새 잔액과 재설정 결과가 함께 유지됨 |
| 기존 드롭과 옵션 추첨 비교 | PASS | 그룹별 50,000쌍, 총 250,000쌍에서 ID·값·파라미터 및 후행 빈 슬롯 일치 |
| 한·영 프로토콜 및 표시명 | PASS | 일반 로그인과 EN 로그인 플래그로 이름, 선택 메뉴, 확정, 결과 문구 검증 |
| 실제 Windows 클라이언트 렌더링, 운영 DB 복제 전환 및 호스트 전원 장애 | 미검증 | 격리 프로토콜 테스트와 트랜잭션/프로세스 장애 주입으로 검증 범위를 한정 |

전체 솔루션 빌드에는 기존 `map-server-generator` 링크 오류가 나타났다. 이 기능의 배포 대상인 Char·Map 서버 프로젝트를 별도로 Release x64로 빌드하고 QA에 사용했다. [Map 빌드](E:/tools/Need/outputs/vicious-mind-map-build-final.log) · [Char 빌드](E:/tools/Need/outputs/vicious-mind-char-build.log)

재현은 PACKETVER 20250604의 로컬 프로토콜 클라이언트, 독립 MariaDB 12.2, 시드용 테스트 캐릭터를 사용했다. 테스트 앱은 루프백 `127.0.0.1`에서만 수신했다. 아래 재현 스크립트는 QA 전용이며, 정해진 경로와 포트의 합성 계정만 사용한다. 빈 테스트 스키마에 `main.sql`, `logs.sql`, 이 기능의 마이그레이션을 적용하고, `fixture.py`로 격리 서버 설정과 계정을 준비한 뒤 테스트 Login·Char 서버를 시작한다. `VM_FIXTURE_MATRIX=1` 환경에서 `commit_fault.py`를 실행하면 정상 경로와 오류 매트릭스, COMMIT 장애 주입을 함께 재현한다. [최종 실행 결과](E:/tools/Need/outputs/vicious-mind-qa/release-tests.out)

- 기본 경로, 대화·선택 및 SQL 전체 행 비교 [integration.py](E:/tools/Need/outputs/vicious-mind-qa/integration.py)
- 거부 경로, 테스트 SQL 트리거, 영문 로그인 및 중복 선택 처리 [failures.py](E:/tools/Need/outputs/vicious-mind-qa/failures.py)
- COMMIT 장애 재현과 테스트 Map 프로세스 재시작 [commit_fault.py](E:/tools/Need/outputs/vicious-mind-qa/commit_fault.py)
- COMMIT 전 강제 종료, 17종 메뉴, 4옵션 설정 거부 [supplemental.py](E:/tools/Need/outputs/vicious-mind-qa/supplemental.py) · [실행 결과](E:/tools/Need/outputs/vicious-mind-qa/supplemental.out)
- 옵션 비교는 `generate_distribution.py`로 기존 `apply`와 재설정 래퍼의 실제 소스 및 그룹 DB를 읽어 C++ 검증기를 만들고 `run_distribution.cmd`로 실행했다. 쌍마다 RNG를 같은 시드로 초기화해 전체 옵션 튜플, 해당 슬롯의 옵션별 허용 범위, 잔여 슬롯 초기화를 비교했다. [분포 검증 결과](E:/tools/Need/outputs/vicious-mind-qa/distribution.out)

정상 감사 로그 예시 (QA 데이터)

```text
receipt=27 result=success zeny=1000000 reason=committed
target=13455/777000001 before=1/44/-2,2/0/0,3/0/0,4/0/0,5/0/0
after=179/0/0,135/14/0,7/9/0,0/0/0,0/0/0
materials=13455/777000002,1400/777000003,2026/777000004
```

`picklog`에서 `type='2'` 재료 3건 및 대상 변경 전후 2건, `zenylog`에서 `type='2', amount=-1000000`을 확인했다. 커밋 직전 강제 종료 시험의 감사 번호 35에는 `prepared/awaiting_commit`과 대상, 재료, 비용, 시도한 옵션이 남았고 테스트 자산은 시험 전과 동일했다.

## 운영 반영과 롤백

1. 최종 비용, NPC 위치, 귀속·보호 재료 정책을 승인받고, 현재 운영 브랜치와 통합 후 같은 격리 테스트를 실행한다. 실운영 DB 엔진, 테이블 사용자 정의 이름, Map·Char 서버의 DB 엔드포인트 일치, `innodb_flush_log_at_trx_commit=1`을 사전 확인한다.
2. 승인된 점검 시간에 Char·Map 서버를 정상 종료하고 대상 테이블 및 운영 로그를 백업한다. `sql-files/need_vicious_mind_reroll.sql`을 운영 스키마에 적용한다. 커스텀 테이블 이름을 사용하면 DDL의 `char`와 `inventory`를 해당 이름으로 치환한다. 엔진 변환 소요 시간과 공간은 운영 DB의 대상 테이블 크기에 따라 달라진다.
3. 동일한 소스 리비전으로 Char·Map 서버를 빌드하여 함께 반영하고 Char를 먼저 시작한다. 내부 패킷이 추가됐으므로 NPC 스크립트 리로드만으로 최초 도입할 수 없다. 반영 후 테스트 캐릭터의 정상·취소·중간 실패 및 감사 이력을 확인한다.
4. 기능을 먼저 내릴 때는 NPC 로드 항목을 제외하고 스크립트를 리로드한다. 코드 롤백은 같은 점검 창에서 이전 Char·Map 바이너리를 함께 배포한다. InnoDB 전환은 유지할 수 있고, 새 감사 테이블과 기존 로그는 보존한다. 엔진까지 원복할 필요가 있는 경우 사전 엔진 상태와 백업을 확인하고 별도 정지 상태에서 수행한다. 이미 성공한 재설정의 결과와 소비 내역은 기능 롤백에서 보존한다.

운영 확인 사항은 **재료 3개와 100만 Zeny**, **라자냐 실내 `172,68`**, **귀속 및 보호 무기의 재료 제외 범위**, **SQL 엔진 변환 일정**이다. 대상 선택을 시작할 때 정상 저장을 요청한다. 이후 재료나 Zeny가 변경돼 확정 시점에 저장본이 다르면 시도가 거부된다. 이때 감사 로그는 `persisted_inventory_differs`와 `persisted_zeny_differs`를 구분한다. 커밋 단계에서 Map 서버는 짧은 동기 SQL을 수행하므로 운영 DB 지연 환경에서의 부하 검증은 별도다. 운영 DB 복제 전환과 실제 Windows KR/EN 클라이언트의 화면 렌더링 검증도 이번 격리 테스트 범위에 포함되지 않았다.
