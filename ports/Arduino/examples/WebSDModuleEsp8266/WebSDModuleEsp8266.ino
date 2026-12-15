/* ============================================================================
   WebSDModuleEsp8266 — a file explorer web server on an ESP-01S
   ============================================================================

   WARNING: no authentication. Run this only on a network you control, and do
   not ship it as-is.

   WHAT YOU WILL LEARN
     * why this explorer streams every page instead of building it in RAM,
     * how a directory listing becomes HTML and JSON from fixed buffers,
     * how names that live on the card are escaped before a browser sees them,
     * how one file moves from the card to the browser 128 bytes at a time,
     * why bulk uploads slow the bus down and idle commands speed it up.

   WHAT YOU NEED
     * an ESP-01S (ESP8266, 1 MB flash) or any ESP8266 board,
     * the I2C microSD Expansion module with a formatted microSD card
       (FAT16, FAT32 or exFAT),
     * SDA on GPIO0, SCL on GPIO2, plus GND and 3.3 V (one rail only),
     * your Wi-Fi SSID and password filled in below, in your own copy.

   WHAT YOU WILL SEE (115200 baud, Serial Monitor)
       --- WebSDModuleEsp8266 start ---
       microSD version: v1.2.0
       WiFi connecting........
       WiFi connected IP: 192.168.1.42
       HTTP server started @ http://192.168.1.42/

     Open that address and you get a file table, an upload form and the /api/*
     routes. curl proves every route without a browser:
       curl -s http://<ip>/api/version
       curl -s http://<ip>/api/info
       curl -s "http://<ip>/api/list?DIR=/"
       curl -F file=@test.txt http://<ip>/upload
       curl -o out.bin "http://<ip>/download?file=/test.txt"
       curl -s -X POST -d "file=/test.txt" http://<ip>/deleteFile

   WHY EVERY PAGE IS STREAMED
     After Wi-Fi an ESP-01S has roughly 40 KB of usable DRAM, and a listing is
     built from card data the browser has not asked for yet. Holding a page in
     RAM would make memory grow with the number of files, so a large folder
     would not fit at all. Instead every generated line is formatted into one
     fixed buffer, handed to the socket and dropped. Memory is the same for a
     folder with one file as for a folder with a thousand. A download is the
     same idea with one extra fact: its size is known, so it is sent as
     Content-Length and the browser can show real progress while the bytes
     follow 128 at a time.

   WHAT THE FIXED STORAGE COSTS (about 2.3 KB of DRAM, all decided at compile)
       16 DirEntry slots     1152 B    one listing page (72 B per entry)
       four escape buffers   1040 B    two HTML, one URL, one JSON value
       download buffer        128 B    one module drain per HTTP chunk
     None of it is heap: no String, no malloc, no page buffer, no vector.

   HOW TO READ THIS FILE
     1 configuration        2 fixed storage       3 escaping
     4 sending a line       5 path helpers        6 the listing page
     7 sending a file       8 changing the card   9 the JSON API
    10 startup and the route table (bottom of the file)

   BOARD NOTE
     GPIO0 is the boot-mode strap and only has to be high while the board
     resets, which the module's pull-up on SDA keeps true - so SDA on GPIO0 is
     safe. A jumper that pulls GPIO0 low at reset starts the board in flash-
     programming mode instead of running this sketch.
   ========================================================================= */

#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <Wire.h>
#include <I2C_microSD_Expansion.h>
#include <stdarg.h>

// ---- 1. Configuration ------------------------------------------------------
// Wi-Fi credentials are build-time values: fill them in on your own copy and
// never commit them. The published tree ships placeholders.
#define SSID_TEXT "YOUR_WIFI_SSID"
#define PASS_TEXT "YOUR_WIFI_PASSWORD"

#define MICROSDEXP_ADDR 0x6E  // factory I2C address of the module
#define SDA_PIN 0             // ESP-01S: GPIO0
#define SCL_PIN 2             // ESP-01S: GPIO2

// The bus runs at the slowest device's maximum: 400 kHz here. Short commands
// are fine at 1 MHz, but large multipart uploads are marginal at that speed on
// this chip, so bulk transfer uses 400 kHz and idle commands 1 MHz. If you add
// another device, lower these to its maximum.
#define I2C_IDLE_HZ 1000000
#define I2C_UPLOAD_HZ 400000

// protocol.h caps a path at 260 bytes including the NUL, and a listing entry's
// name at 64. Every path buffer here is that size, never larger.
#define MAX_PATH 260
#define IO_BUFSZ 128  // matches I2CMICROSD_READ_CHUNK_BYTES: one drain per chunk

// ---- 2. Fixed storage ------------------------------------------------------
static I2CmicroSD g_microSDexp;
static ESP8266WebServer g_server(80);

// One page of a listing lives here: MAX_ENTRIES slots at 72 B each. listDir()
// signals "possibly truncated" by returning outCap, so this is a page size,
// not a limit on the folder - sendEntryRows() says so on the page when it hits
// the cap.
#define MAX_ENTRIES 16
static DirEntry g_entries[MAX_ENTRIES];

// Upload state. One upload at a time: the module holds one open file, and the
// multipart callback is driven by the server, not by loop().
static MicroSDExpFile *g_upload = nullptr;
static bool g_upload_ok = false;
static uint32_t g_upload_bytes = 0;

// ---- 3. Escaping -----------------------------------------------------------
// Names and paths come from the card or from the query string, so they are
// never written into HTML, an attribute, a JavaScript literal or JSON raw.
// Each escaper stops one byte short of its buffer and always NUL-terminates,
// so the widest value any of them can produce is MAX_PATH-1 characters.

