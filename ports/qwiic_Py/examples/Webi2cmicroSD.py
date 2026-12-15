#!/usr/bin/env python
# SPDX-FileCopyrightText: 2026 I2C microSD Expansion contributors
# SPDX-License-Identifier: MIT
"""Webi2cmicroSD - a file explorer for the I2C microSD Expansion module.

WARNING: no authentication. Run this only on a network you control, and do not
ship it as-is.

WHAT YOU WILL LEARN
    * how a card directory becomes an HTML page and a JSON answer,
    * how names that live on the card are escaped before a browser sees them,
    * how a file is sent with Content-Length while its bytes are streamed,
    * how a multipart upload is written to the card while it is arriving,
    * how one program serves both a Blinka host and a CircuitPython board.

WHAT YOU NEED
    * the module with a FAT16/FAT32/exFAT-formatted card inserted, and four wires:
      SDA, SCL, GND and power (3.3 V or 5 V - never both),
    * this library: ``pip install .`` on a Qwiic/Blinka host (a Raspberry Pi,
      a desktop) or the driver in ``/lib`` on a CircuitPython board,
    * a network. A CircuitPython board needs the SSID and password at the top
      of this file filled in; a Blinka host is already on one.

WHAT YOU WILL SEE
    One line on the console with the address to open::

        http://192.168.1.42/

    Open it for a file table, an upload box and delete buttons. The routes
    answer curl as well::

        curl -s http://<ip>/api/version
        curl -s "http://<ip>/api/list?DIR=/"
        curl -F dest=/ -F file=@test.txt http://<ip>/upload
        curl -o out.bin "http://<ip>/download?file=/test.txt"

WHY IT IS BUILT THIS WAY
    Pages are streamed a line at a time, so memory does not grow with the
    number of files in a folder; a download carries its real length so the
    browser can show progress; an upload is written to the card as the bytes
    arrive rather than buffered first. The style sheet is part of the program:
    one file to copy, and on a board it lives with the code instead of as a
    second object on the heap.
"""

import gc
import os
import select
import time

# The socket API is the one thing the two runtimes do not share. A CircuitPython
# board has no `socket` module: its radio provides socketpool. A Blinka host is
# a normal Python process, so the standard library is there. Everything below
# this block is the same program on both.
try:
    import socketpool
    import wifi

    _BOARD = True
except ImportError:
    import socket

    _BOARD = False

import qwiic_i2c
import qwiic_sd_expansion_py

# CircuitPython only. On a Blinka host the network is already up and these are
# never read. On a board, settings.toml wins if it sets CIRCUITPY_WIFI_SSID.
SSID = "YOUR_WIFI_SSID"
PASSWORD = "YOUR_WIFI_PASSWORD"

PORT = 80
MAX_ENTRIES = 16  # one page of a listing; list_dir() takes a maximum
SCL_HZ = 400000    # bus clock for the driver this file creates
BUFSZ = 256       # bytes per I2C read, matching the driver's read chunk
STALL_LIMIT = 120  # seconds a read may wait for the card before giving up

