# NEED 일일 퀘스트 연결 계정 제한 + 축복 계정 귀속 구현 보고 (2026-11-30)

브랜치: `feature/need-dq-link-guard` (기준 `need-server` fc44b3cdc)
배경: 2026-11-29 IP를 바꿔 가며 여러 계정으로 일일 퀘스트 보상을 받아 대장장이의 축복을 한 계정에 모은 사건 (107개 계정 차단).

## 1. 연결 계정 하루 1회

- 최근 14일 `loginlog`에서 같은 IP로 30분 안에 접속한 적이 있는 두 계정을 연결 계정으로 본다.
- 연결 계정 중 하나가 오늘 보상을 받았으면(status 0, 1) 나머지는 받을 수 없다. 결과 코드 `-15`.
- 받는 순간의 IP와 상관없다. 기존 IP 규칙(-10)은 그대로 남는다.
- GM 가족 승인 계정은 IP 규칙과 같이 예외다. 잘못 묶인 사람은 가족 승인으로 푼다.
- 막힌 시도는 `need_dq_link_block`에 남는다 (계정, 캐릭터, 구간, 수령 IP, 연결 계정, 겹친 IP).
- 조회가 실패하면 막지 않고 IP 규칙만 적용한다 (맵서버 경고 로그).
- 설정: `conf/battle/need_daily_quest.conf`
  - `need_daily_quest_link_guard: yes` (끄기: no, 또는 `setbattleflag`)
  - `need_daily_quest_link_minutes: 30`
  - `need_daily_quest_link_days: 14`

조회 비용: 라이브 데이터(loginlog 5만 행)에서 계정당 약 5ms. 처음 쓴 쿼리는 옵티마이저가 loginlog 전체를 정렬해 0.42초가 걸려서 `STRAIGHT_JOIN`으로 순서를 고정했다.

라이브 11-22~11-29 수령 기록 시뮬레이션 (30분, 14일):
- 차단된 악용 계정 수령 387건 중 339건이 걸림
- 그 밖에 걸린 20개 계정 대부분은 servilleta, bafofox 계열로, 1분 간격으로 VPN IP를 바꿔 가며 받은 같은 유형
- cacaiii, anon, gabrielno1 등 몇 개는 정상일 수 있음. 가족 승인으로 풀 수 있음

## 2. 증표로 교환한 축복은 계정 귀속

- `L_TokenTrade`: `getitem 6635` 대신 `getitembound 6635,1,BOUND_ACCOUNT`.
- 개인 창고는 되고, 거래, 길드 창고, 노점, 메일은 안 된다 (rAthena 기본 귀속 규칙).
- 귀속 축복은 일반 축복과 다른 칸에 쌓이므로, 지급이 실제로 됐는지 `countitem`으로 확인한 뒤에 증표를 지운다 (칸이 없으면 증표가 그대로 남음).
- 이미 지급된 축복과 할로윈, 환생 상점 등 다른 경로의 축복은 그대로 거래 가능.

제련 UI와 개조(`clif.cpp`)는 첫 번째 칸만 보고 축복을 찾았다. 귀속과 일반 축복을 같이 가진 사람은 합계가 충분해도 실패할 수 있어서, 여러 칸을 합쳐 쓰도록 바꿨다 (귀속 먼저 소모). NPC 제련(hd_refiner)은 `countitem/delitem`이라 원래 합쳐서 처리된다.

## 변경 파일

| 파일 | 내용 |
|---|---|
| src/map/need_daily_quest.cpp/.hpp | `need_dq_linked_claimant`, 수령 흐름에 연결 계정 검사, 검토 기록, `NEED_DQ_CLAIM_LINKED` |
| src/map/battle.cpp/.hpp | 설정 3개 |
| src/map/clif.cpp | `need_collect_stacks`, 제련 UI 축복과 개조 재료를 여러 칸 합산 |
| src/map/need_daily_quest_test.inc | 셀프테스트 LG-1~7 |
| npc/NEED/need_daily_quest.txt | -15 안내, 귀속 축복 교환 (CP949, CRLF 유지) |
| conf/battle/need_daily_quest.conf | 설정 기본값 |
| sql-files/need_daily_quest.sql, sql-files/upgrades/need_dq_link_guard_20261130.sql | `need_dq_link_block` |

## 실행한 테스트

- NEED_DQ_TEST 빌드 셀프테스트 (로컬 DB): 179개 전부 PASS (새 LG-1~7, 기존 CL-1~10 포함). 테스트 데이터 정리 확인.
- 일반 map-server Debug 빌드 성공. 맵서버를 띄워 NPC 스크립트 로딩 오류 없음 확인 (캐릭터 서버 미기동이라 접속 오류만 있음).
- 라이브 DB 읽기 전용: 판정 쿼리 결과와 실행 시간 확인.
- 솔루션 전체 빌드 시 map-server-generator 링크 오류는 기존 문제 (그 프로젝트에 NEED 소스 미등록), 이번 변경과 무관.

## 미실행

- 클라이언트로 실제 게임 안 확인: 증표 교환 후 귀속 표시, 길드 창고 거부, 귀속과 일반 축복을 섞은 제련 UI 제련, 개조. 배포 전 테스트 서버나 GM 계정으로 확인 필요.

## 배포 절차 (승인 후)

1. `need-server`에 병합 후 서버에서 pull, map-server 빌드
2. DB: `sql-files/upgrades/need_dq_link_guard_20261130.sql` 적용 (테이블 추가만, 두 번 실행해도 안전)
3. map-server 재시작 (C++ 변경이라 `@reloadscript`로는 안 됨)
4. 확인: 맵서버 로그 `linked account ... already claimed`, `SELECT * FROM need_dq_link_block ORDER BY id DESC LIMIT 20;`

## 되돌리기

- 연결 계정 검사만 끄기: `need_daily_quest_link_guard: no` (또는 GM `setbattleflag`) - 재시작 없이 가능
- 축복 귀속 되돌리기: 스크립트를 `getitem 6635, 1;`로 바꾸고 `@reloadscript`
- 테이블: `DROP TABLE need_dq_link_block;` (검토 기록만 사라짐)