// Markup text and attribute values: & < > " ' become entities.
static const char *htmlEscape(const char *src, char *dst, size_t cap) {
  size_t o = 0;
  if (cap == 0) return dst;
  for (const char *p = src; *p && o + 6 < cap; ++p) {
    switch (*p) {
      case '&': memcpy(dst + o, "&amp;", 5); o += 5; break;
      case '<': memcpy(dst + o, "&lt;", 4); o += 4; break;
      case '>': memcpy(dst + o, "&gt;", 4); o += 4; break;
      case '"': memcpy(dst + o, "&quot;", 6); o += 6; break;
      case '\'': memcpy(dst + o, "&#39;", 5); o += 5; break;
      default: dst[o++] = *p;
    }
  }
  dst[o] = '\0';
  return dst;
}

// URL and query components. '/' survives because it is a legal path
// separator; everything else outside the unreserved set becomes %XX. The
// result is also safe inside an HTML attribute: it contains no < & " '.
static const char *urlEncode(const char *src, char *dst, size_t cap) {
  static const char hex[] = "0123456789ABCDEF";
  size_t o = 0;
  if (cap == 0) return dst;
  for (const char *p = src; *p && o + 3 < cap; ++p) {
    unsigned char c = (unsigned char)*p;
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' ||
        c == '~' || c == '/') {
      dst[o++] = (char)c;
    } else {
      dst[o++] = '%';
      dst[o++] = hex[c >> 4];
      dst[o++] = hex[c & 0x0F];
    }
  }
  dst[o] = '\0';
  return dst;
}

// JSON string contents. Quotes, backslashes and control characters are what
// make JSON invalid, so those are escaped; < > & are legal JSON but are also
// written as \u escapes so this body cannot be misread as HTML markup.
static const char *jsonEscape(const char *src, char *dst, size_t cap) {
  static const char hex[] = "0123456789abcdef";
  size_t o = 0;
  if (cap == 0) return dst;
  for (const char *p = src; *p && o + 6 < cap; ++p) {
    unsigned char c = (unsigned char)*p;
    switch (c) {
      case '"': memcpy(dst + o, "\\\"", 2); o += 2; break;
      case '\\': memcpy(dst + o, "\\\\", 2); o += 2; break;
      case '\n': memcpy(dst + o, "\\n", 2); o += 2; break;
      case '\r': memcpy(dst + o, "\\r", 2); o += 2; break;
      case '\t': memcpy(dst + o, "\\t", 2); o += 2; break;
      case '<': memcpy(dst + o, "\\u003c", 6); o += 6; break;
      case '>': memcpy(dst + o, "\\u003e", 6); o += 6; break;
      case '&': memcpy(dst + o, "\\u0026", 6); o += 6; break;
      default:
        if (c < 0x20) {
          memcpy(dst + o, "\\u00", 4);
          dst[o + 4] = hex[c >> 4];
          dst[o + 5] = hex[c & 0x0F];
          o += 6;
        } else {
          dst[o++] = (char)c;
        }
    }
  }
  dst[o] = '\0';
  return dst;
}

// Scratch slots. One formatted line carries at most one URL value, one JSON
// value and two different HTML values (a file row prints the path inside a form
// field and the name as link text). No other sharing is allowed: two different
// values of the same kind in one call would point at the same buffer and the
// second would overwrite the first - add a slot instead of nesting calls.
//
// WHERE EACH ENCODING GOES: a URL, a query string or a href gets U(); a form
// field value or any visible text gets H(). A form field must hold the RAW
// path, because the browser form-encodes it and the server decodes it once -
// an already-encoded value would arrive double-encoded and name a file that
// does not exist.
static char g_html[2][MAX_PATH];
static char g_url[MAX_PATH];
static char g_json[MAX_PATH];
#define H1(s) htmlEscape((s), g_html[0], sizeof(g_html[0]))
#define H2(s) htmlEscape((s), g_html[1], sizeof(g_html[1]))
#define U(s) urlEncode((s), g_url, sizeof(g_url))
#define J(s) jsonEscape((s), g_json, sizeof(g_json))

// Buffer sizes are derived from the escapers, not guessed:
//   SHORT_MAX  a response body with one escaped value in it,
//   LINE_MAX   a streamed line - the widest here is a file row: the escaped
//              path in the delete field, the URL-encoded path in the href and
//              the escaped name as link text, plus that row's markup.
#define SHORT_MAX (MAX_PATH + 96)
#define LINE_MAX (3 * MAX_PATH + 384)

// ---- 4. Sending a line -----------------------------------------------------
// Two rules keep the text of the pages out of RAM:
//
//   * every literal goes through PSTR(), which puts it in a flash section. On
//     this chip an unwrapped literal is copied into DRAM and stays there for
//     the life of the program; the markup, the style sheet and the script here
//     are several kilobytes that DRAM cannot spare.
//   * nothing is copied before it is sent. vsnprintf() and sendContent_P() read
//     flash directly, which is why the page never sits in a buffer.
//
// Wrapping the format strings in PSTR() costs gcc's compile-time format check
// (-Wformat cannot see inside a statement expression), so the argument lists
// are verified by running the pages, not by the compiler.

// Send a fixed piece of page text straight out of flash.
#define sendText(s) g_server.sendContent_P(PSTR(s))

