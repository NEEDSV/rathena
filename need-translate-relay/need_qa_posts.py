#!/usr/bin/env python3
"""Export the public official website posts to one JSON file for the @ask bot (nct_qa.py).

The website database also holds member data, so the relay never opens it: this small job reads it
read-only and writes only id, board, title, date and text of posts every member can already read
(same visibility rule as need_web_announcement.py). Drafts, hidden or withdrawn posts, player
boards, author names and comments are never exported.

Some posts keep only a summary in the database and the full page as HTML in staff-html-previews.
The text of that page is used when it has any; a page drawn by JavaScript has none, and the
summary stays.

    python need_qa_posts.py --community-db community.sqlite --previews staff-html-previews --out qa_posts.json
"""
import argparse
from contextlib import closing
from datetime import datetime, timedelta, timezone
from html import unescape
from html.parser import HTMLParser
import json
import os
from pathlib import Path
import re
import sqlite3
import sys
import tempfile
import time

KST = timezone(timedelta(hours=9))
POST_ID = re.compile(r"[a-f0-9]{32}")
# board -> (newest posts kept, maximum age in days or None). Old patch notes describe old states.
BOARDS = {"guides": (30, None), "announcements": (10, 90), "updates": (4, 90)}
MAX_POST_CHARS = 12000
MIN_PAGE_CHARS = 200			# less text than this: the page is drawn by a script
SUMMARY_NOTE = "(여기에는 요약만 있습니다. 자세한 내용은 이 글에서 볼 수 있습니다.)"
CUT_NOTE = "(글이 길어 뒷부분은 싣지 못했습니다. 나머지는 이 글에서 볼 수 있습니다.)"

QUERY = """
    SELECT p.id,p.title,p.body,p.updated FROM posts p
    JOIN community_boards b ON b.id=p.board AND b.active=1 AND b.official=1
    JOIN member_boards v ON v.id=b.id
    JOIN official_post_publications q ON q.post_id=p.id AND q.revision=p.revision
    LEFT JOIN board_policies bp ON bp.board=p.board
    WHERE p.board=? AND p.lang=? AND p.state='published' AND p.hidden=0 AND p.updated>=?
      AND coalesce(bp.hidden,0)=0 AND coalesce(bp.archived,0)=0 AND coalesce(bp.reading,'members')='members'
      AND NOT EXISTS (SELECT 1 FROM official_post_withdrawals w WHERE w.post_id=p.id AND w.revision=p.revision)
    ORDER BY p.updated DESC,p.id LIMIT ?"""

SKIP = {"script", "style", "svg", "noscript", "template", "button", "head"}
VOID = {"area", "base", "br", "col", "embed", "hr", "img", "input", "link", "meta", "source", "track", "wbr"}
BLOCK = {"address", "article", "aside", "blockquote", "dd", "div", "dl", "dt", "figcaption", "figure", "footer",
         "h1", "h2", "h3", "h4", "h5", "h6", "header", "li", "main", "ol", "p", "section", "table", "tr", "ul", "br", "hr"}


class Page(HTMLParser):
    """Text of a page. In a page with one part per language only the wanted part is kept."""

    def __init__(self, lang):
        super().__init__(convert_charrefs=True)
        self.lang = lang
        self.stack = []			# (tag, skipped, language)
        self.all, self.wanted = [], []

    def _put(self, text):
        language = self.stack[-1][2] if self.stack else None
        self.all.append(text)
        if language == self.lang:
            self.wanted.append(text)

    def handle_starttag(self, tag, attrs):
        skipped, language = self.stack[-1][1:] if self.stack else (False, None)
        if tag in BLOCK:
            self._put("\n")
        if tag in VOID:
            return
        # <html lang> is the page default, not a language part
        if tag not in ("html", "body"):
            language = (dict(attrs).get("lang") or language or "").lower()[:2] or None
        self.stack.append((tag, skipped or tag in SKIP, language))

    def handle_startendtag(self, tag, attrs):
        if tag in BLOCK:
            self._put("\n")

    def handle_endtag(self, tag):
        if tag in ("td", "th"):
            self._put(" | ")
        elif tag == "span":		# label and value next to each other, separated by the style sheet only
            self._put(" ")
        elif tag in BLOCK:
            self._put("\n")
        for i in range(len(self.stack) - 1, -1, -1):
            if self.stack[i][0] == tag:		# unclosed inner tags end with their parent
                del self.stack[i:]
                break

    def handle_data(self, data):
        if not (self.stack and self.stack[-1][1]):
            self._put(re.sub(r"\s+", " ", data))

    def text(self):
        return tidy("".join(self.wanted if "".join(self.wanted).strip() else self.all))