# The look of the page. It is sent with every page instead of being fetched, and
# it is one string so there is no second file to deploy.
STYLE = (
    "<style>:root{--bg:#f5f6f8;--fg:#16181d;--mut:#6b7280;--line:#e4e7ec;--card:#fff;--acc:#0f766e;--acc2:#115e59;--bad:#b42318}"
    "*{box-sizing:border-box}"
    "body{margin:0;background:var(--bg);color:var(--fg);font:15px/1.5 system-ui,-apple-system,'Segoe UI',Roboto,sans-serif}"
    ".wrap{max-width:840px;margin:0 auto;padding:22px 16px 48px}"
    "header{display:flex;align-items:baseline;gap:12px;flex-wrap:wrap}"
    "h1{margin:0;font-size:20px;font-weight:650;letter-spacing:-.01em}"
    "h1 span{color:var(--acc)}"
    ".crumb{font:14px ui-monospace,SFMono-Regular,Menlo,monospace;color:var(--mut);word-break:break-all}"
    "nav{display:flex;gap:6px;flex-wrap:wrap;margin:12px 0 16px}"
    "nav a{font-size:13px;text-decoration:none;color:var(--acc);background:var(--card);border:1px solid var(--line);padding:4px 10px;border-radius:999px}"
    "nav a:hover{border-color:var(--acc)}"
    "nav a.up{background:var(--acc);border-color:var(--acc);color:#fff}"
    "nav a.up:hover{background:var(--acc2)}"
    ".info{margin:0 0 16px;font-size:13px;color:var(--mut)}"
    ".info b{color:var(--fg);font-weight:600}"
    "#drop{margin:0 0 20px;padding:14px 16px;border:2px dashed var(--line);border-radius:12px;background:var(--card);font-size:14px;transition:border-color .15s,background .15s}"
    "#drop.over{border-color:var(--acc);background:#f0fdfa}"
    "#drop b{font:13px ui-monospace,Menlo,monospace}"
    "#drop input[type=file]{margin-left:6px;font-size:13px;max-width:100%}"
    "button{font:inherit;font-size:13px;padding:5px 11px;border-radius:8px;border:1px solid var(--line);background:var(--card);color:var(--fg);cursor:pointer}"
    "button:hover{border-color:var(--acc);color:var(--acc)}"
    "button.primary{margin-left:6px;background:var(--acc);border-color:var(--acc);color:#fff;font-weight:600}"
    "button.primary:hover{background:var(--acc2);color:#fff}"
    "button.del{padding:2px 9px;font-size:12px;color:var(--bad);border-color:#f2d7d3}"
    "button.del:hover{background:#fef3f2;border-color:var(--bad)}"
    "table{width:100%;border-collapse:collapse;background:var(--card);border:1px solid var(--line);border-radius:12px;font-size:14px}"
    "th{font-size:11px;letter-spacing:.07em;text-transform:uppercase;color:var(--mut);text-align:left;font-weight:600;padding:9px 12px;background:#fafbfc;border-bottom:1px solid var(--line)}"
    "td{padding:9px 12px;border-bottom:1px solid var(--line)}"
    "th:first-child{width:46px;padding-right:4px}"
    "th:nth-child(2){width:74px;padding-left:4px}"
    "td:first-child{padding-right:4px}"
    "td:nth-child(2){padding-left:4px}"
    "tr:last-child td{border-bottom:0}"
    "tbody tr:hover{background:#fbfcfd}"
    "th:last-child{width:92px;text-align:right}"
    "td.n{text-align:right;font-variant-numeric:tabular-nums;color:var(--mut);white-space:nowrap}"
    "td.c{color:var(--mut);text-align:center}"
    ".tag{display:inline-block;min-width:22px;padding:2px 0;border-radius:6px;font-size:11px;font-weight:700;text-align:center}"
    ".tag.d{background:#e0f2fe;color:#075985}"
    ".tag.f{background:#eef2f6;color:#475569}"
    "a.name{color:var(--fg);text-decoration:none;word-break:break-all}"
    "a.name:hover{color:var(--acc);text-decoration:underline}"
    ".msg{color:var(--mut);text-align:center;font-size:13px;padding:18px}"
    "form.inline{display:inline}"
    "</style>"
)

dev = None  # the module, created in main()

# ---- Escaping --------------------------------------------------------------
# Names and paths come from the card or the query string, so they never reach
# HTML, an attribute, a JavaScript literal or JSON raw. Three encodings, three
# jobs: esc() for text and form values, url() for hrefs and query strings,
# jesc() for JSON. A form value must hold the RAW path - the browser encodes it
# and the server decodes it once, so an encoded value would arrive double-coded.
_HTML = {"&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;"}
_URL_SAFE = frozenset("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"
                      "0123456789-_.~/")
_JSON = {'"': '\\"', "\\": "\\\\", "\n": "\\n", "\r": "\\r", "\t": "\\t",
         "<": "\\u003c", ">": "\\u003e", "&": "\\u0026"}


def esc(text):
    return "".join(_HTML.get(c, c) for c in text)


def url(text):
    out = []
    for c in text:
        if c in _URL_SAFE:
            out.append(c)
        else:
            out.extend("%%%02X" % b for b in c.encode())
    return "".join(out)