// The whole page writer: format into one fixed stack buffer, hand the bytes to
// the socket, drop the buffer. sendContent() copies immediately, so nothing
// outlives the call and no page is ever held in RAM.
static void sendLine(const char *fmt, ...)
    __attribute__((format(printf, 1, 2)));
static void sendLine(const char *fmt, ...) {
  char line[LINE_MAX];
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(line, sizeof(line), fmt, ap);
  va_end(ap);
  if (n > 0) {
    g_server.sendContent(line);
  }
}

// A streamed response has no length up front, so it runs chunked: start it,
// send whatever you like, then finish with an empty send. A fixed-size answer
// is better off built into a small buffer and sent with its real length, which
// is what the JSON handlers in section 9 do.
static void beginChunked(const char *contentType) {
  g_server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  g_server.send(200, contentType, "");
}
static void endChunked() { sendText(""); }

// ---- 5. Path helpers -------------------------------------------------------
// All pure char[] work: no String survives a call, no allocation happens.

// The server hands out String for an argument, which is heap text. Copy it
// once into a fixed buffer and let the temporary go. The String has to stay
// alive while it is read, which is why it is a named variable and not a
// temporary in the argument of c_str().
static void copyArg(const char *key, char *dst, size_t cap) {
  String s = g_server.arg(key);
  const char *p = s.c_str();
  size_t n = 0;
  while (n + 1 < cap && p[n] != '\0') {
    dst[n] = p[n];
    n++;
  }
  dst[n] = '\0';
}
static void copyUri(char *dst, size_t cap) {
  String s = g_server.uri();
  const char *p = s.c_str();
  size_t n = 0;
  while (n + 1 < cap && p[n] != '\0') {
    dst[n] = p[n];
    n++;
  }
  dst[n] = '\0';
}

// dir + "/" + name, always NUL-terminated even when the result is cut short.
static void joinPath(const char *dir, const char *name, char *dst, size_t cap) {
  size_t n = 0;
  const bool root = (dir[0] == '/' && dir[1] == '\0');
  if (!root) {
    while (dir[n] != '\0' && n + 1 < cap) {
      dst[n] = dir[n];
      n++;
    }
    if (n + 1 < cap) dst[n++] = '/';
  } else {
    dst[n++] = '/';
  }
  size_t i = 0;
  while (name[i] != '\0' && n + 1 < cap) dst[n++] = name[i++];
  dst[n] = '\0';
}

// Everything before the last '/', or "/" when there is none.
static void dirOf(const char *path, char *dst, size_t cap) {
  int cut = -1;
  for (int i = 0; path[i] != '\0' && i < MAX_PATH; i++) {
    if (path[i] == '/') cut = i;
  }
  if (cut <= 0) {
    dst[0] = '/';
    dst[1] = '\0';
    return;
  }
  size_t n = 0;
  while ((int)n < cut && n + 1 < cap) {
    dst[n] = path[n];
    n++;
  }
  dst[n] = '\0';
}

// The last path component, whatever separators the client sent.
static void baseOf(const char *path, char *dst, size_t cap) {
  int cut = -1;
  for (int i = 0; path[i] != '\0' && i < MAX_PATH; i++) {
    if (path[i] == '/' || path[i] == '\\') cut = i;
  }
  size_t n = 0;
  for (int i = cut + 1; path[i] != '\0' && n + 1 < cap; i++) dst[n++] = path[i];
  dst[n] = '\0';
}

// Case-insensitive suffix test, without <ctype.h> or a locale.
static bool endsWithNoCase(const char *text, const char *suffix) {
  const size_t t = strlen(text), s = strlen(suffix);
  if (t < s) return false;
  for (size_t i = 0; i < s; i++) {
    char c = text[t - s + i];
    if (c >= 'A' && c <= 'Z') c = (char)(c + ('a' - 'A'));
    if (c != suffix[i]) return false;
  }
  return true;
}

// Content type by extension, checked longest-suffix-first. The browser gets a
// text/html page for .html even though the bytes came off an SD card.
static const char *mimeOf(const char *path) {
  if (endsWithNoCase(path, ".html") || endsWithNoCase(path, ".htm")) return "text/html";
  if (endsWithNoCase(path, ".txt")) return "text/plain";
  if (endsWithNoCase(path, ".png")) return "image/png";
  if (endsWithNoCase(path, ".jpg") || endsWithNoCase(path, ".jpeg")) return "image/jpeg";
  return "application/octet-stream";
}

// version() answers with the whole 3-line banner; the page and the API both
// want only its first line, so this is the one place that trims it.
static bool readVersionLine(char *dst, size_t cap) {
  char banner[96];  // the full banner is about 72 bytes + NUL
  dst[0] = '\0';
  if (g_microSDexp.version(banner, sizeof(banner)) == 0) return false;
  size_t n = 0;
  while (banner[n] != '\0' && banner[n] != '\n' && banner[n] != '\r' &&
         n + 1 < cap) {
    dst[n] = banner[n];
    n++;
  }
  dst[n] = '\0';
  return true;
}

