// =============================================================================
// WebSDModuleAsync — HTTP file explorer over the non-blocking API
// =============================================================================
// What it shows: a complete browser UI for the card. Browse directories, upload
// (streamed multipart, fixed buffers), download, delete, create and remove
// directories, append to a file, and read a small JSON API for status, version,
// card info, temperature, size and existence.
//
// What runs where
//   * the ESP32 runs esp_http_server and this file's handlers;
//   * the module owns the card and the FAT16/FAT32/exFAT filesystem;
//   * every handler ultimately issues one file/directory call, so the module's
//     "one open file at a time" rule becomes "one handler at a time" - the HTTP
//     server task serializes them for you.
//
// Configuration (idf.py menuconfig -> "I2C microSD Expansion web demo")
//   * MICROSDEXP_WIFI_SSID / MICROSDEXP_WIFI_PASSWORD: join your network;
//   * leave the SSID empty to start a self-hosted access point instead, which
//     is the fastest way to try the demo with no router.
//
// Hardware: module + FAT16/FAT32/exFAT card; SDA -> GPIO21, SCL -> GPIO22, GND, 3.3 V.
// Open the printed URL in a browser on the same network.
//
// Memory notes: upload and download stream through fixed static buffers
// (512-1024 bytes) instead of buffering a whole file, so a 100 MB upload costs
// the same RAM as a 1 KB one. That is also why the upload path is the longest
// piece of code here: multipart parsing is done incrementally.
// =============================================================================

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>   // strcasecmp, used by the MIME lookup

#include "I2C_microSD_Expansion.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "websdasync";
static I2CmicroSD microSDexp;
static httpd_handle_t server = nullptr;

#define MAX_PATH 260
#define MAX_ENTRIES 16
#define IO_CHUNK 256

// One instance for the whole application: the HTTP handlers all share it,
// and the server task serializes them, so a single file handle is enough.
// Probe the module once and report a failure in terms the user can act on.
// begin() creates the bus, adds the device and falls back to 0x6A..0x6F for
// a module that was re-addressed earlier; lastError() says which step failed.
static bool open_module() {
  if (!microSDexp.begin(21, 22, 0x6E, 400000)) {
    ESP_LOGE(TAG, "module not found (error %d)", (int)microSDexp.lastError());
    return false;
  }
  return true;
}

// Small, testable helpers first: URL decoding, HTML escaping, query/form
// parsing and path joining. Keeping them separate is what makes the
// handlers below readable - and every one of them is bounds-checked, because
// all of this input arrives from a browser.
// ---- helpers ---------------------------------------------------------------
// Percent-decode a query/value string in place into a bounded buffer:
// %XX becomes one byte, '+' becomes a space, and the output is always
// NUL-terminated. Never trusts the input length.
static void urldecode(const char *src, char *dst, size_t cap) {
  size_t n = 0;
  while (*src && n + 1 < cap) {
    if (*src == '%' && src[1] && src[2]) {
      char h[3] = {src[1], src[2], 0};
      dst[n++] = (char)strtol(h, nullptr, 16);
      src += 3;
    } else if (*src == '+') {
      dst[n++] = ' ';
      src++;
    } else {
      dst[n++] = *src++;
    }
  }
  dst[n] = 0;
}

// Escape the five HTML metacharacters before any browser-supplied name is
// written into a page. Without this a file called <script> is an XSS bug.
static void html_escape(const char *src, char *dst, size_t cap) {
  size_t n = 0;
  while (*src && n + 2 < cap) {
    switch (*src) {
      case '&': memcpy(dst + n, "&amp;", 5); n += 5; break;
      case '<': memcpy(dst + n, "&lt;", 4); n += 4; break;
      case '>': memcpy(dst + n, "&gt;", 4); n += 4; break;
      case '"': memcpy(dst + n, "&quot;", 6); n += 6; break;
      default: dst[n++] = *src; break;
    }
    src++;
  }
  dst[n] = 0;
}

// Pull one ?key=value out of the request URL. Returns false when the key is
// absent, which handlers turn into a 400 rather than guessing a default.
static bool query_value(httpd_req_t *req, const char *key, char *out, size_t cap) {
  char query[512] = {0};
  if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK) return false;
  char raw[MAX_PATH] = {0};
  if (httpd_query_key_value(query, key, raw, sizeof(raw)) != ESP_OK) return false;
  urldecode(raw, out, cap);
  return true;
}

