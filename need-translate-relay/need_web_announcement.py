#!/usr/bin/env python3
"""Export opted-in official publications to the private map-server announcement spool."""
import argparse
from contextlib import closing
import os
from pathlib import Path
import re
import sqlite3
import tempfile
import time

BOARD_NAMES = {
    "announcements": ("공지사항", "announcement"),
    "updates": ("업데이트", "update"),
    "guides": ("이벤트", "event"),
    "events": ("이벤트", "event"),
}
POST_LINK = "needro.win/post/"
MAX_AGE = 300


def labels(board, source, title, identifier):
    ko, en = BOARD_NAMES[board]
    title = re.sub(r"\^[a-fA-F0-9]{6}", "", title)
    title = "".join(c if c.isprintable() else " " for c in title)
    title = " ".join(title.split())
    title = title.encode("cp949", "replace")[:130].decode("cp949", "ignore")
    href = POST_LINK + identifier
    korean = f"[홈페이지 {ko}] {title if source == 'ko' and title else '새 게시글이 올라왔습니다.'} {href}"
    english = f"[Website {en.title()}] {title if source == 'en' and title else 'New ' + en + ' published.'} {href}"
    return (korean + "\n" + english + "\n").encode("cp949")


def queue(spool, identifier, stamp, body):
    pending = spool / f"{identifier}.pending"
    if pending.exists() or pending.with_suffix(".sent").exists():
        return
    fd, name = tempfile.mkstemp(prefix=".announcement-", dir=spool)
    temporary = Path(name)
    try:
        with os.fdopen(fd, "wb") as file:
            file.write(body)
            file.flush()
            os.fsync(file.fileno())
        os.chmod(temporary, 0o640)
        os.utime(temporary, (stamp, stamp))
        try:
            os.link(temporary, pending)
        except FileExistsError:
            pass
    finally:
        temporary.unlink(missing_ok=True)


def export(source, state, spool, *, now=None):
    stamp = int(time.time()) if now is None else now
    with closing(sqlite3.connect(source.resolve().as_uri() + "?mode=ro", uri=True, timeout=4)) as web, \
            closing(sqlite3.connect(state, timeout=4)) as checkpoint:
        checkpoint.execute("CREATE TABLE IF NOT EXISTS cursor (id INTEGER PRIMARY KEY CHECK(id=1), last INTEGER NOT NULL)")
        with checkpoint:
            checkpoint.execute("BEGIN IMMEDIATE")
            cursor = checkpoint.execute("SELECT last FROM cursor WHERE id=1").fetchone()
            if cursor is None:
                last = web.execute("SELECT COALESCE(MAX(id),0) FROM audit").fetchone()[0]
                checkpoint.execute("INSERT INTO cursor VALUES(1,?)", (last,))
                return 0

            events = web.execute("""
                SELECT a.id,a.time,p.id,p.board,p.lang,p.title
                FROM audit a
                LEFT JOIN posts p ON p.id=substr(a.target,1,32) AND a.target=p.id||':'||p.revision
                    AND p.hidden=0 AND p.state='published'
                WHERE a.id>? AND a.action='post.notify_game'
                ORDER BY a.id LIMIT 25
            """, (cursor[0],)).fetchall()
            count = 0
            for event_id, event_time, identifier, board, locale, title in events:
                if (stamp - MAX_AGE <= event_time <= stamp and board in BOARD_NAMES
                        and re.fullmatch(r"[a-f0-9]{32}", identifier or "")
                        and web.execute("""SELECT 1 FROM posts p
                            JOIN community_boards b ON b.id=p.board AND b.active=1 AND b.official=1
                            JOIN member_boards v ON v.id=b.id
                            JOIN official_post_publications q ON q.post_id=p.id AND q.revision=p.revision
                            LEFT JOIN board_policies bp ON bp.board=p.board
                            WHERE p.id=? AND p.hidden=0 AND p.state='published'
                              AND coalesce(bp.archived,0)=0 AND NOT EXISTS (SELECT 1 FROM official_post_withdrawals w
                                WHERE w.post_id=p.id AND w.revision=p.revision)
                              AND EXISTS (SELECT 1 FROM audit a WHERE a.id=? AND a.target=p.id||':'||p.revision)
                            """, (identifier, event_id)).fetchone()):
                    queue(spool, identifier, event_time, labels(board, locale, title, identifier))
                    count += 1
                checkpoint.execute("UPDATE cursor SET last=? WHERE id=1", (event_id,))
            return count


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--community-db", type=Path, required=True)
    parser.add_argument("--checkpoint", type=Path, required=True)
    parser.add_argument("--spool", type=Path, required=True)
    parser.add_argument("--interval", type=int, choices=range(1,61), metavar="SECONDS",
                        help="Run continuously at the specified interval; default is one pass")
    args = parser.parse_args()
    if not args.spool.is_dir():
        parser.error("Provision the private announcement spool before exporting")
    while True:
        export(args.community_db, args.checkpoint, args.spool)
        if not args.interval:
            break
        time.sleep(args.interval)


if __name__ == "__main__":
    main()