def unurl(text):
    out, i = bytearray(), 0
    while i < len(text):
        c = text[i]
        if c == "+":
            out.append(0x20)
            i += 1
        elif c == "%" and i + 3 <= len(text):
            try:
                out.append(int(text[i + 1:i + 3], 16))
                i += 3
            except ValueError:
                out.extend(c.encode())
                i += 1
        else:
            out.extend(c.encode())
            i += 1
    return out.decode("utf-8", "replace")


def jesc(text):
    out = []
    for c in text:
        if c in _JSON:
            out.append(_JSON[c])
        elif ord(c) < 0x20:
            out.append("\\u%04x" % ord(c))
        else:
            out.append(c)
    return "".join(out)


def query(text):
    args = {}
    for pair in (text or "").split("&"):
        if pair:
            key, _, value = pair.partition("=")
            args[unurl(key)] = unurl(value)
    return args


# ---- Paths -----------------------------------------------------------------
MIME = {".html": "text/html; charset=utf-8", ".htm": "text/html; charset=utf-8",
        ".txt": "text/plain; charset=utf-8", ".json": "application/json",
        ".png": "image/png", ".jpg": "image/jpeg", ".jpeg": "image/jpeg"}


def join(directory, name):
    return directory + name if directory.endswith("/") else directory + "/" + name


def parent(path):
    cut = path.rfind("/")
    return "/" if cut <= 0 else path[:cut]


# ---- HTTP ------------------------------------------------------------------
def receive(sock, count):
    """Read up to count bytes, whichever socket API the runtime provides.

    ``recv`` comes first where the runtime has it; the socketpool build on
    this board offers only ``recv_into``, so both paths are handled here.
    """
    reader = getattr(sock, "recv", None)
    if reader is not None:
        return reader(count) or b""
    buf = bytearray(count)
    got = sock.recv_into(buf)
    return bytes(buf[:got])


class Conn(object):
    """An accepted socket, plus whatever has already been read from it."""

    def __init__(self, sock):
        self.sock = sock
        self.buf = b""
        # Bytes the request body still owes, or None when it has no body.
        self.left = None
        # Polled on every send that has to wait: the module closes a read
        # stream that goes unpolled for about six seconds.
        self.keep = None

    def _more(self, count):
        """Read from the socket without asking for bytes the body lacks.

        A body carries its Content-Length, so its end is known. Without that
        bound the read after the last multipart delimiter asks for bytes the
        client is not going to send and sits on the socket until it times out,
        so a file already written to the card comes back as a timeout instead
        of "OK".
        """
        if self.left is not None:
            if self.left <= 0:
                return b""
            count = min(count, self.left)
        data = receive(self.sock, count)
        if self.left is not None:
            self.left -= len(data)
        return data

    def readline(self):
        while b"\r\n" not in self.buf:
            if len(self.buf) > 2048:
                raise ValueError("line too long")
            self.buf += self._more(512)
        line, self.buf = self.buf.split(b"\r\n", 1)
        return line

    def read(self, count):
        while len(self.buf) < count:
            more = self._more(512)
            if not more:  # the client promised more body than it sent
                raise ValueError("body ended early")
            self.buf += more
        data, self.buf = self.buf[:count], self.buf[count:]
        return data

    def read_until(self, marker, limit=2048):
        """Bytes up to and including marker, or everything left at end of stream."""
        while True:
            cut = self.buf.find(marker)
            if cut >= 0:
                data, self.buf = self.buf[:cut], self.buf[cut + len(marker):]
                return data
            if len(self.buf) > limit:
                raise ValueError("line too long")
            more = self._more(512)
            if not more:
                data, self.buf = self.buf, b""
                return data
            self.buf += more

    def copy_until(self, marker, sink):
        """Stream bytes up to marker into sink(data); return how many were copied.

        Only len(marker)-1 bytes are ever held back, so a 100 MB upload costs
        the same memory as a 100 byte one.
        """
        keep = len(marker) - 1
        copied = 0
        while True:
            cut = self.buf.find(marker)
            if cut >= 0:
                if cut:
                    sink(self.buf[:cut])
                    copied += cut
                self.buf = self.buf[cut + len(marker):]
                return copied
            if len(self.buf) > keep:
                emit = self.buf[:-keep]
                sink(emit)
                copied += len(emit)
                self.buf = self.buf[-keep:]
            more = self._more(512)
            if not more:
                if self.buf:
                    sink(self.buf)
                    copied += len(self.buf)
                    self.buf = b""
                return copied
            self.buf += more

    def send(self, data):
        if isinstance(data, str):
            data = data.encode()  # a chunk size counts bytes, not characters
        moved = time.monotonic()
        while data:
            try:
                sent = self.sock.send(data)
            except OSError as error:
                # EAGAIN means the send buffer is full, not that the client is
                # gone: waiting is what stops the tail of a page or a reply
                # from being dropped along with the socket.
                if error.args and error.args[0] in (11, 108):
                    if self.keep is not None:
                        self.keep()
                    if time.monotonic() - moved > 60:
                        raise  # the client stopped reading: free the server
                    time.sleep(0.005)
                    continue
                raise
            if sent <= 0:
                raise EOFError("closed")
            data = data[sent:]
            moved = time.monotonic()

    def close(self):
        """Drop anything still arriving before closing.

        A socket closed with unread request bytes makes the stack send a reset,
        so the browser reports a failed upload even though the file was written
        and the reply had gone out.
        """
        try:
            deadline = time.monotonic() + 0.2
            while time.monotonic() < deadline:
                ready, _, _ = select.select([self.sock], [], [], 0.02)
                if not ready:
                    break
                if not receive(self.sock, 1024):
                    break
        except (OSError, ValueError):
            pass
        try:
            self.sock.close()
        except OSError:
            pass