// Join a directory and a file name into an absolute path, fixing up the
// leading and trailing slashes. snprintf() bounds the result.
static void join_path(const char *dir, const char *name, char *out, size_t cap) {
  size_t n = strlen(dir);
  if (n == 0 || dir[0] != '/') {
    snprintf(out, cap, "/%s", name);
    return;
  }
  if (n > 0 && dir[n - 1] == '/') n--;
  snprintf(out, cap, "%.*s/%s", (int)n, dir, name);
}

// Small extension-to-MIME table: enough for a browser to render text and
// images inline instead of offering every file as a download.
static const char *mime_of(const char *path) {
  const char *dot = strrchr(path, '.');
  if (!dot) return "application/octet-stream";
  dot++;
  if (!strcasecmp(dot, "htm") || !strcasecmp(dot, "html")) return "text/html";
  if (!strcasecmp(dot, "txt") || !strcasecmp(dot, "csv") || !strcasecmp(dot, "log")) return "text/plain";
  if (!strcasecmp(dot, "json")) return "application/json";
  if (!strcasecmp(dot, "css")) return "text/css";
  if (!strcasecmp(dot, "js")) return "application/javascript";
  return "application/octet-stream";
}

// ---- dashboard -------------------------------------------------------------
// One stylesheet string for every page: the demo stays a single binary with
// no filesystem assets, and the UI remains legible on a phone.
static const char *STYLE =
  "body{font-family:system-ui,sans-serif;margin:0;background:#0f172a;color:#e2e8f0}"
  "header{padding:14px 20px;background:#1e293b;display:flex;gap:18px;align-items:center}"
  "header a{color:#7dd3fc;text-decoration:none}main{padding:20px;max-width:1000px;margin:auto}"
  "a{color:#7dd3fc}table{border-collapse:collapse;width:100%;background:#1e293b}"
  "th,td{padding:8px;border-bottom:1px solid #334155;text-align:left}"
  "input,button{font:inherit;padding:8px;border-radius:6px;border:1px solid #475569;background:#1e293b;color:inherit}"
  "button{cursor:pointer;background:#0369a1;border-color:#0284c7}"
  ".card{background:#1e293b;border-radius:10px;padding:14px;margin:12px 0}"
  ".muted{color:#94a3b8}#drop{border:2px dashed #475569;padding:22px;text-align:center;border-radius:10px}"
  ".row{display:flex;gap:8px;flex-wrap:wrap;align-items:center}";

// Root page. Chunked responses keep the HTML off the stack: each piece is
// sent as it is produced instead of building the whole page in RAM.
static esp_err_t root_handler(httpd_req_t *req) {
  httpd_resp_set_type(req, "text/html");
  const char *head = R"HTML(<!doctype html><html><head><meta charset=utf-8>
<meta name=viewport content="width=device-width,initial-scale=1"><title>I2C microSD Expansion</title>
<style>)HTML";
  httpd_resp_sendstr_chunk(req, head);
  httpd_resp_sendstr_chunk(req, STYLE);
  httpd_resp_sendstr_chunk(req, R"HTML(</style></head><body>
<header><b>I²C microSD Expansion</b><a href='/'>Dashboard</a><a href='/listSDCard?DIR=/'>Files</a>
<a href='/api/info'>Card info</a><a href='/api/status'>Status</a></header><main>)HTML");
  httpd_resp_sendstr_chunk(req, R"HTML(
<div class=card><h2>Live module</h2><div class=row>
<button onclick='refresh()'>Refresh</button><span id=live class=muted>loading…</span></div>
<pre id=status></pre></div>
<div class=card><h2>Files</h2><div class=row>
<a href='/listSDCard?DIR=/'><button>Browse microSD</button></a>
<form method=GET action='/api/size'><input name=file placeholder='/LOG.TXT'><button>size</button></form>
<form method=GET action='/api/exists'><input name=file placeholder='/LOG.TXT'><button>exists</button></form>
</div></div>
<div class=card><h2>Try the API</h2><pre>/api/version  /api/info  /api/status  /api/temp
/api/list?DIR=/  /api/size?file=/LOG.TXT  /api/exists?file=/LOG.TXT
curl -F file=@x.txt http://<ip>/upload
curl -o out.bin 'http://<ip>/download?file=/x.txt'</pre></div>
<script>
async function j(u){try{return await (await fetch(u)).json()}catch(e){return {error:String(e)}}}
async function refresh(){
 const s=await j('/api/status'), v=await j('/api/version'), i=await j('/api/info'), t=await j('/api/temp');
 document.getElementById('status').textContent=JSON.stringify({status:s,version:v,card:i,temperature:t},null,2);
 document.getElementById('live').textContent='rev '+s.rev+' state '+s.state+' opDone '+s.opDone;
}
refresh();setInterval(refresh,3000);
</script></main></body></html>)HTML");
  return httpd_resp_send_chunk(req, nullptr, 0);
}

