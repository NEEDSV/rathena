# 내부 전체 공지 검증

웹 소스는 별도 작업 경로에 있다. `web/need-community` 루트를 기준으로 같은 디렉터리에 있는 `web-official-announcements.patch`를 적용하면 공식 공개 폼과 알림 감사 이벤트를 연결할 수 있다.

- 테스트 map-server에 `NEED_GM_ANNOUNCEMENT_TRANSLATION=1`을 지정하고 기존 인게임 Relay의 테스트 인스턴스를 연결한다.
- 서로 다른 언어로 로그인한 시험 클라이언트에서 GM의 `/nb`와 `@kami`를 시험한다. 번역 성공 시 각 클라이언트에 자기 언어로 한 줄이 전송된다. Relay 중지, 한도 도달, 시간 초과 시 원문이 전송된다. 여러 map-server가 연결된 구성에서도 원문을 사용한다.
- 웹 알림용 디렉터리는 로컬에 두고 웹 포털과 분리한다. 웹 DB를 읽는 Exporter와 지정 map-server 한 개만 디렉터리에 접근하도록 한다. 다른 UID를 사용한다면 전용 그룹과 setgid 디렉터리로 파일 그룹을 맞춘다. map-server에는 `NEED_WEB_ANNOUNCEMENT_SPOOL` 환경변수로 경로를 지정한다.
- 아래 명령으로 테스트 DB만 전달한다. 첫 실행은 기준점을 기록한다. 그 후 공식 글을 처음 공개하며 체크박스를 선택하면 알림을 내보낸다.

```sh
python need_web_announcement.py --community-db /path/to/test/community.sqlite --checkpoint /path/to/test/checkpoint.sqlite --spool /path/to/test/spool --interval 5
```

map-server는 알림 파일을 `.sent`로 바꾼 후 보낸다. 이 순서는 재기동 시 재전송을 막는다. 이름 변경 직후에 프로세스가 종료되면 그 건은 전달되지 않을 수 있다. 5분이 지난 알림은 전송하지 않는다. 웹 알림의 제목은 게시글 원문 언어에 표시하고, 다른 언어에는 게시판에 맞는 안내와 같은 게시글 주소를 표시한다.