class Reply(object):
    """Headers once, then body pieces: a fixed length, or chunked for None."""

    def __init__(self, conn, status="200 OK",
                 ctype="text/html; charset=utf-8", length=None,
                 disposition=None):
        self.conn = conn
        self.chunked = length is None
        lines = ["HTTP/1.1 " + status, "Content-Type: " + ctype,
                 "Cache-Control: no-store", "Connection: close",
                 "Transfer-Encoding: chunked" if self.chunked
                 else "Content-Length: %d" % length]
        if disposition:
            lines.append("Content-Disposition: " + disposition)
        conn.send("\r\n".join(lines) + "\r\n\r\n")

    def send(self, data):
        if not data:
            return
        if isinstance(data, str):
            data = data.encode()
        if self.chunked:
            self.conn.send("%x\r\n" % len(data))
            self.conn.send(data)
            self.conn.send("\r\n")
        else:
            self.conn.send(data)

    def end(self):
        if self.chunked:
            self.conn.send("0\r\n\r\n")


def fail(conn, status, message):
    body = message.encode()
    Reply(conn, status, "text/plain; charset=utf-8", len(body)).send(body)


def redirect(conn, where):
    conn.send("HTTP/1.1 303 See Other\r\nLocation: %s\r\nContent-Length: 0\r\n"
              "Connection: close\r\n\r\n" % where)


# ---- Pages -----------------------------------------------------------------
# One generator serves "/" and "/listSDCard?DIR=...": the same table, the same
# form, one set of literals. Every line is sent as soon as it is built.
NAV = ("<a href='/'>home</a><a href='/api/info'>card</a>"
       "<a href='/api/version'>version</a></nav>")

SCRIPT = (
    "<script>const f=document.getElementById('up'),d=document.getElementById('drop');"
    "['dragenter','dragover'].forEach(t=>d.addEventListener(t,e=>{"
    "e.preventDefault();d.classList.add('over')}));"
    "['dragleave','drop'].forEach(t=>d.addEventListener(t,e=>{"
    "e.preventDefault();d.classList.remove('over')}));"
    "d.addEventListener('drop',async e=>{const file=e.dataTransfer.files[0];"
    "if(!file)return;const fd=new FormData(f);fd.delete('file');"
    "fd.append('file',file);const r=await fetch(f.action,{method:'POST',body:fd});"
    "alert(await r.text());});</script>"
)