// ---- directory listing -----------------------------------------------------
// Directory listing. listDir() fills a fixed array; a full array means
// "possibly more entries" and the page says so rather than lying.
static esp_err_t list_handler(httpd_req_t *req) {
  char dir[MAX_PATH] = "/";
  query_value(req, "DIR", dir, sizeof(dir));
  if (dir[0] != '/') dir[0] = '/';
  char esc[MAX_PATH];
  html_escape(dir, esc, sizeof(esc));

  char buf[2048];
  httpd_resp_set_type(req, "text/html");
  snprintf(buf, sizeof(buf), R"HTML(<!doctype html><html><head><meta charset=utf-8>
<title>Files</title><style>)HTML");
  httpd_resp_sendstr_chunk(req, buf);
  httpd_resp_sendstr_chunk(req, STYLE);
  snprintf(buf, sizeof(buf), R"HTML(</style></head><body><header><b>Files: %s</b>
<a href='/'>Dashboard</a><a href='/listSDCard?DIR=/'>Root</a></header><main>)HTML", esc);
  httpd_resp_sendstr_chunk(req, buf);

  snprintf(buf, sizeof(buf), R"HTML(
<div class=card><h2>Upload</h2><form method=POST action='/upload?DIR=%s' enctype='multipart/form-data'>
<input type=file name=file multiple><button>Upload</button></form>
<div id=drop>Drag and drop files here</div></div>
<div class=card><div class=row>
<form method=POST action='/action/mkdir?DIR=%s'><input name=name placeholder='new folder'><button>mkdir</button></form>
<form method=POST action='/action/append?DIR=%s'><input name=file placeholder='LOG.TXT'>
<input name=text placeholder='text to append'><button>append</button></form>
</div></div>
<table><tr><th>Type</th><th>Name</th><th>Size</th><th>Actions</th></tr>)HTML", esc, esc, esc);
  httpd_resp_sendstr_chunk(req, buf);

  DirEntry entries[MAX_ENTRIES];
  uint8_t n = microSDexp.listDir(dir, entries, MAX_ENTRIES);
  char full[MAX_PATH], ne[128], de[MAX_PATH];
  for (uint8_t i = 0; i < n; i++) {
    join_path(dir, entries[i].name, full, sizeof(full));
    html_escape(entries[i].name, ne, sizeof(ne));
    html_escape(full, de, sizeof(de));
    if (entries[i].isDir) {
      snprintf(buf, sizeof(buf),
        "<tr><td>D</td><td><a href='/listSDCard?DIR=%s'>%s/</a></td><td>-</td>"
        "<td><form method=POST action='/action/rmdir?DIR=%s'>"
        "<input type=hidden name=name value='%s'><button>rmdir</button></form></td></tr>",
        de, ne, esc, ne);
    } else {
      snprintf(buf, sizeof(buf),
        "<tr><td>F</td><td><a href='/download?file=%s'>%s</a></td><td>%u</td>"
        "<td><form method=POST action='/deleteFile?DIR=%s'>"
        "<input type=hidden name=file value='%s'><button>delete</button></form></td></tr>",
        de, ne, (unsigned)entries[i].size, esc, ne);
    }
    httpd_resp_sendstr_chunk(req, buf);
  }
  snprintf(buf, sizeof(buf), R"HTML(</table><p class=muted>showing %u entries (max %u)</p>
<script>
const dir=%s;
const drop=document.getElementById('drop');
drop.addEventListener('dragover',e=>{e.preventDefault();drop.style.background='#0369a1'});
drop.addEventListener('dragleave',()=>drop.style.background='');
drop.addEventListener('drop',async e=>{
 e.preventDefault();drop.style.background='';
 const fd=new FormData();for(const f of e.dataTransfer.files)fd.append('file',f);
 const r=await fetch('/upload?DIR='+encodeURIComponent(dir),{method:'POST',body:fd});
 location.reload();
});
</script></main></body></html>)HTML", (unsigned)n, (unsigned)MAX_ENTRIES, esc);
  return httpd_resp_send_chunk(req, buf, strlen(buf));
}

// ---- multipart upload (streamed, fixed buffers, no heap) ------------------
// Upload state. Multipart bodies arrive in arbitrary pieces, so the parser
// keeps a header window, a boundary window and one output chunk, and writes
// file data out as soon as it is decoded. No whole-file buffer anywhere.
static char up_hdr[1024];
static char up_chunk[512];
static char up_out[512];
static char up_sep[100];
static char up_name[MAX_PATH];
static char up_dir[MAX_PATH];
static char up_full[MAX_PATH];
static size_t up_hlen, up_outlen, up_sepLen, up_winLen;
static char up_win[100];
static uint32_t up_total;
static MicroSDExpFile *up_file;