// ---- 6. The listing page ---------------------------------------------------
// One page generator serves both "/" (with the module line) and
// "/listSDCard?DIR=..." - the same table, the same form, one set of literals.
//
// The style sheet lives here as one string instead of in a .css file: it is
// sent with the page (no second request, no CDN). PROGMEM is not optional
// here - a named `const` array is a data object, and without it the whole
// sheet lands in DRAM and costs more than every buffer in this sketch
// together. PROGMEM puts it in flash, where it is only read.
static const char kPageStyle[] PROGMEM =
    "<style>"
    ":root{--bg:#f5f6f8;--fg:#16181d;--mut:#6b7280;--line:#e4e7ec;--card:#fff;"
    "--acc:#0f766e;--acc2:#115e59;--bad:#b42318}"
    "*{box-sizing:border-box}"
    "body{margin:0;background:var(--bg);color:var(--fg);"
    "font:15px/1.5 system-ui,-apple-system,'Segoe UI',Roboto,sans-serif}"
    ".wrap{max-width:840px;margin:0 auto;padding:22px 16px 48px}"
    "header{display:flex;align-items:baseline;gap:12px;flex-wrap:wrap}"
    "h1{margin:0;font-size:20px;font-weight:650;letter-spacing:-.01em}"
    "h1 span{color:var(--acc)}"
    ".crumb{font:14px ui-monospace,SFMono-Regular,Menlo,monospace;color:var(--mut);"
    "word-break:break-all}"
    "nav{display:flex;gap:6px;flex-wrap:wrap;margin:12px 0 16px}"
    "nav a{font-size:13px;text-decoration:none;color:var(--acc);"
    "background:var(--card);border:1px solid var(--line);padding:4px 10px;"
    "border-radius:999px}"
    "nav a:hover{border-color:var(--acc)}"
    "nav a.up{background:var(--acc);border-color:var(--acc);color:#fff}"
    "nav a.up:hover{background:var(--acc2)}"
    ".info{margin:0 0 16px;font-size:13px;color:var(--mut)}"
    ".info b{color:var(--fg);font-weight:600}"
    "#drop{margin:0 0 20px;padding:14px 16px;border:2px dashed var(--line);"
    "border-radius:12px;background:var(--card);font-size:14px;"
    "transition:border-color .15s,background .15s}"
    "#drop.over{border-color:var(--acc);background:#f0fdfa}"
    "#drop b{font:13px ui-monospace,Menlo,monospace}"
    "#drop input[type=file]{margin-left:6px;font-size:13px;max-width:100%}"
    "button{font:inherit;font-size:13px;padding:5px 11px;border-radius:8px;"
    "border:1px solid var(--line);background:var(--card);color:var(--fg);"
    "cursor:pointer}"
    "button:hover{border-color:var(--acc);color:var(--acc)}"
    "button.primary{margin-left:6px;background:var(--acc);border-color:var(--acc);"
    "color:#fff;font-weight:600}"
    "button.primary:hover{background:var(--acc2);color:#fff}"
    "button.del{padding:2px 9px;font-size:12px;color:var(--bad);"
    "border-color:#f2d7d3}"
    "button.del:hover{background:#fef3f2;border-color:var(--bad)}"
    "table{width:100%;border-collapse:collapse;background:var(--card);"
    "border:1px solid var(--line);border-radius:12px;font-size:14px}"
    "th{font-size:11px;letter-spacing:.07em;text-transform:uppercase;"
    "color:var(--mut);text-align:left;font-weight:600;padding:9px 12px;"
    "background:#fafbfc;border-bottom:1px solid var(--line)}"
    "td{padding:9px 12px;border-bottom:1px solid var(--line)}"
    "th:first-child{width:46px;padding-right:4px}"
    "th:nth-child(2){width:74px;padding-left:4px}"
    "td:first-child{padding-right:4px}"
    "td:nth-child(2){padding-left:4px}"
    "tr:last-child td{border-bottom:0}"
    "tbody tr:hover{background:#fbfcfd}"
    "th:last-child{width:92px;text-align:right}"
    "td.n{text-align:right;font-variant-numeric:tabular-nums;color:var(--mut);"
    "white-space:nowrap}"
    "td.c{color:var(--mut);text-align:center}"
    ".tag{display:inline-block;min-width:22px;padding:2px 0;border-radius:6px;"
    "font-size:11px;font-weight:700;text-align:center}"
    ".tag.d{background:#e0f2fe;color:#075985}"
    ".tag.f{background:#eef2f6;color:#475569}"
    "a.name{color:var(--fg);text-decoration:none;word-break:break-all}"
    "a.name:hover{color:var(--acc);text-decoration:underline}"
    ".msg{color:var(--mut);text-align:center;font-size:13px;padding:18px}"
    "form.inline{display:inline}"
    "</style>";

static void sendPageHead(const char *dir) {
  sendText("<!DOCTYPE html><html lang='en'><head><meta charset='utf-8'>"
      "<meta name='viewport' content='width=device-width,initial-scale=1'>"
      "<title>microSD</title>");
  g_server.sendContent_P(kPageStyle);  // reads it out of flash, byte by byte
  sendText("</head><body><div class='wrap'><header><h1>micro<span>SD</span></h1>");
  sendLine(PSTR("<span class='crumb'>%s</span></header>"), H1(dir));
}

// The upload form targets the directory being shown, so a drop lands where the
// user is looking. The hidden field holds the raw path, escaped for the
// attribute - the browser sends that text and the server hands it back as the
// "dest" argument.
static void sendUploadForm(const char *dir) {
  const char *shown = H1(dir);  // one escaped copy, used as label and value
  // The hidden dest field comes BEFORE the file input on purpose: the sketch
  // reads "dest" while it handles the start of the file part, so a field that
  // arrived after it would not be parsed yet and the file would land in "/".
  sendLine(PSTR("<form id='up' method='POST' action='/upload' "
      "enctype='multipart/form-data'>"
      "<div id='drop'>Upload to <b>%s</b> &middot; drag a file here or choose one"
      "<input type='hidden' name='dest' value='%s'>"
      "<input type='file' name='file'>"
      "<button class='primary' type='submit'>Upload</button></div></form>"),
      shown, shown);
}