def page(conn, directory):
    reply = Reply(conn)
    reply.send("<!DOCTYPE html><html lang='en'><head><meta charset='utf-8'>"
               "<meta name='viewport' content='width=device-width,"
               "initial-scale=1'><title>microSD</title>")
    reply.send(STYLE)
    reply.send("</head><body><div class='wrap'><header><h1>micro<span>SD"
               "</span></h1><span class='crumb'>%s</span></header><nav>"
               % esc(directory))
    if directory != "/":
        reply.send("<a class='up' href='/listSDCard?DIR=%s'>&uarr; up</a>"
                   % url(parent(directory)))
    reply.send(NAV)
    if directory == "/":
        banner = dev.version()
        if banner:
            reply.send("<p class='info'>module <b>0x%02X</b> &middot; firmware "
                       "<b>%s</b></p>"
                       % (dev.address, esc(banner.splitlines()[0].strip())))
    shown = esc(directory)
    reply.send("<form id='up' method='POST' action='/upload' "
               "enctype='multipart/form-data'><div id='drop'>Upload to <b>%s</b>"
               " &middot; drag a file here or choose one"
               "<input type='hidden' name='dest' value='%s'>"
               "<input type='file' name='file'>"
               "<button class='primary' type='submit'>Upload</button>"
               "</div></form>" % (shown, shown))
    reply.send("<table><thead><tr><th>Type</th><th>Del</th><th>Name</th>"
               "<th>Size</th></tr></thead><tbody>")
    entries = dev.list_dir(directory, MAX_ENTRIES)
    if not entries:
        reply.send("<tr><td colspan='4' class='msg'>This folder is empty</td></tr>")
    for entry in entries:
        path = join(directory, entry.name)
        name = esc(entry.name)
        if entry.is_dir:
            reply.send("<tr><td><span class='tag d'>D</span></td>"
                       "<td class='c'>&mdash;</td><td>"
                       "<a class='name' href='/listSDCard?DIR=%s'>%s/</a></td>"
                       "<td class='n'>&mdash;</td></tr>" % (url(path), name))
        else:
            # The path appears in two encodings: HTML in the form field, URL in
            # the href. Both fit one line because they are different escapes.
            reply.send("<tr><td><span class='tag f'>F</span></td>"
                       "<td><form class='inline' method='POST' "
                       "action='/deleteFile'><input type='hidden' name='file' "
                       "value='%s'><button class='del' type='submit'>Del"
                       "</button></form></td>"
                       "<td><a class='name' href='/download?file=%s'>%s</a></td>"
                       "<td class='n'>%d</td></tr>"
                       % (esc(path), url(path), name, entry.size))
    if len(entries) == MAX_ENTRIES:
        # list_dir() returning a full page means "possibly truncated", not
        # "exactly full", so the page says so instead of pretending.
        reply.send("<tr><td colspan='4' class='msg'>first %d entries shown "
                   "&middot; raise MAX_ENTRIES for more</td></tr>" % MAX_ENTRIES)
    reply.send("</tbody></table>")
    reply.send(SCRIPT)
    reply.send("</div></body></html>")
    reply.end()


# ---- Files -----------------------------------------------------------------
def reopen(path, offset):
    """Close, open ``path`` again and read up to ``offset``.

    The module can end a read stream before the end of the file, and it
    has no seek, so the only way back is a fresh open walked up to the
    byte already sent. Two tries, then no: the download is no better
    than it was.
    """
    dev.close()
    for _attempt in range(2):
        if not dev.open_read(path):
            return False
        walked = 0
        while walked < offset:
            part = dev.read(min(4096, offset - walked))
            if not part:
                break
            walked += len(part)
        if walked == offset:
            return True
        dev.close()
    return False


def download_name(path):
    """The name the browser saves: the last part of ``path``, without the
    characters that would break a header line."""
    name = path.replace("\\", "/").split("/")[-1]
    keep = []
    for char in name:
        if char >= " " and char != '"' and char != "\\":
            keep.append(char)
    return "".join(keep) or "file"