def tidy(text):
    """No angle brackets (they delimit the prompt sections), no control characters, no blank runs."""
    text = "".join(c if c == "\n" or c.isprintable() else " " for c in text.replace("\r", "\n"))
    text = text.replace("<", "(").replace(">", ")")
    lines = (re.sub(r"[ \t]+", " ", line).strip(" |") for line in text.split("\n"))
    return "\n".join(line for line in lines if line)


def page_text(html, lang):
    page = Page(lang)
    page.feed(html)
    page.close()
    return page.text()


def body_text(body):
    """Database body: Markdown, sometimes with HTML."""
    body = re.sub(r"!\[[^\]]*\]\([^)]*\)", "", body)		# images
    body = re.sub(r"\[([^\]]+)\]\([^)]*\)", r"\1", body)		# links: the words, not the address
    body = re.sub(r"<br\s*/?>|</(?:p|div|li|tr|h[1-6])>", "\n", body, flags=re.I)
    body = unescape(re.sub(r"</?[a-zA-Z][^<>]*>", "", body))
    return tidy(body.replace("**", "").replace("__", ""))


def post_text(identifier, body, previews, lang, max_chars, warn):
    text = body_text(body)
    path = previews / (identifier + ".published.html") if previews else None
    try:
        page = page_text(path.read_text(encoding="utf-8"), lang) if path and path.is_file() else None
    except (OSError, UnicodeDecodeError) as e:
        warn("%s: page cannot be read (%s), summary used" % (identifier, type(e).__name__))
        page = ""
    if page is not None:
        if len(page) >= MIN_PAGE_CHARS:
            text = page
        else:
            warn("%s: the page has no readable text, summary used" % identifier)
            text = (text + "\n" + SUMMARY_NOTE).strip()
    if len(text) > max_chars:
        warn("%s: %d characters, cut to %d" % (identifier, len(text), max_chars))
        text = text[:max_chars].rsplit("\n", 1)[0] + "\n" + CUT_NOTE
    return text


def collect(db, previews, lang="ko", *, now=None, max_chars=MAX_POST_CHARS, warn=lambda message: None):
    stamp = int(time.time()) if now is None else now
    posts = []
    with closing(sqlite3.connect(db.resolve().as_uri() + "?mode=ro", uri=True, timeout=4)) as web:
        for board, (limit, days) in BOARDS.items():
            since = stamp - days * 86400 if days else 0
            for identifier, title, body, updated in web.execute(QUERY, (board, lang, since, limit)):
                if not POST_ID.fullmatch(identifier):
                    continue
                text = post_text(identifier, body, previews, lang, max_chars, warn)
                if text:
                    posts.append({"id": identifier, "board": board, "title": " ".join(tidy(title).split()),
                                  "date": datetime.fromtimestamp(updated, KST).strftime("%Y-%m-%d"), "text": text})
    return {"generated": stamp, "posts": posts}


def write(out, data):
    """Whole file or nothing: the relay may read at any moment."""
    fd, name = tempfile.mkstemp(prefix=".qa-posts-", dir=out.parent)
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as f:
            json.dump(data, f, ensure_ascii=False, indent=1)
            f.flush()
            os.fsync(f.fileno())
        os.chmod(name, 0o640)
        os.replace(name, out)
    except BaseException:
        Path(name).unlink(missing_ok=True)
        raise


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--community-db", type=Path, required=True)
    ap.add_argument("--previews", type=Path, help="staff-html-previews folder of the website")
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--lang", choices=("ko", "en"), default="ko", help="post language; the bot translates when it answers")
    ap.add_argument("--interval", type=int, help="run again every N seconds (60 or more); default is one pass")
    args = ap.parse_args()
    if args.interval is not None and args.interval < 60:
        ap.error("--interval must be 60 or more")
    seen = set()

    def warn(message):
        if message not in seen:		# once per run, not every interval
            seen.add(message)
            print("warning:", message, file=sys.stderr, flush=True)

    last = None
    while True:
        try:
            data = collect(args.community_db, args.previews, args.lang, warn=warn)
            write(args.out, data)
            if data["posts"] != last:
                last = data["posts"]
                print("%d posts, %d characters" % (len(last), sum(len(p["text"]) for p in last)), flush=True)
        except (sqlite3.Error, OSError) as e:
            # the old file stays; the relay stops using it when it gets too old
            print("error: %s: %s" % (type(e).__name__, e), file=sys.stderr, flush=True)
            if not args.interval:
                return 1
        if not args.interval:
            return 0
        time.sleep(args.interval)


if __name__ == "__main__":
    sys.exit(main())