// One table row per entry. The path appears in two different encodings: HTML in
// the delete field (raw path, escaped for the attribute) and URL in the href.
static void sendEntryRows(const char *dir) {
  const uint8_t count = g_microSDexp.listDir(dir, g_entries, MAX_ENTRIES);
  if (count == 0) {
    sendText("<tr><td colspan='4' class='msg'>This folder is empty</td></tr>");
    return;
  }
  char path[MAX_PATH];
  for (uint8_t i = 0; i < count; i++) {
    joinPath(dir, g_entries[i].name, path, sizeof(path));
    const char *enc = U(path);
    if (g_entries[i].isDir) {
      sendLine(PSTR("<tr><td><span class='tag d'>D</span></td>"
          "<td class='c'>&mdash;</td>"
          "<td><a class='name' href='/listSDCard?DIR=%s'>%s/</a></td>"
          "<td class='n'>&mdash;</td></tr>"),
          enc, H1(g_entries[i].name));
    } else {
      sendLine(PSTR("<tr><td><span class='tag f'>F</span></td>"
          "<td><form class='inline' method='POST' action='/deleteFile'>"
          "<input type='hidden' name='file' value='%s'>"
          "<button class='del' type='submit'>Del</button></form></td>"
          "<td><a class='name' href='/download?file=%s'>%s</a></td>"
          "<td class='n'>%lu</td></tr>"),
          H2(path), enc, H1(g_entries[i].name),
          (unsigned long)g_entries[i].size);
    }
  }
  // listDir() returning outCap means "possibly truncated", not "exactly full",
  // so the page says so instead of pretending the folder ends here.
  if (count == MAX_ENTRIES) {
    sendLine(PSTR("<tr><td colspan='4' class='msg'>first %u entries shown &middot; "
        "raise MAX_ENTRIES for more</td></tr>"),
        (unsigned)MAX_ENTRIES);
  }
}

// Drag-and-drop on top of the plain form: the file input still works without
// it. No path is written into the script - FormData() reads the hidden field
// and the form's own action - so there is no string here left to escape.
static void sendDropScript() {
  sendText("<script>const f=document.getElementById('up'),"
      "d=document.getElementById('drop');"
      "['dragenter','dragover'].forEach(t=>d.addEventListener(t,e=>{"
      "e.preventDefault();d.classList.add('over')}));"
      "['dragleave','drop'].forEach(t=>d.addEventListener(t,e=>{"
      "e.preventDefault();d.classList.remove('over')}));"
      "d.addEventListener('drop',async e=>{const file=e.dataTransfer.files[0];"
      "if(!file)return;const fd=new FormData(f);fd.delete('file');"
      "fd.append('file',file);"
      "const r=await fetch(f.action,{method:'POST',body:fd});"
      "alert(await r.text());});</script>");
}

static void renderListing(const char *dir) {
  const bool root = (dir[0] == '/' && dir[1] == '\0');
  beginChunked("text/html");
  sendPageHead(dir);

  sendText("<nav>");
  if (!root) {
    char parent[MAX_PATH];
    dirOf(dir, parent, sizeof(parent));
    sendLine(PSTR("<a class='up' href='/listSDCard?DIR=%s'>&uarr; up</a>"), U(parent));
  }
  sendText("<a href='/'>home</a><a href='/api/info'>card</a>"
      "<a href='/api/version'>version</a><a href='/api/status'>status</a>"
      "<a href='/api/temp'>temp</a></nav>");

  if (root) {
    char ver[64];
    if (readVersionLine(ver, sizeof(ver))) {
      sendLine(PSTR("<p class='info'>module <b>0x%02X</b> &middot; firmware <b>%s</b>"
          " &middot; I2C %lu kHz idle</p>"),
          MICROSDEXP_ADDR, H1(ver), (unsigned long)(I2C_IDLE_HZ / 1000));
    }
  }

  sendUploadForm(dir);
  sendText("<table><thead><tr><th>Type</th><th>Del</th><th>Name</th>"
      "<th>Size</th></tr></thead><tbody>");
  sendEntryRows(dir);
  sendText("</tbody></table>");
  sendDropScript();
  sendText("</div></body></html>");
  endChunked();  // the empty send closes the chunked body
}

static void handleRoot() { renderListing("/"); }

static void handleList() {
  static char dir[MAX_PATH];
  if (g_server.hasArg("DIR")) {
    copyArg("DIR", dir, sizeof(dir));
  } else {
    dir[0] = '/';
    dir[1] = '\0';
  }
  renderListing(dir);
}