def file(conn, path, as_download):
    """Send one file: the size is known, the bytes are streamed."""
    ok, size = dev.file_size_checked(path)
    if not ok or not dev.open_read(path):
        fail(conn, "500 Internal Server Error", "open failed")
        return
    # A blocking send waits inside the stack while the client's window is
    # shut, and the module closes a read stream that goes unpolled for about
    # six seconds: a stalled client used to end the file mid-way. The body
    # goes out non-blocking and every wait polls the module instead.
    conn.sock.settimeout(0)
    conn.keep = dev.read_status
    reply = Reply(conn, "200 OK",
                  "application/octet-stream" if as_download
                  else MIME.get(path[path.rfind("."):].lower(),
                                "application/octet-stream"), size,
                  "attachment; filename=\"%s\"" % download_name(path)
                  if as_download else None)
    sent, tries, stalled = 0, 0, time.monotonic()
    try:
        while sent < size:
            data = dev.read(min(BUFSZ, size - sent))
            if not data:
                if dev.last_error == qwiic_sd_expansion_py.MicroSDExpError.TIMEOUT:
                    # The read's wait expired; the module never said the
                    # stream was finished, so it is still open and the bytes
                    # are still there. Keep reading the same stream: closing
                    # and reopening here threw a live stream away, re-walked
                    # the file from byte zero, and when that walk failed too
                    # the body was cut short after Content-Length had already
                    # been promised.
                    if time.monotonic() - stalled > STALL_LIMIT:
                        break
                    continue
                tries += 1  # the stream really ended: pick it up and go on
                if tries > 3 or not reopen(path, sent):
                    break
                continue
            reply.send(data)
            sent += len(data)
            tries = 0  # bytes moved, so any later end is a new event
            stalled = time.monotonic()
    finally:
        dev.close()


# ---- Upload ----------------------------------------------------------------
def boundary(headers):
    for piece in headers.get("content-type", "").split(";"):
        piece = piece.strip()
        if piece.startswith("boundary="):
            return piece[len("boundary="):].strip('"')
    return ""


def disposition(block):
    """(field name, filename or None) from one part's header block."""
    name = filename = None
    for line in block.decode("utf-8", "replace").split("\r\n"):
        if not line.lower().startswith("content-disposition"):
            continue
        for item in line.split(";"):
            item = item.strip()
            low = item.lower()
            if low.startswith("name="):
                name = item[len("name="):].strip('"')
            elif low.startswith("filename="):
                filename = item[len("filename="):].strip('"')
    return name, filename


def upload(conn, headers):
    marker = b"--" + boundary(headers).encode()
    if len(marker) < 4:
        fail(conn, "400 Bad Request", "not a multipart upload")
        return
    if conn.read_until(b"\r\n") != marker:  # the preamble before part one
        fail(conn, "400 Bad Request", "bad multipart start")
        return
    delimiter = b"\r\n" + marker
    # "dest" arrives before the file part because the form puts the hidden
    # field first, so the target is known by the time the bytes start.
    dest, written, problem = "/", 0, ""
    while True:
        block = conn.read_until(b"\r\n\r\n", 2048)
        if not block:
            break
        name, filename = disposition(block)
        if filename is None:
            if name == "dest":
                dest = conn.read_until(delimiter, 4096).decode("utf-8", "replace")
            else:
                conn.copy_until(delimiter, lambda data: None)
        else:
            base = filename.replace("\\", "/").split("/")[-1].strip() or "u.bin"
            target = join(dest if dest.startswith("/") else "/", base)
            if not dev.open_write(target):
                problem = "could not create " + target
                conn.copy_until(delimiter, lambda data: None)
            else:
                accepted = [0]

                def store(data):
                    got = dev.write(data)
                    accepted[0] += len(data) if got is None else got

                try:
                    offered = conn.copy_until(delimiter, store)
                finally:
                    closed = dev.close()
                written = accepted[0]
                if written != offered:  # a short write truncates the file
                    problem = "short write %d of %d" % (written, offered)
                elif not closed:
                    problem = "close failed for " + target
        # After the delimiter comes "\r\n" for another part, "--" for the end.
        tail = conn.read_until(b"\r\n")
        if tail.startswith(b"--"):
            break
    if problem:
        fail(conn, "500 Internal Server Error", problem)
        return
    message = ("OK %d" % written).encode()
    Reply(conn, "200 OK", "text/plain; charset=utf-8",
          len(message)).send(message)