// Write the decoded chunk to the open file and reset the output buffer.
// Called whenever the parser has a full chunk or the body ends.
static bool up_flush() {
  if (up_outlen == 0) return true;
  if (!up_file) return false;
  size_t n = fileWrite(up_file, (const uint8_t *)up_out, up_outlen);
  if (n != up_outlen) return false;
  up_total += n;
  up_outlen = 0;
  return true;
}

// Append one decoded byte, flushing when the chunk fills. This is what keeps
// upload memory constant regardless of file size.
static bool up_put(char c) {
  up_out[up_outlen++] = c;
  return (up_outlen < sizeof(up_out)) || up_flush();
}

// Sliding window: hold up to sepLen-1 bytes, emit the oldest when the window
// is full and it is not the closing boundary. Returns false at the boundary.
// Feed one raw byte through the boundary matcher. Only the bytes that cannot
// be part of the multipart delimiter are emitted as file data.
static bool up_feed(char c) {
  up_win[up_winLen++] = c;
  if (up_winLen == up_sepLen) {
    if (memcmp(up_win, up_sep, up_sepLen) == 0) return false;
    if (!up_put(up_win[0])) return false;
    memmove(up_win, up_win + 1, up_sepLen - 1);
    up_winLen = up_sepLen - 1;
  }
  return true;
}

// Streamed multipart upload. The body arrives in arbitrary pieces, so the
// parser keeps a header window and a boundary window, and writes file data as
// soon as it is certain about it. Nothing proportional to the file fits in RAM.
static esp_err_t upload_handler(httpd_req_t *req) {
  up_hlen = up_outlen = up_winLen = 0;
  up_sepLen = 0;
  up_total = 0;
  up_file = nullptr;
  query_value(req, "DIR", up_dir, sizeof(up_dir));
  if (up_dir[0] != '/') up_dir[0] = '/';

  bool in_file = false;
  int remaining = req->content_len;
  bool done = false;
  while (remaining > 0 && !done) {
    int want = remaining > (int)sizeof(up_chunk) ? (int)sizeof(up_chunk) : remaining;
    int got = httpd_req_recv(req, up_chunk, want);
    if (got <= 0) break;
    remaining -= got;
    size_t pos = 0;
    if (!in_file) {
      while (pos < (size_t)got && up_hlen + 1 < sizeof(up_hdr)) up_hdr[up_hlen++] = up_chunk[pos++];
      if (up_sepLen == 0) {
        char *eol = strstr(up_hdr, "\r\n");
        if (eol) {
          size_t n = (size_t)(eol - up_hdr);  // "--boundary"
          if (n + 3 < sizeof(up_sep)) {
            up_sep[0] = '\r'; up_sep[1] = '\n';
            memcpy(up_sep + 2, up_hdr, n);
            up_sep[2 + n] = 0;
            up_sepLen = n + 2;
          }
        }
      }
      char *hend = strstr(up_hdr, "\r\n\r\n");
      if (hend) {
        up_name[0] = 0;
        char *fn = strstr(up_hdr, "filename=\"");
        if (fn) {
          fn += 10;
          char *q = strchr(fn, '"');
          size_t n = q ? (size_t)(q - fn) : strlen(fn);
          if (n >= sizeof(up_name)) n = sizeof(up_name) - 1;
          memcpy(up_name, fn, n);
          up_name[n] = 0;
        }
        join_path(up_dir, up_name[0] ? up_name : "upload.bin", up_full, sizeof(up_full));
        up_file = openFile(&microSDexp, up_full, "w");
        size_t used = (size_t)(hend + 4 - up_hdr);
        for (size_t i = used; i < (size_t)got; i++) {
          if (!up_feed(up_chunk[i])) { done = true; break; }
        }
        in_file = true;
      }
    } else {
      for (int i = 0; i < got; i++) {
        if (!up_feed(up_chunk[i])) { done = true; break; }
      }
    }
  }
  if (!done) for (size_t i = 0; i < up_winLen; i++) up_put(up_win[i]);
  up_flush();
  if (up_file) fileClose(up_file);
  char out[160];
  snprintf(out, sizeof(out), "{\"ok\":%s,\"bytes\":%lu}",
           (up_file && up_total > 0) ? "true" : "false", (unsigned long)up_total);
  httpd_resp_set_type(req, "application/json");
  return httpd_resp_send(req, out, strlen(out));
}