// ---- 7. Sending a file -----------------------------------------------------
// The size is known before the first byte leaves the card, so it goes out as
// Content-Length: the browser can show real progress instead of a spinner, and
// it knows exactly when the download is complete. The body is still streamed
// one IO_BUFSZ piece at a time, so a 1 MB file costs the same memory as a 1 KB
// one - a known length and a streamed body are not in conflict.
static void serveFile(const char *path, bool asDownload) {
  if (!g_microSDexp.exists(path)) {
    g_server.send(404, "text/plain", "Not found");
    return;
  }
  // The checked form of fileSize() tells "empty file" apart from "the query
  // failed", which matters here: a wrong length would truncate the download.
  uint32_t size = 0;
  if (!g_microSDexp.fileSize(path, &size)) {
    g_server.send(500, "text/plain", "size failed");
    return;
  }
  MicroSDExpFile *f = openFile(&g_microSDexp, path, "r");
  if (!f) {
    g_server.send(500, "text/plain", "open failed");
    return;
  }
  g_server.setContentLength(size);
  g_server.send(200, asDownload ? "application/octet-stream" : mimeOf(path), "");

  static uint8_t buf[IO_BUFSZ];
  uint32_t sent = 0;
  bool complete = true;
  while (sent < size) {
    if (!g_server.client().connected()) {  // the browser gave up: stop reading
      complete = false;
      break;
    }
    const size_t want =
        (size - sent) < sizeof(buf) ? (size_t)(size - sent) : sizeof(buf);
    const size_t got = fileRead(f, buf, want);
    if (got == 0) {  // short card read: do not loop forever
      complete = false;
      break;
    }
    g_server.sendContent((const char *)buf, got);  // binary-safe overload
    sent += (uint32_t)got;
    yield();  // let the Wi-Fi stack run between two I2C drains
  }
  fileClose(f);
  if (!complete) {
    // Fewer bytes than the header promised. Closing the socket is what makes
    // the browser report a failed download instead of waiting for a body that
    // is never going to arrive.
    g_server.client().stop();
    Serial.print("download stopped at ");
    Serial.print((unsigned long)sent);
    Serial.println(" bytes");
  }
}

static void handleDownload() {
  static char path[MAX_PATH];
  if (g_server.hasArg("file")) {
    copyArg("file", path, sizeof(path));
  } else {
    copyUri(path, sizeof(path));  // /some/file.png style request
  }
  if (path[0] == '\0') {
    g_server.send(400, "text/plain", "Missing file");
    return;
  }
  serveFile(path, g_server.hasArg("download"));
}

// ---- 8. Changing the card --------------------------------------------------
static void handleDelete() {
  if (g_server.method() != HTTP_POST) {
    g_server.send(405, "text/plain", "Method Not Allowed");
    return;
  }
  static char path[MAX_PATH];
  copyArg("file", path, sizeof(path));
  if (path[0] == '\0') {
    g_server.send(400, "text/plain", "Missing file");
    return;
  }
  if (!g_microSDexp.remove(path)) {
    g_server.send(500, "text/plain", "Failed");
    return;
  }
  // Answer with a redirect back to the folder the file was in, so a browser
  // form post ends on a page instead of on a blank 303 body.
  static char parent[MAX_PATH];
  static char loc[MAX_PATH + 32];
  dirOf(path, parent, sizeof(parent));
  snprintf(loc, sizeof(loc), PSTR("/listSDCard?DIR=%s"), U(parent));
  g_server.sendHeader("Location", loc, true);
  g_server.send(303, "text/plain", "");
}

static void handleMkdir() {
  static char dir[MAX_PATH];
  copyArg("dir", dir, sizeof(dir));
  if (dir[0] == '\0') {
    g_server.send(400, "text/plain", "Missing dir");
    return;
  }
  if (!g_microSDexp.mkdir(dir)) {
    g_server.send(500, "text/plain", "Failed mkdir");
    return;
  }
  static char loc[MAX_PATH + 32];
  snprintf(loc, sizeof(loc), PSTR("/listSDCard?DIR=%s"), U(dir));
  g_server.sendHeader("Location", loc, true);
  g_server.send(303, "text/plain", "");
}

static void handleRmdir() {
  static char dir[MAX_PATH];
  copyArg("dir", dir, sizeof(dir));
  if (dir[0] == '\0') {
    g_server.send(400, "text/plain", "Missing dir");
    return;
  }
  if (!g_microSDexp.rmdir(dir)) {
    g_server.send(500, "text/plain", "Failed rmdir");
    return;
  }
  static char parent[MAX_PATH];
  static char loc[MAX_PATH + 32];
  dirOf(dir, parent, sizeof(parent));
  snprintf(loc, sizeof(loc), PSTR("/listSDCard?DIR=%s"), U(parent));
  g_server.sendHeader("Location", loc, true);
  g_server.send(303, "text/plain", "");
}

// Append text to a file: one small body in, one closed file out.
static void handleAppend() {
  static char path[MAX_PATH];
  static char text[256];
  copyArg("file", path, sizeof(path));
  copyArg("text", text, sizeof(text));
  if (path[0] == '\0') {
    g_server.send(400, "text/plain", "Missing file");
    return;
  }
  MicroSDExpFile *a = openFile(&g_microSDexp, path, "a");
  if (!a) {
    g_server.send(500, "text/plain", "append open failed");
    return;
  }
  size_t want = 0;
  while (text[want] != '\0' && want < sizeof(text)) want++;
  const size_t got = fileWrite(a, (const uint8_t *)text, want);
  const bool ok = fileClose(a) && got == want;
  g_server.send(ok ? 200 : 500, "text/plain", ok ? "appended" : "append failed");
}