# ---- JSON ------------------------------------------------------------------
def jsend(conn, body):
    data = body.encode()
    Reply(conn, "200 OK", "application/json", len(data)).send(data)


def api(conn, path, args):
    if path == "/api/version":
        banner = dev.version()
        jsend(conn, '{"version":"%s"}' % jesc(banner.splitlines()[0].strip())
              if banner else '{"error":"no-module"}')
    elif path == "/api/info":
        info = dev.card_info()
        if info is None:
            jsend(conn, '{"error":"no-module"}')
        else:
            free = info.free_bytes
            jsend(conn, '{"mounted":%d,"fatType":%d,"cardType":%d,'
                        '"sectorCount":%d,"freeClusters":%d,"clusterCount":%d,'
                        '"sckHz":%d,"freeBytes":%s,"totalBytes":%d}'
                  % (info.mounted, info.fat_type, info.card_type,
                     info.sector_count, info.free_clusters, info.cluster_count,
                     info.sck_hz, "null" if free is None else free,
                     info.sector_count * 512))
    else:
        directory = args.get("DIR", "/") or "/"
        entries = dev.list_dir(directory, MAX_ENTRIES)
        reply = Reply(conn, "200 OK", "application/json")
        reply.send('{"dir":"%s","count":%d,"truncated":%s,"entries":['
                   % (jesc(directory), len(entries),
                      "true" if len(entries) == MAX_ENTRIES else "false"))
        for index, entry in enumerate(entries):
            reply.send('%s{"isDir":%s,"name":"%s","size":%d}'
                       % ("" if index == 0 else ",",
                          "true" if entry.is_dir else "false",
                          jesc(entry.name), entry.size))
        reply.send("]}")
        reply.end()


# ---- Routing ---------------------------------------------------------------
def handle(conn):
    """Serve one request."""
    request = conn.readline().decode("ascii", "replace").split(" ")
    if len(request) < 2:
        raise ValueError("bad request line")
    method, target = request[0], request[1]
    args = {}
    if "?" in target:
        target, search = target.split("?", 1)
        args = query(search)
    path = unurl(target)
    headers = {}
    while True:
        header = conn.readline()
        if not header:
            break
        key, _, value = header.decode("utf-8", "replace").partition(":")
        headers[key.strip().lower()] = value.strip()
    length = int(headers.get("content-length") or 0)
    if "content-length" in headers:  # the body ends here, so no read runs past
        conn.left = max(length - len(conn.buf), 0)
        # The module can hold the card for seconds (a close flush, an open
        # retry) while the client's send window is shut, so a body waits far
        # longer than a header read: the 10 s set on accept cut a 512 KiB
        # upload off mid-file.
        try:
            conn.sock.settimeout(30.0)
        except (OSError, AttributeError):
            pass

    if path in ("", "/"):
        page(conn, "/")
    elif path == "/listSDCard":
        page(conn, args.get("DIR", "/") or "/")
    elif path == "/download":
        wanted = args.get("file", "")
        if not wanted:
            fail(conn, "400 Bad Request", "Missing file")
        elif not dev.exists(wanted):
            fail(conn, "404 Not Found", "Not found")
        else:
            file(conn, wanted, True)
    elif path in ("/upload", "/deleteFile", "/action/mkdir", "/action/rmdir"):
        if method != "POST":
            fail(conn, "405 Method Not Allowed", "Method Not Allowed")
        elif path == "/upload":
            upload(conn, headers)
        else:
            body = query(conn.read(length).decode("utf-8", "replace")
                         if length > 0 else "")
            key = "file" if path == "/deleteFile" else "dir"
            wanted = body.get(key, "")
            if not wanted:
                fail(conn, "400 Bad Request", "Missing " + key)
            elif path == "/deleteFile":
                if dev.remove(wanted):
                    redirect(conn, "/listSDCard?DIR=" + url(parent(wanted)))
                else:
                    fail(conn, "500 Internal Server Error", "Failed")
            else:
                done = (dev.mkdir(wanted) if path == "/action/mkdir"
                        else dev.rmdir(wanted))
                if not done:
                    fail(conn, "500 Internal Server Error", "Failed")
                else:
                    redirect(conn, "/listSDCard?DIR=" + url(
                        wanted if path == "/action/mkdir" else parent(wanted)))
    elif path in ("/api/version", "/api/info", "/api/list"):
        api(conn, path, args)
    elif dev.exists(path):
        file(conn, path, False)  # a plain /NOTE.TXT request
    else:
        fail(conn, "404 Not Found", "Not found: " + path)