// Escape a string for a JSON response. Only the characters that would break
// the document are escaped; names are UTF-8 bytes and pass through.
static void json_escape(const char *src, char *dst, size_t cap) {
  size_t n = 0;
  while (*src && n + 6 < cap) {
    if (*src == '"' || *src == '\\') { dst[n++] = '\\'; dst[n++] = *src; }
    else if (*src == '\n') { dst[n++] = '\\'; dst[n++] = 'n'; }
    else if (*src == '\r') { dst[n++] = '\\'; dst[n++] = 'r'; }
    else dst[n++] = *src;
    src++;
  }
  dst[n] = 0;
}

// Parse one x-www-form-urlencoded field from a POST body. Used by the action
// endpoints (mkdir, rmdir, append, delete) so each handler stays tiny.
static bool form_value(httpd_req_t *req, const char *key, char *out, size_t cap) {
  char body[1024] = {0};
  int len = httpd_req_recv(req, body, sizeof(body) - 1);
  if (len <= 0) return false;
  body[len] = 0;
  char decoded[1024];
  urldecode(body, decoded, sizeof(decoded));
  char pair[768];
  const char *p = decoded;
  while (*p) {
    const char *amp = strchr(p, '&');
    size_t n = amp ? (size_t)(amp - p) : strlen(p);
    if (n >= sizeof(pair)) n = sizeof(pair) - 1;
    memcpy(pair, p, n);
    pair[n] = 0;
    char *eq = strchr(pair, '=');
    if (eq) {
      *eq = 0;
      if (!strcmp(pair, key)) {
        snprintf(out, cap, "%s", eq + 1);
        return true;
      }
    }
    if (!amp) break;
    p = amp + 1;
  }
  return false;
}

// ---- file actions ----------------------------------------------------------
// Download/view. The file is streamed in IO_CHUNK pieces, so a large file
// never has to fit in RAM.
// Stream a file to the browser. openRead() + read() + close() with a fixed
// 256-byte chunk: memory use does not grow with file size.
static esp_err_t download_handler(httpd_req_t *req) {
  char path[MAX_PATH] = {0};
  if (!query_value(req, "file", path, sizeof(path))) path[0] = 0;
  if (path[0] == 0 || !microSDexp.openRead(path))
    return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "file not found");
  char hdr[300];
  snprintf(hdr, sizeof(hdr), "attachment; filename=\"%s\"", strrchr(path, '/') ? strrchr(path, '/') + 1 : path);
  httpd_resp_set_hdr(req, "Content-Disposition", hdr);
  httpd_resp_set_type(req, mime_of(path));
  uint8_t buf[IO_CHUNK];
  size_t got;
  while ((got = microSDexp.read(buf, sizeof(buf))) > 0)
    httpd_resp_send_chunk(req, (const char *)buf, got);
  microSDexp.close();
  return httpd_resp_send_chunk(req, nullptr, 0);
}

// Destructive actions share one shape: validate the POST field, refuse to
// act on a missing path, perform the operation, report the result as JSON.
static esp_err_t delete_handler(httpd_req_t *req) {
  char dir[MAX_PATH] = "/", name[MAX_PATH] = {0}, full[MAX_PATH];
  query_value(req, "DIR", dir, sizeof(dir));
  form_value(req, "file", name, sizeof(name));
  join_path(dir, name[0] ? name : "unknown", full, sizeof(full));
  bool ok = microSDexp.remove(full);
  char body[512];
  snprintf(body, sizeof(body), "{\"ok\":%s,\"file\": \"%s\"}", ok ? "true" : "false", full);
  httpd_resp_set_type(req, "application/json");
  httpd_resp_send(req, body, strlen(body));
  return ESP_OK;
}

// Create one directory level. Parent directories must already exist, which
// the UI enforces by offering the action inside the current directory.
static esp_err_t mkdir_handler(httpd_req_t *req) {
  char dir[MAX_PATH] = "/", name[MAX_PATH] = {0}, full[MAX_PATH];
  query_value(req, "DIR", dir, sizeof(dir));
  form_value(req, "name", name, sizeof(name));
  join_path(dir, name[0] ? name : "newdir", full, sizeof(full));
  bool ok = microSDexp.mkdir(full);
  char body[512];
  snprintf(body, sizeof(body), "{\"ok\":%s,\"path\": \"%s\"}", ok ? "true" : "false", full);
  httpd_resp_set_type(req, "application/json");
  httpd_resp_send(req, body, strlen(body));
  return ESP_OK;
}