// Bulk upload: the server calls this once per multipart piece, so the file is
// written as the bytes arrive instead of being buffered first.
static void handleUploadPiece() {
  HTTPUpload &up = g_server.upload();

  if (up.status == UPLOAD_FILE_START) {
    // Drop to the bulk rate for the whole transfer. configureBus() only
    // reprograms the clock divider and records the rate for timeout scaling -
    // unlike begin() it does not probe the module, so no extra bus traffic.
    I2CmicroSD::configureBus(I2C_UPLOAD_HZ);

    char dest[MAX_PATH];
    if (g_server.hasArg("dest")) {
      copyArg("dest", dest, sizeof(dest));
    } else {
      dest[0] = '/';
      dest[1] = '\0';
    }
    if (dest[0] != '/') {  // a path the card can never resolve
      dest[0] = '/';
      dest[1] = '\0';
    }

    char base[MAX_PATH];
    baseOf(up.filename.c_str(), base, sizeof(base));
    if (base[0] == '\0') {  // a form that sent no filename still gets a file
      memcpy(base, "u.bin", 6);
    }

    static char target[MAX_PATH];
    joinPath(dest, base, target, sizeof(target));
    Serial.print("upload -> ");
    Serial.println(target);
    g_upload = openFile(&g_microSDexp, target, "w");
    g_upload_ok = (g_upload != nullptr);
    g_upload_bytes = 0;

  } else if (up.status == UPLOAD_FILE_WRITE) {
    // One write per chunk. A short write aborts the rest of the file but the
    // browser keeps sending, so keep draining instead of blocking it.
    if (g_upload != nullptr && g_upload_ok) {
      if (fileWrite(g_upload, up.buf, up.currentSize) != up.currentSize) {
        g_upload_ok = false;
      } else {
        g_upload_bytes += up.currentSize;
      }
    }

  } else if (up.status == UPLOAD_FILE_END) {
    if (g_upload != nullptr) {
      if (g_upload_ok) fileClose(g_upload);
      g_upload = nullptr;
    }
    Serial.print("upload end ");
    Serial.print((unsigned long)g_upload_bytes);
    Serial.println(g_upload_ok ? " OK" : " FAIL");

  } else if (up.status == UPLOAD_FILE_ABORTED) {
    Serial.println("upload aborted");
    if (g_upload != nullptr) {
      fileClose(g_upload);
      g_upload = nullptr;
    }
    g_upload_ok = false;
    I2CmicroSD::configureBus(I2C_IDLE_HZ);
  }
}

static void handleUploadPost() {
  char msg[32];
  snprintf(msg, sizeof(msg), PSTR("%s %lu"), g_upload_ok ? "OK" : "FAIL",
           (unsigned long)g_upload_bytes);
  I2CmicroSD::configureBus(I2C_IDLE_HZ);  // back to the idle rate either way
  g_server.send(g_upload_ok ? 200 : 500, "text/plain", msg);
}

// ---- 9. The JSON API -------------------------------------------------------
// Fixed-size answers are built in a small buffer and sent with a real length -
// no chunk framing, one write. Only /api/list, whose size depends on the
// folder, is streamed.
static void sendJsonValue(const char *body) { g_server.send(200, "application/json", body); }

static void handleApiStatus() {
  StatusFrame st;
  if (!g_microSDexp.readStatus(st)) {
    g_server.send(503, "application/json", "{\"error\":\"no-module\"}");
    return;
  }
  char b[192];
  snprintf(b, sizeof(b),
           PSTR("{\"rev\":%u,\"state\":%u,\"opDone\":%u,\"error\":%u,"
           "\"rxFree\":%u,\"txAvail\":%u,\"result\":%lu}"),
           (unsigned)st.rev, (unsigned)st.state, (unsigned)st.opDone,
           (unsigned)st.error, (unsigned)st.rxFree, (unsigned)st.txAvail,
           (unsigned long)st.result);
  sendJsonValue(b);
}

static void handleApiVersion() {
  char ver[64];
  if (!readVersionLine(ver, sizeof(ver))) {
    g_server.send(500, "application/json", "{\"error\":\"no-module\"}");
    return;
  }
  char b[SHORT_MAX];
  snprintf(b, sizeof(b), PSTR("{\"version\":\"%s\"}"), J(ver));
  sendJsonValue(b);
}

static void handleApiInfo() {
  CardInfo ci;
  if (!g_microSDexp.cardInfo(&ci)) {
    g_server.send(500, "application/json", "{\"error\":\"no-module\"}");
    return;
  }
  // freeBytes is derived from the cluster counts, the same way the FAT driver
  // reports free space; clusterCount is 0 on an unmounted card.
  uint64_t freeBytes = 0;
  const uint64_t totalBytes = (uint64_t)ci.sectorCount * 512UL;
  if (ci.clusterCount != 0) {
    freeBytes = (uint64_t)ci.freeClusters * totalBytes / (uint64_t)ci.clusterCount;
  }
  char b[224];
  snprintf(b, sizeof(b),
           PSTR("{\"mounted\":%u,\"fatType\":%u,\"cardType\":%u,"
           "\"sectorCount\":%lu,\"freeClusters\":%lu,\"clusterCount\":%lu,"
           "\"sckHz\":%lu,\"freeBytes\":%llu,\"totalBytes\":%llu}"),
           (unsigned)ci.mounted, (unsigned)ci.fatType, (unsigned)ci.cardType,
           (unsigned long)ci.sectorCount, (unsigned long)ci.freeClusters,
           (unsigned long)ci.clusterCount, (unsigned long)ci.sckHz,
           (unsigned long long)freeBytes, (unsigned long long)totalBytes);
  sendJsonValue(b);
}

static void handleApiTemp() {
  const uint16_t k = g_microSDexp.temperatureK();
  if (k == 0xFFFF) {
    g_server.send(503, "application/json", "{\"error\":\"no-temperature\"}");
    return;
  }
  char b[64];
  snprintf(b, sizeof(b), PSTR("{\"kelvin\":%u,\"celsius\":%d}"), (unsigned)k,
           (int)k - 273);
  sendJsonValue(b);
}