def note(text):
    """Write a startup line to the console without letting it stop the board.

    A board with no terminal attached, or one whose console buffer is full,
    can refuse a write to the USB serial link. At startup the console is the
    only channel there is, so the refusal is dropped instead of ending the
    program before the server exists.
    """
    try:
        print(text, flush=True)
    except OSError:
        pass


# ---- Startup ---------------------------------------------------------------
def host_address():
    """The address another device on the network uses to reach this server.

    A UDP connect sends no packet: it only asks the stack which local address
    would carry traffic outward, and that is the address a phone or a second
    computer opens. On a host with no route, loopback is all that is left.
    """
    probe = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        probe.connect(("192.0.2.1", 9))  # TEST-NET-1: never routed
        return probe.getsockname()[0]
    except OSError:
        return "127.0.0.1"
    finally:
        probe.close()


def join_network():
    """Bring the network up and return the address to print."""
    if not _BOARD:
        address = host_address()
        return ("http://%s/" % address if PORT == 80
                else "http://%s:%d/" % (address, PORT))
    ssid = os.getenv("CIRCUITPY_WIFI_SSID") or SSID
    password = os.getenv("CIRCUITPY_WIFI_PASSWORD") or PASSWORD
    if "YOUR_WIFI" in ssid or not password:
        raise SystemExit("Fill in SSID and PASSWORD at the top of this file.")
    note("Wi-Fi: joining " + ssid)
    wifi.radio.connect(ssid, password, timeout=25)
    return "http://%s/" % wifi.radio.ipv4_address


def open_server(port):
    """A listening socket, from the radio on a board or from the stdlib."""
    if _BOARD:
        pool = socketpool.SocketPool(wifi.radio)
        server = pool.socket(pool.AF_INET, pool.SOCK_STREAM)
        server.setsockopt(pool.SOL_SOCKET, pool.SO_REUSEADDR, 1)
    else:
        server = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    server.bind(("0.0.0.0", port))
    server.listen(2)
    server.settimeout(1.0)
    return server


def open_module():
    """The module on a bus built at SCL_HZ.

    qwiic_i2c builds the bus itself and defaults to 100 kHz, while this
    library's default label says 400 kHz. The label is what timeout scaling
    reads, so it has to describe the wire: the driver is asked for SCL_HZ,
    and where the firmware lets the bus report its clock the label is taken
    from the bus instead. CircuitPython 10 no longer exposes it, so there the
    label is the rate the driver was asked to build.
    """
    try:
        driver = qwiic_i2c.getI2CDriver(freq=SCL_HZ)
    except TypeError:
        driver = None  # a backend that takes no clock keeps its own rate
    if driver is None:
        return qwiic_sd_expansion_py.QwiicSDExpansion()
    bus = getattr(driver, "_i2cbus", None)
    hz = getattr(bus, "frequency", SCL_HZ) or SCL_HZ
    return qwiic_sd_expansion_py.QwiicSDExpansion(i2c_driver=driver, scl_hz=hz)


def main():
    global dev
    gc.collect()  # the compiler leaves garbage the driver cannot use
    dev = open_module()
    if not dev.begin():
        raise SystemExit("module not found @0x6E - check wiring and power")
    note(join_network())
    server = open_server(PORT)
    while True:
        try:
            accepted = server.accept()
        except OSError:
            continue  # nobody connected in that second
        conn = Conn(accepted[0] if isinstance(accepted, tuple) else accepted)
        try:
            conn.sock.settimeout(10.0)  # a stalled client cannot wedge the loop
        except (OSError, AttributeError):
            pass
        try:
            handle(conn)
        except EOFError:
            pass  # the browser went away mid-request
        except (ValueError, OSError) as error:
            try:
                fail(conn, "400 Bad Request", str(error))
            except Exception:
                pass
        finally:
            conn.close()
            gc.collect()


main()