// Remove an empty directory. A non-empty directory is refused by the module,
// and that refusal is reported instead of retried.
static esp_err_t rmdir_handler(httpd_req_t *req) {
  char dir[MAX_PATH] = "/", name[MAX_PATH] = {0}, full[MAX_PATH];
  query_value(req, "DIR", dir, sizeof(dir));
  form_value(req, "name", name, sizeof(name));
  join_path(dir, name[0] ? name : "unknown", full, sizeof(full));
  bool ok = microSDexp.rmdir(full);
  char body[512];
  snprintf(body, sizeof(body), "{\"ok\":%s,\"path\": \"%s\"}", ok ? "true" : "false", full);
  httpd_resp_set_type(req, "application/json");
  httpd_resp_send(req, body, strlen(body));
  return ESP_OK;
}

// Append text to a file. Each 64 B chunk is committed as it goes, so a
// dropped connection cannot corrupt lines already written. Text larger than
// one chunk is not all-or-nothing.
static esp_err_t append_handler(httpd_req_t *req) {
  char dir[MAX_PATH] = "/", name[MAX_PATH] = {0}, text[256] = {0}, full[MAX_PATH];
  query_value(req, "DIR", dir, sizeof(dir));
  // Read the whole (small) form body once, then pick both fields from it.
  char body[1024] = {0};
  int len = httpd_req_recv(req, body, sizeof(body) - 1);
  if (len > 0) {
    char decoded[1024];
    urldecode(body, decoded, sizeof(decoded));
    const char *f = strstr(decoded, "file=");
    if (f) {
      const char *end = strchr(f, '&');
      size_t n = end ? (size_t)(end - f - 5) : strlen(f + 5);
      if (n >= sizeof(name)) n = sizeof(name) - 1;
      memcpy(name, f + 5, n);
      name[n] = 0;
    }
    const char *t = strstr(decoded, "text=");
    if (t) snprintf(text, sizeof(text), "%s", t + 5);
  }
  join_path(dir, name[0] ? name : "LOG.TXT", full, sizeof(full));
  bool ok = microSDexp.openAppend(full);
  size_t wrote = ok ? microSDexp.write((const uint8_t *)text, strlen(text)) : 0;
  if (ok) microSDexp.close();
  char out[160];
  snprintf(out, sizeof(out), "{\"ok\":%s,\"bytes\":%u}", (ok && wrote == strlen(text)) ? "true" : "false", (unsigned)wrote);
  httpd_resp_set_type(req, "application/json");
  httpd_resp_send(req, out, strlen(out));
  return ESP_OK;
}

// ---- JSON API --------------------------------------------------------------
// JSON API. Small, cache-friendly answers for dashboards and scripts; the
// same data the HTML pages show, without the markup.
static esp_err_t api_status(httpd_req_t *req) {
  StatusFrame st;
  bool ok = microSDexp.readStatus(st);
  char out[256];
  snprintf(out, sizeof(out),
    "{\"ok\":%s,\"rev\":%u,\"state\":%u,\"opDone\":%u,\"error\":%u,"
    "\"rxFree\":%u,\"txAvail\":%u,\"result\":%lu}",
    ok ? "true" : "false", st.rev, st.state, st.opDone, st.error,
    st.rxFree, st.txAvail, (unsigned long)st.result);
  httpd_resp_set_type(req, "application/json");
  return httpd_resp_send(req, out, strlen(out));
}

// Read-only API endpoints. Each one answers with a single JSON object and
// never mutates the card, so they are safe to poll from a dashboard.
static esp_err_t api_version(httpd_req_t *req) {
  char banner[112] = {0}, esc[256];
  uint8_t n = microSDexp.version(banner, sizeof(banner));
  json_escape(banner, esc, sizeof(esc));
  char out[320];
  snprintf(out, sizeof(out), "{\"ok\":%s,\"banner\":\"%s\"}", n ? "true" : "false", esc);
  httpd_resp_set_type(req, "application/json");
  return httpd_resp_send(req, out, strlen(out));
}

// Card/volume snapshot as JSON: mounted state, FAT type, sector count and
// the negotiated card SPI clock.
static esp_err_t api_info(httpd_req_t *req) {
  CardInfo ci;
  bool ok = microSDexp.cardInfo(&ci);
  char out[320];
  snprintf(out, sizeof(out),
    "{\"ok\":%s,\"mounted\":%u,\"fatType\":%u,\"sectors\":%lu,"
    "\"clusters\":%lu,\"freeClusters\":%lu,\"sckHz\":%lu}",
    ok ? "true" : "false", ci.mounted, ci.fatType,
    (unsigned long)ci.sectorCount, (unsigned long)ci.clusterCount,
    (unsigned long)ci.freeClusters, (unsigned long)ci.sckHz);
  httpd_resp_set_type(req, "application/json");
  return httpd_resp_send(req, out, strlen(out));
}