static void handleApiSize() {
  static char path[MAX_PATH];
  copyArg("file", path, sizeof(path));
  char b[SHORT_MAX];
  snprintf(b, sizeof(b), PSTR("{\"file\":\"%s\",\"size\":%lu,\"exists\":%d}"),
           J(path), (unsigned long)g_microSDexp.fileSize(path),
           g_microSDexp.exists(path) ? 1 : 0);
  sendJsonValue(b);
}

static void handleApiExists() {
  static char path[MAX_PATH];
  copyArg("file", path, sizeof(path));
  char b[SHORT_MAX];
  snprintf(b, sizeof(b), PSTR("{\"file\":\"%s\",\"exists\":%d,\"isDirectory\":%d}"),
           J(path), g_microSDexp.exists(path) ? 1 : 0,
           g_microSDexp.isDirectory(path) ? 1 : 0);
  sendJsonValue(b);
}

// The one unbounded answer: the header, then one line per entry, then the
// closing bracket. A folder with 1000 entries would still stream 16 at a time
// because listDir() fills the same 16 slots - raise MAX_ENTRIES if you need a
// longer page.
static void handleApiList() {
  static char dir[MAX_PATH];
  if (g_server.hasArg("DIR")) {
    copyArg("DIR", dir, sizeof(dir));
  } else {
    dir[0] = '/';
    dir[1] = '\0';
  }
  const uint8_t n = g_microSDexp.listDir(dir, g_entries, MAX_ENTRIES);
  beginChunked("application/json");
  sendLine(PSTR("{\"dir\":\"%s\",\"count\":%u,\"truncated\":%s,\"entries\":["),
           J(dir), (unsigned)n, n == MAX_ENTRIES ? "true" : "false");
  for (uint8_t i = 0; i < n; i++) {
    sendLine(PSTR("%s{\"isDir\":%s,\"name\":\"%s\",\"size\":%lu}"), i ? "," : "",
             g_entries[i].isDir ? "true" : "false", J(g_entries[i].name),
             (unsigned long)g_entries[i].size);
  }
  sendText("]}");
  endChunked();
}

// Anything else: serve it if the card has it, otherwise say what was asked for.
static void handleNotFound() {
  static char uri[MAX_PATH];
  copyUri(uri, sizeof(uri));
  if (g_microSDexp.exists(uri)) {
    serveFile(uri, false);
    return;
  }
  char body[SHORT_MAX];
  snprintf(body, sizeof(body), PSTR("Not found: %s\nMethod: %s\nArgs: %d"), H1(uri),
           g_server.method() == HTTP_GET ? "GET" : "POST", (int)g_server.args());
  g_server.send(404, "text/html", body);
}

// ---- 10. Startup and the route table --------------------------------------
void setup() {
  Serial.begin(115200);
  Serial.println();
  Serial.println("--- WebSDModuleEsp8266 start ---");

  // The sketch owns the bus. GPIO0/GPIO2 are the ESP-01S pair; the module
  // never reconfigures your pins, so this is the one place Wire is set up.
  Wire.begin(SDA_PIN, SCL_PIN);

  // begin() probes the module and reads its status. The second argument sets
  // the shared bus clock, so no other device on this bus may need a slower one.
  if (!g_microSDexp.begin(MICROSDEXP_ADDR, I2C_IDLE_HZ)) {
    Serial.println("microSD begin FAILED @0x6E - check wiring, power and address");
  } else {
    char ver[64];
    if (readVersionLine(ver, sizeof(ver))) {
      Serial.print("microSD version: ");
      Serial.println(ver);
    }
  }

  // Join Wi-Fi with a bounded wait: 20 s covers a normal access point, and the
  // server still starts if the link turns up later.
  WiFi.mode(WIFI_STA);
  WiFi.begin(SSID_TEXT, PASS_TEXT);
  Serial.print("WiFi connecting");
  for (uint8_t i = 0; i < 40 && WiFi.status() != WL_CONNECTED; i++) {
    delay(500);
    Serial.print('.');
  }
  Serial.println();
  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("WiFi connected IP: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("WiFi failed - no server this boot");
    return;
  }

  // The route table. GET routes answer with a page or a download; anything
  // that changes the card is POST only, so a link cannot delete a file.
  g_server.on("/", handleRoot);
  g_server.on("/listSDCard", handleList);
  g_server.on("/download", handleDownload);
  g_server.on("/api/status", handleApiStatus);
  g_server.on("/api/version", handleApiVersion);
  g_server.on("/api/info", handleApiInfo);
  g_server.on("/api/temp", handleApiTemp);
  g_server.on("/api/size", handleApiSize);
  g_server.on("/api/exists", handleApiExists);
  g_server.on("/api/list", handleApiList);
  g_server.on("/upload", HTTP_POST, handleUploadPost, handleUploadPiece);
  g_server.on("/deleteFile", HTTP_POST, handleDelete);
  g_server.on("/action/mkdir", HTTP_POST, handleMkdir);
  g_server.on("/action/rmdir", HTTP_POST, handleRmdir);
  g_server.on("/action/append", HTTP_POST, handleAppend);
  g_server.onNotFound(handleNotFound);

  g_server.begin();
  Serial.print("HTTP server started @ http://");
  Serial.print(WiFi.localIP());
  Serial.println("/");
}

void loop() {
  // One call does everything: accept, parse, run the handler, close. The
  // handlers above never block for long - the longest wait is a card read.
  g_server.handleClient();
}