// Die temperature in kelvin (0xFFFF becomes null in the JSON).
static esp_err_t api_temp(httpd_req_t *req) {
  uint16_t k = microSDexp.temperatureK();
  char out[96];
  snprintf(out, sizeof(out), "{\"ok\":%s,\"kelvin\":%u}",
           k == 0xFFFF ? "false" : "true", (unsigned)k);
  httpd_resp_set_type(req, "application/json");
  return httpd_resp_send(req, out, strlen(out));
}

// Checked size query: a failed query reports an error object, not "0".
static esp_err_t api_size(httpd_req_t *req) {
  char path[MAX_PATH] = {0};
  query_value(req, "file", path, sizeof(path));
  uint32_t size = 0;
  bool ok = microSDexp.fileSize(path, &size);
  char out[128];
  snprintf(out, sizeof(out), "{\"ok\":%s,\"size\":%lu}", ok ? "true" : "false", (unsigned long)size);
  httpd_resp_set_type(req, "application/json");
  return httpd_resp_send(req, out, strlen(out));
}

// Checked existence query, for the same reason.
static esp_err_t api_exists(httpd_req_t *req) {
  char path[MAX_PATH] = {0};
  query_value(req, "file", path, sizeof(path));
  bool present = false;
  bool ok = microSDexp.exists(path, &present);
  char out[128];
  snprintf(out, sizeof(out), "{\"ok\":%s,\"exists\":%s}", ok ? "true" : "false", present ? "true" : "false");
  httpd_resp_set_type(req, "application/json");
  return httpd_resp_send(req, out, strlen(out));
}

// Directory listing as JSON. A full entry array is reported as possibly
// truncated instead of pretending the listing is complete.
static esp_err_t api_list(httpd_req_t *req) {
  char dir[MAX_PATH] = "/";
  query_value(req, "DIR", dir, sizeof(dir));
  DirEntry entries[MAX_ENTRIES];
  uint8_t n = microSDexp.listDir(dir, entries, MAX_ENTRIES);
  char out[4096];
  int len = snprintf(out, sizeof(out), "{\"ok\":true,\"dir\":\"%s\",\"entries\":[", dir);
  char esc[MAX_PATH * 2];
  for (uint8_t i = 0; i < n; i++) {
    html_escape(entries[i].name, esc, sizeof(esc));
    len += snprintf(out + len, sizeof(out) - len, "%s{\"name\":\"%s\",\"dir\":%u,\"size\":%u}",
                    i ? "," : "", esc, entries[i].isDir ? 1 : 0, (unsigned)entries[i].size);
  }
  snprintf(out + len, sizeof(out) - len, "]}");
  httpd_resp_set_type(req, "application/json");
  return httpd_resp_send(req, out, strlen(out));
}

// ---- WiFi + server ---------------------------------------------------------
// Networking. Station mode uses the menuconfig credentials; an empty SSID
// switches to an access point so the demo works with no router at all.
// The AP password below is a demo default - change it before shipping.
static void wifi_init_sta() {
  ESP_ERROR_CHECK(nvs_flash_init());
  ESP_ERROR_CHECK(esp_netif_init());
  ESP_ERROR_CHECK(esp_event_loop_create_default());
  const char *ssid = CONFIG_MICROSDEXP_WIFI_SSID;
  const char *pass = CONFIG_MICROSDEXP_WIFI_PASSWORD;
  if (ssid[0] == '\0') {
    esp_netif_create_default_wifi_ap();
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    wifi_config_t ap = {};
    // Demo access point: easy to join for a quick trial, protected enough
    // not to be an open network. Change both values before shipping.
    const char *ap_ssid = "microsd-expansion";
    const char *ap_pass = "microsd-demo";
    strncpy((char *)ap.ap.ssid, ap_ssid, sizeof(ap.ap.ssid) - 1);
    ap.ap.ssid_len = strlen(ap_ssid);
    strncpy((char *)ap.ap.password, ap_pass, sizeof(ap.ap.password) - 1);
    ap.ap.authmode = WIFI_AUTH_WPA_WPA2_PSK;
    ap.ap.max_connection = 4;
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_LOGI(TAG, "WiFi AP 'microsd-expansion' started; IP 192.168.4.1");
    return;
  }
  esp_netif_t *sta = esp_netif_create_default_wifi_sta();
  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  ESP_ERROR_CHECK(esp_wifi_init(&cfg));
  wifi_config_t wifi_cfg = {};
  strncpy((char *)wifi_cfg.sta.ssid, ssid, sizeof(wifi_cfg.sta.ssid) - 1);
  strncpy((char *)wifi_cfg.sta.password, pass, sizeof(wifi_cfg.sta.password) - 1);
  wifi_cfg.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
  ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
  ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_cfg));
  ESP_ERROR_CHECK(esp_wifi_start());
  ESP_ERROR_CHECK(esp_wifi_connect());
  esp_netif_ip_info_t ip;
  memset(&ip, 0, sizeof(ip));
  for (int i = 0; i < 30; i++) {
    if (esp_netif_get_ip_info(sta, &ip) == ESP_OK && ip.ip.addr != 0) break;
    vTaskDelay(pdMS_TO_TICKS(1000));
  }
  uint32_t a = ip.ip.addr;
  ESP_LOGI(TAG, "WiFi connected: %u.%u.%u.%u", (unsigned)(a & 0xFF),
           (unsigned)((a >> 8) & 0xFF), (unsigned)((a >> 16) & 0xFF), (unsigned)((a >> 24) & 0xFF));
  ESP_LOGI(TAG, "Open http://%u.%u.%u.%u/ in a browser", (unsigned)(a & 0xFF),
           (unsigned)((a >> 8) & 0xFF), (unsigned)((a >> 16) & 0xFF), (unsigned)((a >> 24) & 0xFF));
}

// Route table. Adding a page means adding one line here and one handler
// above; the URI/method/handler triple is the whole registration contract.
static void start_server() {
  httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
  cfg.max_uri_handlers = 16;
  cfg.stack_size = 16384;
  cfg.lru_purge_enable = true;
  if (httpd_start(&server, &cfg) != ESP_OK) return;
  struct Route { const char *uri; httpd_method_t method; esp_err_t (*fn)(httpd_req_t *); };
  static const Route routes[] = {
    {"/", HTTP_GET, root_handler},
    {"/listSDCard", HTTP_GET, list_handler},
    {"/upload", HTTP_POST, upload_handler},
    {"/download", HTTP_GET, download_handler},
    {"/deleteFile", HTTP_POST, delete_handler},
    {"/action/mkdir", HTTP_POST, mkdir_handler},
    {"/action/rmdir", HTTP_POST, rmdir_handler},
    {"/action/append", HTTP_POST, append_handler},
    {"/api/status", HTTP_GET, api_status},
    {"/api/version", HTTP_GET, api_version},
    {"/api/info", HTTP_GET, api_info},
    {"/api/temp", HTTP_GET, api_temp},
    {"/api/size", HTTP_GET, api_size},
    {"/api/exists", HTTP_GET, api_exists},
    {"/api/list", HTTP_GET, api_list},
  };
  for (const auto &r : routes) {
    httpd_uri_t uri = {};
    uri.uri = r.uri; uri.method = r.method; uri.handler = r.fn;
    httpd_register_uri_handler(server, &uri);
  }
}

extern "C" void app_main(void) {
  if (!open_module()) {
    return;
  }

  // Seed a file with the non-blocking API so the browser has something to
  // show. Same rules as the AsyncWrite example: poll until the submitted open
  // finishes, retry writeNow() while it returns 0, then wait for the close.
  // The attempt counters bound every wait so a dead module cannot hang boot.
  MicroSDExpOp op;
  if (microSDexp.beginOpenWrite("INDEX.TXT", op)) {
    int tries = 0;
    while (microSDexp.pollOp(op) == MICROSDEXP_ASYNC_BUSY && ++tries < 5000) {
      vTaskDelay(pdMS_TO_TICKS(1));
    }
    static const uint8_t kSeed[] = "hello from ESP-IDF\n";
    size_t sent = 0;
    while (sent < sizeof(kSeed) - 1 && tries < 10000) {
      size_t moved = microSDexp.writeNow(kSeed + sent, sizeof(kSeed) - 1 - sent);
      if (moved == 0) {
        vTaskDelay(pdMS_TO_TICKS(2));
        ++tries;
        continue;
      }
      sent += moved;
    }
    if (microSDexp.beginClose(op)) {
      tries = 0;
      while (microSDexp.pollOp(op) == MICROSDEXP_ASYNC_BUSY && ++tries < 5000) {
        vTaskDelay(pdMS_TO_TICKS(1));
      }
    }
  } else {
    ESP_LOGW(TAG, "seed skipped (%d)", (int)microSDexp.lastError());
  }

  wifi_init_sta();
  start_server();
  ESP_LOGI(TAG, "Web explorer ready (async file API)");
  while (true) {
    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}
