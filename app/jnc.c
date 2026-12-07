// J-Novel Club for CrossPoint, as a dessen app (app.bin).
//
// Firmware with dessen runs this instead of device.json; other firmware ignores
// app.bin and keeps using device.json. Both share config.json (written by the
// web card in plugin.js, or by this app's own sign-in) and token.json.
//
// No libc: everything below is freestanding C on top of the dsn_* calls.
#include "dessen.h"

#define JNC_BASE "https://labs.j-novel.club"
#define DEST_DIR "/J-Novel Club"

#define RESP_CAP 24576  // one HTTP response body (library page or volume)
#define MAX_ROWS 10     // volumes per page, before the screen limits it

// ---------------------------------------------------------------- strings

static int slen(const char *s) {
  int n = 0;
  while (s[n]) n++;
  return n;
}

static int seq(const char *a, const char *b) {
  while (*a && *a == *b) a++, b++;
  return *a == *b;
}

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

static int seqi_n(const char *a, int n, const char *b) {
  for (int i = 0; i < n; i++)
    if (!b[i] || lower((unsigned char)a[i]) != lower((unsigned char)b[i])) return 0;
  return b[n] == 0;
}

// Copies at most cap-1 bytes without cutting a UTF-8 sequence.
static void scopy(char *dst, int cap, const char *src, int n) {
  if (n > cap - 1) {
    n = cap - 1;
    while (n > 0 && ((unsigned char)src[n] & 0xC0) == 0x80) n--;
  }
  for (int i = 0; i < n; i++) dst[i] = src[i];
  dst[n] = 0;
}

typedef struct {
  char *p;
  int n, cap, overflow;
} Sb;

static void sb_init(Sb *b, char *p, int cap) {
  b->p = p, b->n = 0, b->cap = cap, b->overflow = 0;
  p[0] = 0;
}

static void sb_addn(Sb *b, const char *s, int n) {
  if (b->n + n >= b->cap) {
    b->overflow = 1;
    return;
  }
  for (int i = 0; i < n; i++) b->p[b->n++] = s[i];
  b->p[b->n] = 0;
}

static void sb_add(Sb *b, const char *s) { sb_addn(b, s, slen(s)); }

static void sb_int(Sb *b, int v) {
  char t[12];
  int n = 0;
  if (v < 0) sb_addn(b, "-", 1), v = -v;
  do t[n++] = (char)('0' + v % 10), v /= 10;
  while (v);
  while (n) sb_addn(b, &t[--n], 1);
}

// JSON string body (no quotes): escapes quotes, backslashes and control bytes.
static void sb_json(Sb *b, const char *s) {
  static const char hex[] = "0123456789abcdef";
  for (; *s; s++) {
    unsigned char c = (unsigned char)*s;
    if (c == '"' || c == '\\') {
      char e[2] = {'\\', (char)c};
      sb_addn(b, e, 2);
    } else if (c < 0x20) {
      char e[6] = {'\\', 'u', '0', '0', hex[c >> 4], hex[c & 15]};
      sb_addn(b, e, 6);
    } else {
      sb_addn(b, (const char *)&c, 1);
    }
  }
}

// ---------------------------------------------------------------- JSON
// A cursor over a JSON text that never copies it: find values by key or
// index, skip the rest. Enough for J-Novel Club's responses and config.json.

static int jws(const char *s, int n, int i) {
  while (i < n && (s[i] == ' ' || s[i] == '\n' || s[i] == '\r' || s[i] == '\t')) i++;
  return i;
}

// Index just past the value at i, or -1 on malformed input.
static int jskip(const char *s, int n, int i) {
  i = jws(s, n, i);
  if (i >= n) return -1;
  if (s[i] == '"') {
    for (i++; i < n; i++) {
      if (s[i] == '\\') i++;
      else if (s[i] == '"') return i + 1;
    }
    return -1;
  }
  if (s[i] == '{' || s[i] == '[') {
    int depth = 0;
    for (; i < n; i++) {
      char c = s[i];
      if (c == '"') {
        i = jskip(s, n, i);
        if (i < 0) return -1;
        i--;
      } else if (c == '{' || c == '[') {
        depth++;
      } else if (c == '}' || c == ']') {
        if (--depth == 0) return i + 1;
      }
    }
    return -1;
  }
  while (i < n && s[i] != ',' && s[i] != '}' && s[i] != ']' && s[i] != ' ' && s[i] != '\n' && s[i] != '\r' &&
         s[i] != '\t')
    i++;
  return i;
}

// Value of `key` in the object at i, or -1.
static int jkey(const char *s, int n, int i, const char *key, int keyLen) {
  i = jws(s, n, i);
  if (i >= n || s[i] != '{') return -1;
  i = jws(s, n, i + 1);
  while (i < n && s[i] == '"') {
    int k = i + 1, e = jskip(s, n, i);
    if (e < 0) return -1;
    int klen = e - 1 - k;
    i = jws(s, n, e);
    if (i >= n || s[i] != ':') return -1;
    int v = jws(s, n, i + 1);
    if (klen == keyLen) {
      int same = 1;
      for (int j = 0; j < klen; j++)
        if (s[k + j] != key[j]) same = 0;
      if (same) return v;
    }
    i = jskip(s, n, v);
    if (i < 0) return -1;
    i = jws(s, n, i);
    if (i < n && s[i] == ',') i = jws(s, n, i + 1);
  }
  return -1;
}

// Element `idx` of the array at i, or -1.
static int jidx(const char *s, int n, int i, int idx) {
  i = jws(s, n, i);
  if (i >= n || s[i] != '[') return -1;
  i = jws(s, n, i + 1);
  for (int k = 0; i < n && s[i] != ']'; k++) {
    if (k == idx) return i;
    i = jskip(s, n, i);
    if (i < 0) return -1;
    i = jws(s, n, i);
    if (i < n && s[i] == ',') i = jws(s, n, i + 1);
  }
  return -1;
}

// Dotted path such as "volume.title" or "downloads.0.link".
static int jpath(const char *s, int n, int i, const char *path) {
  while (i >= 0 && *path) {
    int len = 0;
    while (path[len] && path[len] != '.') len++;
    int num = len > 0, v = 0;
    for (int j = 0; j < len; j++) {
      if (path[j] < '0' || path[j] > '9') num = 0;
      v = v * 10 + (path[j] - '0');
    }
    i = num && jws(s, n, i) < n && s[jws(s, n, i)] == '[' ? jidx(s, n, i, v) : jkey(s, n, i, path, len);
    path += len;
    if (*path == '.') path++;
  }
  return i;
}

static int hexv(int c) {
  return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

static int put_utf8(char *o, int cap, int n, unsigned cp) {
  char t[4];
  int k;
  if (cp < 0x80) t[0] = (char)cp, k = 1;
  else if (cp < 0x800) t[0] = (char)(0xC0 | cp >> 6), t[1] = (char)(0x80 | (cp & 63)), k = 2;
  else if (cp < 0x10000)
    t[0] = (char)(0xE0 | cp >> 12), t[1] = (char)(0x80 | (cp >> 6 & 63)), t[2] = (char)(0x80 | (cp & 63)), k = 3;
  else
    t[0] = (char)(0xF0 | cp >> 18), t[1] = (char)(0x80 | (cp >> 12 & 63)), t[2] = (char)(0x80 | (cp >> 6 & 63)),
    t[3] = (char)(0x80 | (cp & 63)), k = 4;
  if (n + k >= cap) return n;
  for (int j = 0; j < k; j++) o[n++] = t[j];
  return n;
}

// Decodes the string at i into out. Returns its length, or -1 if not a string.
static int jstr(const char *s, int n, int i, char *out, int cap) {
  int o = 0;
  out[0] = 0;
  if (i < 0) return -1;
  i = jws(s, n, i);
  if (i >= n || s[i] != '"') return -1;
  for (i++; i < n && s[i] != '"'; i++) {
    char c = s[i];
    if (c != '\\') {
      if (o + 1 < cap) out[o++] = c;
      continue;
    }
    if (++i >= n) break;
    c = s[i];
    if (c == 'u' && i + 4 < n) {
      unsigned cp = 0;
      for (int j = 1; j <= 4; j++) cp = cp << 4 | (unsigned)(hexv(s[i + j]) & 15);
      i += 4;
      if (cp >= 0xD800 && cp < 0xDC00 && i + 6 < n && s[i + 1] == '\\' && s[i + 2] == 'u') {
        unsigned lo = 0;
        for (int j = 3; j <= 6; j++) lo = lo << 4 | (unsigned)(hexv(s[i + j]) & 15);
        if (lo >= 0xDC00 && lo < 0xE000) cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00), i += 6;
      }
      o = put_utf8(out, cap, o, cp);
    } else {
      char d = c == 'n' ? ' ' : c == 't' ? ' ' : c == 'r' ? ' ' : c == 'b' || c == 'f' ? ' ' : c;
      if (o + 1 < cap) out[o++] = d;
    }
  }
  // Never end on half a UTF-8 sequence when cut short.
  if (o >= cap - 1) {
    while (o > 0 && ((unsigned char)out[o - 1] & 0xC0) == 0x80) o--;
    if (o > 0 && ((unsigned char)out[o - 1] & 0xC0) == 0xC0) o--;
  }
  out[o] = 0;
  return o;
}

static int jbool(const char *s, int n, int i) {
  if (i < 0) return -1;
  i = jws(s, n, i);
  if (i + 4 <= n && s[i] == 't') return 1;
  if (i + 5 <= n && s[i] == 'f') return 0;
  return -1;
}

// ---------------------------------------------------------------- state

typedef struct {
  char email[128], password[128];
  char server[160], optimizer_key[96], use_server[4];
  char api_base[160], server_key[96];
} Config;

typedef struct {
  char id[40];
  char title[160];
  char sub[96];
  char status[16];
  uint8_t onReader;
} Row;

static Config cfg;
static char token[128];
static char appDir[96];
static char destDir[32] = DEST_DIR;
static int haveDestDir;
static int wifiReady;

static unsigned char resp[RESP_CAP];
static const char *body;  // into resp, after the status and headers
static int bodyLen;

// Screen state. The series list has two action rows above the series; a
// series' volume list has none. `sel` counts the action rows first.
enum { SERIES, VOLUMES };
static int mode = SERIES, curSeries, seriesSkip, seriesSel;
static Row rows[MAX_ROWS];
static int rowCount, skip, limit, total, sel;
static char status[200];

static int W, H, gutter, hintH, titleLh, bodyLh, smallLh;

static void set_status(const char *a, const char *b) {
  Sb s;
  sb_init(&s, status, sizeof status);
  sb_add(&s, a);
  if (b) sb_add(&s, b);
}

static int viaServer(void) { return cfg.api_base[0] && !seq(cfg.api_base, JNC_BASE); }

// ---------------------------------------------------------------- files

static void app_path(char *out, int cap, const char *leaf) {
  Sb s;
  sb_init(&s, out, cap);
  sb_add(&s, appDir);
  sb_add(&s, "/");
  sb_add(&s, leaf);
}

#define CFG_FIELD(name) {#name, cfg.name, sizeof cfg.name}

static void load_config(void) {
  struct {
    const char *key;
    char *dst;
    int cap;
  } fields[] = {CFG_FIELD(email),     CFG_FIELD(password), CFG_FIELD(server),    CFG_FIELD(optimizer_key),
                CFG_FIELD(use_server), CFG_FIELD(api_base), CFG_FIELD(server_key)};
  char path[128];
  app_path(path, sizeof path, "config.json");
  int n = dsn_fs_read(path, slen(path), resp, RESP_CAP);
  const char *s = (const char *)resp;
  for (unsigned f = 0; f < sizeof fields / sizeof fields[0]; f++) {
    fields[f].dst[0] = 0;
    if (n > 0) jstr(s, n, jkey(s, n, 0, fields[f].key, slen(fields[f].key)), fields[f].dst, fields[f].cap);
  }
  // Settings saved before api_base existed: derive it the way plugin.js does.
  if (!cfg.api_base[0]) {
    int on = seq(cfg.use_server, "on") || (!cfg.use_server[0] && cfg.server[0]);
    scopy(cfg.api_base, sizeof cfg.api_base, on && cfg.server[0] ? cfg.server : JNC_BASE,
          slen(on && cfg.server[0] ? cfg.server : JNC_BASE));
    if (on) scopy(cfg.server_key, sizeof cfg.server_key, cfg.optimizer_key, slen(cfg.optimizer_key));
  }
}

static int save_config(void) {
  char path[128];
  Sb s;
  sb_init(&s, (char *)resp, RESP_CAP);
  const char *keys[] = {"email", "password", "server", "optimizer_key", "use_server", "api_base", "server_key"};
  const char *vals[] = {cfg.email,      cfg.password, cfg.server, cfg.optimizer_key,
                        cfg.use_server[0] ? cfg.use_server : "off", cfg.api_base, cfg.server_key};
  sb_add(&s, "{");
  for (int i = 0; i < 7; i++) {
    sb_add(&s, i ? ",\"" : "\"");
    sb_add(&s, keys[i]);
    sb_add(&s, "\":\"");
    sb_json(&s, vals[i]);
    sb_add(&s, "\"");
  }
  sb_add(&s, "}");
  app_path(path, sizeof path, "config.json");
  return dsn_fs_write(path, slen(path), resp, s.n);
}

static void load_token(void) {
  char path[128];
  app_path(path, sizeof path, "token.json");
  int n = dsn_fs_read(path, slen(path), resp, RESP_CAP);
  token[0] = 0;
  if (n > 0) jstr((const char *)resp, n, jkey((const char *)resp, n, 0, "id", 2), token, sizeof token);
}

static void save_token(void) {
  char path[128], buf[200];
  Sb s;
  sb_init(&s, buf, sizeof buf);
  sb_add(&s, "{\"id\":\"");
  sb_json(&s, token);
  sb_add(&s, "\"}");
  app_path(path, sizeof path, "token.json");
  if (token[0]) dsn_fs_write(path, slen(path), buf, s.n);
  else dsn_fs_delete(path, slen(path));
}

// ---------------------------------------------------------------- drawing

static void hints(const char *back, const char *confirm) {
  char buf[96];
  Sb s;
  sb_init(&s, buf, sizeof buf);
  sb_add(&s, back);
  sb_add(&s, "\n");
  sb_add(&s, confirm);
  sb_add(&s, "\nUp\nDown");
  dsn_button_hints(buf, s.n);
}

static void text(int x, int y, int w, int lh, const char *s, int font, int align, int lines, int flags) {
  dsn_text_box(x, y, w, lh * lines, s, slen(s), font, align, lines, flags);
}

static int header(const char *title, const char *right) {
  dsn_clear();
  int y = 16;
  int rw = right ? (int)(dsn_measure_text(right, slen(right), DSN_FONT_SMALL, 0) >> 16) : 0;
  text(gutter, y, W - 2 * gutter - rw - 8, titleLh, title, DSN_FONT_TITLE, DSN_ALIGN_LEFT, 1, 0);
  if (right) text(W - gutter - rw, y, rw, titleLh, right, DSN_FONT_SMALL, DSN_ALIGN_RIGHT, 1, 0);
  y += titleLh + 6;
  dsn_line(gutter, y, W - gutter, y, 1, DSN_LIGHT_GRAY);
  y += 8;
  if (status[0]) {
    text(gutter, y, W - 2 * gutter, smallLh, status, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 2, 0);
    y += 2 * smallLh + 4;
  }
  return y;
}

// A full-screen message, drawn before a call that blocks the screen.
static void busy(const char *title, const char *line1, const char *line2) {
  char saved = status[0];
  status[0] = 0;
  int y = header(title, 0) + 24;
  status[0] = saved;
  text(gutter, y, W - 2 * gutter, bodyLh, line1, DSN_FONT_BODY, DSN_ALIGN_LEFT, 4, 0);
  if (line2) text(gutter, y + 4 * bodyLh + 12, W - 2 * gutter, smallLh, line2, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 3, 0);
  hints("", "");
  dsn_refresh();
}

static int rowHeight(void) { return bodyLh + smallLh + 16; }
static int actionHeight(void) { return bodyLh + 16; }
static int actions(void) { return mode == SERIES ? 2 : 0; }

// Cache state, read from library.idx (see the cache section).
static int volCount, seriesCount, cacheLoaded;
static uint32_t builtAt;

static void action_label(int i, char *out, int cap) {
  Sb s;
  sb_init(&s, out, cap);
  if (i == 0) {
    sb_add(&s, "Settings and account");
    return;
  }
  sb_add(&s, cacheLoaded ? "Refresh library" : "Read your library");
  uint32_t now = dsn_time();
  if (cacheLoaded && builtAt && now >= builtAt) {
    uint32_t days = (now - builtAt) / 86400;
    sb_add(&s, " (updated ");
    if (days == 0) sb_add(&s, "today");
    else if (days == 1) sb_add(&s, "yesterday");
    else sb_int(&s, (int)days), sb_add(&s, " days ago");
    sb_add(&s, ")");
  }
}

static char seriesName[96];
static int itemTop[MAX_ROWS + 3];  // y of each item as last drawn, for taps

static void draw_list(void) {
  char right[32], label[96];
  Sb s;
  sb_init(&s, right, sizeof right);
  if (total > limit) {
    sb_add(&s, "Page ");
    sb_int(&s, skip / limit + 1);
    sb_add(&s, "/");
    sb_int(&s, (total + limit - 1) / limit);
  }
  int y = header(mode == VOLUMES ? seriesName : "J-Novel Club", right[0] ? right : 0);
  int n = actions();
  for (int i = 0; i < n; i++) {
    int h = actionHeight();
    itemTop[i] = y;
    if (sel == i) dsn_fill_round(gutter - 12, y + 2, W - 2 * gutter + 24, h - 4, DSN_LIGHT_GRAY, 14, DSN_CORNERS_ALL);
    action_label(i, label, sizeof label);
    text(gutter, y + 8, W - 2 * gutter, bodyLh, label, DSN_FONT_BODY, DSN_ALIGN_LEFT, 1, 0);
    y += h;
  }
  if (n) dsn_line(gutter, y, W - gutter, y, 1, DSN_LIGHT_GRAY);
  int rh = rowHeight();
  if (!rowCount && cacheLoaded)
    text(gutter, y + 16, W - 2 * gutter, bodyLh, "No volumes in your library yet.", DSN_FONT_BODY, DSN_ALIGN_LEFT, 2, 0);
  for (int i = 0; i < rowCount; i++, y += rh) {
    const Row *r = &rows[i];
    itemTop[n + i] = y;
    if (sel == n + i) dsn_fill_round(gutter - 12, y + 4, W - 2 * gutter + 24, rh - 8, DSN_LIGHT_GRAY, 14, DSN_CORNERS_ALL);
    const char *mark = r->onReader ? "On reader" : seq(r->status, "PREORDER") ? "Preorder" : 0;
    int mw = mark ? (int)(dsn_measure_text(mark, slen(mark), DSN_FONT_SMALL, 0) >> 16) + 12 : 0;
    text(gutter, y + 8, W - 2 * gutter - mw, bodyLh, r->title, DSN_FONT_BODY, DSN_ALIGN_LEFT, 1,
         r->onReader ? 0 : DSN_TEXT_BOLD);
    if (r->sub[0]) text(gutter, y + 8 + bodyLh, W - 2 * gutter - mw, smallLh, r->sub, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 1, 0);
    if (mark) text(W - gutter - mw + 12, y + 8, mw - 12, smallLh, mark, DSN_FONT_SMALL, DSN_ALIGN_RIGHT, 1, 0);
  }
  itemTop[n + rowCount] = y;
  if (rowCount && skip + limit < total && sel == n + rowCount - 1)
    text(gutter, H - hintH - smallLh - 8, W - 2 * gutter, smallLh, "Down: next page", DSN_FONT_SMALL,
         DSN_ALIGN_RIGHT, 1, 0);
  const Row *cur = sel >= n && sel < n + rowCount ? &rows[sel - n] : 0;
  hints(mode == SERIES ? "Exit" : "Series", !cur ? "Open" : mode == SERIES ? "Volumes" : cur->onReader ? "Read" : "Download");
  dsn_refresh();
}

// Rows that fit one screen below the action rows, at most MAX_ROWS.
static int rows_per_screen(void) {
  int top = 16 + titleLh + 6 + 8 + 2 * smallLh + 4 + 2 * actionHeight();  // header with a status line
  int n = (H - hintH - smallLh - 16 - top) / rowHeight();
  return n < 1 ? 1 : n > MAX_ROWS ? MAX_ROWS : n;
}

// ---------------------------------------------------------------- network

// Sends one request. Returns the HTTP status (body/bodyLen set) or a DSN_ERR_*.
static int http(const char *method, const char *url, int auth, int optimizer, const char *payload) {
  if (!wifiReady) {
    int w = dsn_wifi_connect();
    if (w < 0) return w == DSN_ERR_UNAVAILABLE ? -100 : w;  // -100: no saved network
    wifiReady = 1;
  }
  char head[1024];
  Sb s;
  sb_init(&s, head, sizeof head);
  sb_add(&s, method);
  sb_add(&s, " ");
  sb_add(&s, url);
  sb_add(&s, "\nAccept: application/json\n");
  if (auth && token[0]) sb_add(&s, "Authorization: Bearer "), sb_add(&s, token), sb_add(&s, "\n");
  if (optimizer && cfg.server_key[0]) sb_add(&s, "X-Optimizer-Key: "), sb_add(&s, cfg.server_key), sb_add(&s, "\n");
  if (payload) sb_add(&s, "Content-Type: application/json\n");
  if (s.overflow) return DSN_ERR_INVALID;
  int n = dsn_net_request(head, s.n, payload ? payload : "", payload ? slen(payload) : 0, resp, RESP_CAP);
  if (n < 0) return n;
  int st = resp[0] << 8 | resp[1], hl = resp[2] << 8 | resp[3];
  body = (const char *)resp + 4 + hl;
  bodyLen = n;
  return st;
}

static void net_error(const char *what, int r) {
  Sb s;
  sb_init(&s, status, sizeof status);
  sb_add(&s, what);
  if (r == -100) sb_add(&s, ": no saved Wi-Fi network. Connect once from Settings, Wi-Fi.");
  else if (r == DSN_ERR_TOO_BIG) sb_add(&s, ": the answer was too large.");
  else if (r == DSN_ERR_IO) sb_add(&s, ": no connection (Wi-Fi, server down, or low memory).");
  else if (r < 0) sb_add(&s, ": request refused by the reader."), sb_int(&s, r);
  else sb_add(&s, ": HTTP "), sb_int(&s, r);
}

// Signs in with config.json's email and password. 1 on success.
static int login(void) {
  if (!cfg.email[0] || !cfg.password[0]) {
    set_status("Not signed in. Open Settings and account to sign in.", 0);
    return 0;
  }
  char payload[400];
  Sb s;
  sb_init(&s, payload, sizeof payload);
  sb_add(&s, "{\"login\":\"");
  sb_json(&s, cfg.email);
  sb_add(&s, "\",\"password\":\"");
  sb_json(&s, cfg.password);
  sb_add(&s, "\",\"slim\":true}");
  int r = http("POST", JNC_BASE "/app/v2/auth/login?format=json", 0, 0, payload);
  if (r == 401 || r == 400) {
    set_status("J-Novel Club rejected this email and password.", 0);
    return 0;
  }
  if (r < 200 || r >= 300) {
    net_error("Sign-in failed", r);
    return 0;
  }
  jstr(body, bodyLen, jkey(body, bodyLen, 0, "id", 2), token, sizeof token);
  if (!token[0]) {
    set_status("Sign-in failed: J-Novel Club sent no token.", 0);
    return 0;
  }
  save_token();
  return 1;
}

static int body_has(const char *word) {
  int n = slen(word);
  for (int i = 0; i + n <= bodyLen; i++) {
    int j = 0;
    while (j < n && body[i + j] == word[j]) j++;
    if (j == n) return 1;
  }
  return 0;
}

// 401 from the optimizer about its own password, not J-Novel Club's token.
static int optimizer_refused(int r) { return r == 401 && body_has("ptimizer"); }

// GET with the bearer token; signs in again once when J-Novel Club refuses it.
static int authed_get(const char *url, int optimizer) {
  if (!token[0] && !login()) return -200;  // status already set
  int r = http("GET", url, 1, optimizer, 0);
  // 410: J-Novel Club's answer to an expired token.
  if ((r == 401 || r == 410) && !(optimizer && optimizer_refused(r))) {
    token[0] = 0;
    if (!login()) return -200;
    r = http("GET", url, 1, optimizer, 0);
  }
  return r;
}

// ---------------------------------------------------------------- library

// Loose name match, so differently sanitised file names still match: ASCII
// letters and digits lowercased, other ASCII and general punctuation dropped.
static int name_key(const char *s, int n, char *out, int cap) {
  int o = 0;
  if (n > 5 && seqi_n(s + n - 5, 5, ".epub")) n -= 5;
  for (int i = 0; i < n && o + 1 < cap; i++) {
    unsigned char c = (unsigned char)s[i];
    if (c < 0x80) {
      if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z')) out[o++] = (char)c;
      else if (c >= 'A' && c <= 'Z') out[o++] = (char)(c + 32);
    } else if (c == 0xE2 && i + 2 < n && (unsigned char)s[i + 1] == 0x80) {
      i += 2;  // U+2000-203F: dashes, quotes, ellipsis
    } else {
      out[o++] = (char)c;
    }
  }
  out[o] = 0;
  return o;
}

// The file name plugin.js uses, so the web page and the reader agree.
static void file_name(const char *title, char *out, int cap) {
  Sb s;
  sb_init(&s, out, cap - 5);
  int space = 0;
  for (const char *p = title; *p && s.n < 180; p++) {
    char c = *p;
    if (c == ':') {
      if (s.n && !space) sb_add(&s, " ");
      sb_add(&s, "-");
      space = 0;
      continue;
    }
    if (c == '\\' || c == '/' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|' ||
        ((unsigned char)c < 0x20 && c != ' '))
      c = '_';
    if (c == ' ') {
      if (!s.n || space) continue;
      space = 1;
    } else {
      space = 0;
    }
    sb_addn(&s, &c, 1);
  }
  while (s.n && (out[s.n - 1] == ' ' || out[s.n - 1] == '.')) out[--s.n] = 0;
  while (s.n && ((unsigned char)out[s.n - 1] & 0xC0) == 0x80) s.n--;  // cut at 180 inside a character
  if (s.n && ((unsigned char)out[s.n - 1] & 0xC0) == 0xC0) s.n--;
  out[s.n] = 0;
  if (!s.n) sb_add(&s, "volume");
  s.cap = cap;
  sb_add(&s, ".epub");
}

static void mark_on_reader(void) {
  for (int i = 0; i < rowCount; i++) rows[i].onReader = 0;
  int n = dsn_fs_list(destDir, slen(destDir), resp, RESP_CAP);
  haveDestDir = n >= 0 || n == DSN_ERR_TOO_BIG;  // too many books to list still means it exists
  if (n <= 0) return;
  char want[MAX_ROWS][96], have[96];
  for (int i = 0; i < rowCount; i++) name_key(rows[i].title, slen(rows[i].title), want[i], sizeof want[i]);
  const char *s = (const char *)resp;
  for (int a = 0; a < n;) {
    int b = a;
    while (b < n && s[b] != '\n') b++;
    if (b > a && s[b - 1] != '/') {
      name_key(s + a, b - a, have, sizeof have);
      for (int i = 0; i < rowCount; i++)
        if (have[0] && seq(have, want[i])) rows[i].onReader = 1;
    }
    a = b + 1;
  }
}

// ---------------------------------------------------------------- library cache
// The whole library is read once (or on Refresh) and kept on the card:
//   lib-<g>NN.dat  volume records, RECS_PER_FILE per file (dessen cannot append)
//   library.idx    header, volume order (by series, then number), series table
// <g> alternates between 'a' and 'b' so a failed refresh keeps the old cache.

#define REC_SIZE 320
#define RECS_PER_FILE 32
#define MAX_VOLUMES 1700  // sort keys (8 bytes) and the index (6 bytes) share resp
#define IDX_HEADER 16

typedef struct {
  char id[32];
  uint16_t number;
  uint8_t flags;  // REC_PREORDER
  uint8_t pad;
  char purchased[28];
  char series[96];
  char title[128];
  char sub[32];
} Rec;
#define REC_PREORDER 1
typedef char rec_size_check[sizeof(Rec) == REC_SIZE ? 1 : -1];

static unsigned char recbuf[RECS_PER_FILE * REC_SIZE];  // records being written, then the index
static char gen = 'a';
static int chunk;  // volumes per library request; halved when an answer does not fit

static unsigned rd16(const unsigned char *p) { return p[0] | p[1] << 8; }
static void wr16(unsigned char *p, unsigned v) { p[0] = (unsigned char)v, p[1] = (unsigned char)(v >> 8); }
static uint32_t rd32(const unsigned char *p) { return rd16(p) | (uint32_t)rd16(p + 2) << 16; }
static void wr32(unsigned char *p, uint32_t v) { wr16(p, v & 0xffff), wr16(p + 2, v >> 16); }

static void rec_path(char *out, int cap, char g, int file) {
  char leaf[16] = "lib-a00.dat";
  leaf[4] = g;
  leaf[5] = (char)('0' + file / 10 % 10);
  leaf[6] = (char)('0' + file % 10);
  if (file >= 100) leaf[4] = (char)(g == 'a' ? 'A' : 'B'), leaf[5] = (char)('0' + file / 100 % 10);  // up to 999
  app_path(out, cap, leaf);
}

static void idx_path(char *out, int cap) { app_path(out, cap, "library.idx"); }

static int read_rec(int recNo, Rec *r) {
  char path[128];
  rec_path(path, sizeof path, gen, recNo / RECS_PER_FILE);
  return dsn_fs_read_at(path, slen(path), (unsigned)(recNo % RECS_PER_FILE) * REC_SIZE, r, REC_SIZE) == REC_SIZE;
}

static int idx_read(unsigned offset, void *out, int n) {
  char path[128];
  idx_path(path, sizeof path);
  return dsn_fs_read_at(path, slen(path), offset, out, n) == n;
}

// Position `pos` in series order -> record number.
static int order_at(int pos) {
  unsigned char b[2];
  return idx_read(IDX_HEADER + 2u * (unsigned)pos, b, 2) ? (int)rd16(b) : -1;
}

// Series i -> its first position in the order and its volume count.
static int series_at(int i, int *first, int *count) {
  unsigned char b[4];
  if (!idx_read(IDX_HEADER + 2u * (unsigned)volCount + 4u * (unsigned)i, b, 4)) return 0;
  *first = (int)rd16(b), *count = (int)rd16(b + 2);
  return 1;
}

static void load_cache(void) {
  unsigned char h[IDX_HEADER];
  cacheLoaded = idx_read(0, h, IDX_HEADER) && h[0] == 'J' && h[1] == 'N' && h[2] == 'C' && h[3] == '1';
  if (!cacheLoaded) return;
  volCount = (int)rd16(h + 4), seriesCount = (int)rd16(h + 6), builtAt = rd32(h + 8), gen = (char)h[12];
}

// Series name from a title, when J-Novel Club gives none: drop "Volume N…".
static void series_from_title(const char *title, char *out, int cap) {
  int n = slen(title), cut = n;
  for (int i = 0; i + 4 < n; i++) {
    if (title[i] != ' ') continue;
    const char *w = title + i + 1;
    int wl = seqi_n(w, 7, "volume ") ? 7 : seqi_n(w, 5, "vol. ") ? 5 : 0;
    if (wl && w[wl] >= '0' && w[wl] <= '9') cut = i;
  }
  while (cut > 0 && (title[cut - 1] == ' ' || title[cut - 1] == ':' || title[cut - 1] == ',' || title[cut - 1] == '-'))
    cut--;
  scopy(out, cap, title, cut ? cut : n);
}

static void fill_rec(Rec *r, int b) {
  char tmp[16];
  for (int i = 0; i < REC_SIZE; i++) ((char *)r)[i] = 0;
  jstr(body, bodyLen, jpath(body, bodyLen, b, "volume.id"), r->id, sizeof r->id);
  jstr(body, bodyLen, jpath(body, bodyLen, b, "volume.title"), r->title, sizeof r->title);
  jstr(body, bodyLen, jpath(body, bodyLen, b, "volume.shortTitle"), r->sub, sizeof r->sub);
  jstr(body, bodyLen, jkey(body, bodyLen, b, "purchased", 9), r->purchased, sizeof r->purchased);
  jstr(body, bodyLen, jkey(body, bodyLen, b, "status", 6), tmp, sizeof tmp);
  if (seq(tmp, "PREORDER")) r->flags |= REC_PREORDER;
  if (jstr(body, bodyLen, jpath(body, bodyLen, b, "serie.title"), r->series, sizeof r->series) <= 0)
    series_from_title(r->title, r->series, sizeof r->series);
  int v = jpath(body, bodyLen, b, "volume.number"), num = 0;
  if (v >= 0)
    for (int i = jws(body, bodyLen, v); i < bodyLen && body[i] >= '0' && body[i] <= '9'; i++) num = num * 10 + body[i] - '0';
  r->number = (uint16_t)(num > 65535 ? 65535 : num);
}

static uint32_t series_hash(const Rec *r, char *norm, int cap) {
  int n = name_key(r->series, slen(r->series), norm, cap);
  uint32_t hash = 2166136261u;
  for (int i = 0; i < n; i++) hash = (hash ^ (unsigned char)norm[i]) * 16777619u;
  return hash;
}

static int key_cmp(const unsigned char *a, const unsigned char *b, int n) {
  for (int i = 0; i < n; i++)
    if (a[i] != b[i]) return a[i] < b[i] ? -1 : 1;
  return 0;
}

static void key_swap(unsigned char *a, unsigned char *b, int w) {
  for (int i = 0; i < w; i++) {
    unsigned char t = a[i];
    a[i] = b[i], b[i] = t;
  }
}

static void sift(unsigned char *k, int w, int root, int n) {
  for (;;) {
    int child = 2 * root + 1;
    if (child >= n) return;
    if (child + 1 < n && key_cmp(k + w * child, k + w * (child + 1), w) < 0) child++;
    if (key_cmp(k + w * root, k + w * child, w) >= 0) return;
    key_swap(k + w * root, k + w * child, w);
    root = child;
  }
}

// Heap sort of n keys of w bytes, compared bytewise.
static void heap_sort(unsigned char *k, int w, int n) {
  for (int i = n / 2 - 1; i >= 0; i--) sift(k, w, i, n);
  for (int end = n - 1; end > 0; end--) {
    key_swap(k, k + w * end, w);
    sift(k, w, 0, end);
  }
}

static int flush_recs(char g, int file, int n) {
  char path[128];
  rec_path(path, sizeof path, g, file);
  return n == 0 || dsn_fs_write(path, slen(path), recbuf, n * REC_SIZE) == 0;
}

// Reads the whole library into a new cache. 1 on success.
static int build_cache(void) {
  if (!token[0] && !login()) return 0;
  char newGen = gen == 'a' ? 'b' : 'a';
  int count = 0, inBuf = 0, file = 0, truncated = 0;
  if (chunk < 1) chunk = 8;
  for (;;) {
    char url[200], line[64];
    Sb s;
    sb_init(&s, line, sizeof line);
    sb_int(&s, count);
    sb_add(&s, " volumes so far");
    busy("Reading your library", line, "This takes a while for a large library. The screen does not respond until it ends.");
    sb_init(&s, url, sizeof url);
    sb_add(&s, JNC_BASE "/app/v2/me/library?include=serie&format=json&skip=");
    sb_int(&s, count);
    sb_add(&s, "&limit=");
    sb_int(&s, chunk);
    int r = authed_get(url, 0);
    if (r == DSN_ERR_TOO_BIG && chunk > 1) {
      chunk /= 2;
      continue;
    }
    if (r == -200) return 0;
    if (r < 200 || r >= 300) {
      net_error("Could not read the library", r);
      return 0;
    }
    int books = jkey(body, bodyLen, 0, "books", 5), got = 0;
    for (int i = 0;; i++) {
      int b = jidx(body, bodyLen, books, i);
      if (b < 0) break;
      got++;
      Rec *rec = (Rec *)(recbuf + inBuf * REC_SIZE);
      fill_rec(rec, b);
      if (!rec->id[0] || !rec->title[0]) continue;
      if (count == MAX_VOLUMES) {
        truncated = 1;
        break;
      }
      count++;
      if (++inBuf == RECS_PER_FILE) {
        if (!flush_recs(newGen, file++, inBuf)) {
          set_status("Could not save the library on the card.", 0);
          return 0;
        }
        inBuf = 0;
      }
    }
    int last = jbool(body, bodyLen, jpath(body, bodyLen, 0, "pagination.lastPage"));
    if (truncated || last == 1 || got < chunk || (last < 0 && got == 0)) break;
  }
  if (!flush_recs(newGen, file, inBuf)) {
    set_status("Could not save the library on the card.", 0);
    return 0;
  }

  // Sorting, now that the network is done. Volumes: 8-byte keys in resp
  // (series hash, number, record), which groups each series in number order.
  busy("Reading your library", "Sorting by series\xE2\x80\xA6", 0);
  char saved = gen, norm[96];
  gen = newGen;
  Rec r;
  unsigned char *vk = resp;
  for (int i = 0; i < count; i++) {
    if (!read_rec(i, &r)) {
      gen = saved;
      set_status("Could not read the library back from the card.", 0);
      return 0;
    }
    uint32_t h = series_hash(&r, norm, sizeof norm);
    unsigned char *k = vk + 8 * i;
    k[0] = (unsigned char)(h >> 24), k[1] = (unsigned char)(h >> 16), k[2] = (unsigned char)(h >> 8), k[3] = (unsigned char)h;
    k[4] = (unsigned char)(r.number >> 8), k[5] = (unsigned char)r.number;
    k[6] = (unsigned char)(i >> 8), k[7] = (unsigned char)i;
  }
  heap_sort(vk, 8, count);

  // Index after the keys: header, volume order, then the series table.
  unsigned char *ix = resp + 8 * count;
  int series = 0;
  for (int i = 0; i < count; i++) {
    wr16(ix + IDX_HEADER + 2 * i, (unsigned)(vk[8 * i + 6] << 8 | vk[8 * i + 7]));
    if (i == 0 || key_cmp(vk + 8 * i, vk + 8 * (i - 1), 4) != 0) series++;
  }
  // Series: keys in recbuf of as much of the name as fits, then first and count.
  int w = (int)sizeof recbuf / (series ? series : 1);
  if (w > 32) w = 32;
  int prefix = w - 4;
  for (int i = 0, g = -1; i < count; i++) {
    unsigned char *k;
    if (i == 0 || key_cmp(vk + 8 * i, vk + 8 * (i - 1), 4) != 0) {
      g++;
      k = recbuf + w * g;
      read_rec((int)rd16(ix + IDX_HEADER + 2 * i), &r);
      int n = name_key(r.series, slen(r.series), norm, sizeof norm);
      for (int j = 0; j < prefix; j++) k[j] = j < n ? (unsigned char)norm[j] : 0;
      k[prefix] = (unsigned char)(i >> 8), k[prefix + 1] = (unsigned char)i;
      k[prefix + 2] = k[prefix + 3] = 0;
    }
    k = recbuf + w * g;
    unsigned c = (unsigned)(k[prefix + 2] << 8 | k[prefix + 3]) + 1;
    k[prefix + 2] = (unsigned char)(c >> 8), k[prefix + 3] = (unsigned char)c;
  }
  heap_sort(recbuf, w, series);
  int pos = IDX_HEADER + 2 * count;
  for (int g = 0; g < series; g++) {
    const unsigned char *k = recbuf + w * g;
    wr16(ix + pos + 4 * g, (unsigned)(k[prefix] << 8 | k[prefix + 1]));
    wr16(ix + pos + 4 * g + 2, (unsigned)(k[prefix + 2] << 8 | k[prefix + 3]));
  }
  ix[0] = 'J', ix[1] = 'N', ix[2] = 'C', ix[3] = '1';
  wr16(ix + 4, (unsigned)count);
  wr16(ix + 6, (unsigned)series);
  wr32(ix + 8, dsn_time());
  ix[12] = (unsigned char)newGen;
  ix[13] = ix[14] = ix[15] = 0;
  char path[128];
  idx_path(path, sizeof path);
  if (dsn_fs_write(path, slen(path), ix, pos + 4 * series) != 0) {
    gen = saved;
    set_status("Could not save the library index on the card.", 0);
    return 0;
  }
  // The old generation is no longer referenced.
  for (int f = 0; f < 1000; f++) {
    rec_path(path, sizeof path, saved, f);
    if (dsn_fs_delete(path, slen(path)) != 0) break;
  }
  load_cache();
  Sb s;
  sb_init(&s, status, sizeof status);
  sb_int(&s, volCount);
  sb_add(&s, " volumes in ");
  sb_int(&s, seriesCount);
  sb_add(&s, " series.");
  if (truncated) sb_add(&s, " Only the first "), sb_int(&s, MAX_VOLUMES), sb_add(&s, " fit.");
  return 1;
}

// Fills rows[] for the current screen from the cache.
static void load_rows(void) {
  Rec r;
  rowCount = 0;
  if (!cacheLoaded) {
    total = 0;
    return;
  }
  if (mode == SERIES) {
    total = seriesCount;
    for (int i = skip; i < total && rowCount < limit; i++) {
      int first, n, rec;
      if (!series_at(i, &first, &n) || (rec = order_at(first)) < 0 || !read_rec(rec, &r)) break;
      Row *row = &rows[rowCount++];
      scopy(row->title, sizeof row->title, r.series, slen(r.series));
      Sb s;
      sb_init(&s, row->sub, sizeof row->sub);
      sb_int(&s, n);
      sb_add(&s, n == 1 ? " volume" : " volumes");
      row->id[0] = row->status[0] = 0;
      row->onReader = 0;
    }
    return;
  }
  int first, n;
  if (!series_at(curSeries, &first, &n)) n = 0;
  total = n;
  for (int i = skip; i < n && rowCount < limit; i++) {
    int rec = order_at(first + i);
    if (rec < 0 || !read_rec(rec, &r)) break;
    Row *row = &rows[rowCount++];
    scopy(row->id, sizeof row->id, r.id, slen(r.id));
    scopy(row->title, sizeof row->title, r.title, slen(r.title));
    scopy(row->sub, sizeof row->sub, r.sub, slen(r.sub));
    scopy(row->status, sizeof row->status, r.flags & REC_PREORDER ? "PREORDER" : "", r.flags & REC_PREORDER ? 8 : 0);
    if (i == 0 || !seriesName[0]) scopy(seriesName, sizeof seriesName, r.series, slen(r.series));
  }
  mark_on_reader();
}

// ---------------------------------------------------------------- download

// Picks the EPUB entry from a volume's downloads into url. 1 on success.
static int epub_link(const char *base, char *url, int cap) {
  int list = jkey(body, bodyLen, 0, "downloads", 9);
  for (int i = 0;; i++) {
    int d = jidx(body, bodyLen, list, i);
    if (d < 0) return 0;
    char type[16], link[600];
    jstr(body, bodyLen, jkey(body, bodyLen, d, "type", 4), type, sizeof type);
    if (!seqi_n(type, slen(type), "epub")) continue;
    if (jstr(body, bodyLen, jkey(body, bodyLen, d, "link", 4), link, sizeof link) <= 0) continue;
    Sb s;
    sb_init(&s, url, cap);
    if (link[0] == '/') sb_add(&s, base);  // relative to the server that answered
    sb_add(&s, link);
    return !s.overflow;
  }
}

// An EPUB starts with a stored "mimetype" entry holding application/epub+zip.
static int looks_like_epub(const char *path) {
  unsigned char h[58];
  if (dsn_fs_read_at(path, slen(path), 0, h, sizeof h) != (int)sizeof h) return 0;
  if (h[0] != 'P' || h[1] != 'K' || h[2] != 3 || h[3] != 4) return 0;
  const char *m = "mimetypeapplication/epub+zip";
  for (int i = 0; m[i]; i++)
    if (h[30 + i] != (unsigned char)m[i]) return 0;
  return 1;
}

static void no_epub(const Row *row) {
  if (seq(row->status, "PREORDER")) set_status("This volume is a preorder and cannot be downloaded yet.", 0);
  else set_status("No EPUB for this volume (PDF only, or not released yet).", 0);
}

// The cached preorder mark can be out of date, so a preorder is still tried.
static void download(Row *row) {
  char url[700], dest[260], name[200];
  Sb s;
  file_name(row->title, name, sizeof name);
  sb_init(&s, dest, sizeof dest);
  sb_add(&s, haveDestDir ? destDir : "");
  sb_add(&s, "/");
  sb_add(&s, name);

  busy("Downloading", row->title, "The screen does not respond until the download ends.");

  int server = viaServer(), fellBack = 0, r;
  for (;;) {
    const char *base = server ? cfg.api_base : JNC_BASE;
    sb_init(&s, url, sizeof url);
    sb_add(&s, base);
    sb_add(&s, "/app/v2/me/library/volume/");
    sb_add(&s, row->id);
    sb_add(&s, "?format=json");
    r = authed_get(url, server);
    if (r == -200) return;
    if (server && optimizer_refused(r)) {
      set_status("The optimizer rejected its password. Check it on the web page, or turn the optimizer off.", 0);
      return;
    }
    if (server && (r < 0 || r >= 500)) {  // optimizer unreachable or broken: go direct
      server = 0, fellBack = 1;
      continue;
    }
    if (r == 404 || r == 415) {
      no_epub(row);
      return;
    }
    if (r < 200 || r >= 300) {
      net_error("Download failed", r);
      return;
    }
    if (!epub_link(base, url, sizeof url)) {
      no_epub(row);
      return;
    }
    break;
  }

  r = dsn_fetch_to_sd(url, slen(url), dest, slen(dest));
  if (r <= 0) {
    if (r == DSN_ERR_IO && fellBack == 0 && server) set_status("Download failed. Check the optimizer server, or turn it off in Settings and account.", 0);
    else net_error("Download failed", r == 0 ? DSN_ERR_IO : r);
    return;
  }
  if (!looks_like_epub(dest)) {
    dsn_fs_delete(dest, slen(dest));
    set_status("The download was not a valid EPUB and was deleted.", 0);
    return;
  }
  row->onReader = 1;
  set_status(fellBack ? "Saved, straight from J-Novel Club: the optimizer did not answer. " : "Saved to ",
             fellBack ? 0 : (haveDestDir ? DEST_DIR "." : "the top of the card. Create a \"J-Novel Club\" folder to keep books together."));
}

static void open_row(const Row *row) {
  char name[200], path[260];
  Sb s;
  file_name(row->title, name, sizeof name);
  sb_init(&s, path, sizeof path);
  sb_add(&s, haveDestDir ? destDir : "");
  sb_add(&s, "/");
  sb_add(&s, name);
  if (dsn_fs_read_at(path, s.n, 0, resp, 4) == 4) {
    dsn_open_book(path, s.n);  // ends the app
    return;
  }
  // Saved under another name (by the old catalog or the web page): find it.
  int n = dsn_fs_list(destDir, slen(destDir), resp, RESP_CAP);
  char want[96], have[96];
  name_key(row->title, slen(row->title), want, sizeof want);
  const char *l = (const char *)resp;
  for (int a = 0; n > 0 && a < n;) {
    int b = a;
    while (b < n && l[b] != '\n') b++;
    name_key(l + a, b - a, have, sizeof have);
    if (b > a && seq(have, want)) {
      sb_init(&s, path, sizeof path);
      sb_add(&s, destDir);
      sb_add(&s, "/");
      sb_addn(&s, l + a, b - a);
      dsn_open_book(path, s.n);
      return;
    }
    a = b + 1;
  }
  set_status("Could not find this book on the card.", 0);
}

// ---------------------------------------------------------------- settings

static int ask(const char *prompt, char *out, int cap) {
  char buf[160];
  int n = dsn_text_input(prompt, slen(prompt), buf, sizeof buf);
  if (n <= 0) return 0;
  scopy(out, cap, buf, n);
  return 1;
}

static void apply_optimizer(int on) {
  scopy(cfg.use_server, sizeof cfg.use_server, on ? "on" : "off", on ? 2 : 3);
  const char *base = on ? cfg.server : JNC_BASE;
  scopy(cfg.api_base, sizeof cfg.api_base, base, slen(base));
  const char *key = on ? cfg.optimizer_key : "";
  scopy(cfg.server_key, sizeof cfg.server_key, key, slen(key));
}

// Returns 1 when the library should be reloaded.
static int settings(void) {
  int item = 0;
  status[0] = 0;
  for (;;) {
    const char *items[3];
    char signedIn[200], opt[80];
    Sb s;
    sb_init(&s, signedIn, sizeof signedIn);
    sb_add(&s, cfg.email[0] ? "Sign in again (" : "Sign in to J-Novel Club");
    if (cfg.email[0]) sb_add(&s, cfg.email), sb_add(&s, ")");
    sb_init(&s, opt, sizeof opt);
    sb_add(&s, "Optimizer server: ");
    sb_add(&s, !cfg.server[0] ? "not set up (web page)" : viaServer() ? "on" : "off");
    items[0] = signedIn;
    items[1] = opt;
    items[2] = "Back to the library";
    int y = header("Settings and account", 0) + 8, h = actionHeight();
    for (int i = 0; i < 3; i++, y += h) {
      if (i == item) dsn_fill_round(gutter - 12, y + 2, W - 2 * gutter + 24, h - 4, DSN_LIGHT_GRAY, 14, DSN_CORNERS_ALL);
      text(gutter, y + 8, W - 2 * gutter, bodyLh, items[i], DSN_FONT_BODY, DSN_ALIGN_LEFT, 1, 0);
    }
    text(gutter, y + 16, W - 2 * gutter, smallLh,
         "The optimizer server URL and password are set on the reader's web page, Settings.", DSN_FONT_SMALL,
         DSN_ALIGN_LEFT, 3, 0);
    hints("Back", "Select");
    dsn_refresh();

    int e = dsn_wait_event(), t = DSN_EV_TYPE(e);
    if (t == DSN_EV_TAP) {
      int top = header("Settings and account", 0) + 8;  // same layout as drawn
      int y0 = DSN_EV_Y(e);
      if (y0 < top || y0 >= top + 3 * h) continue;
      item = (y0 - top) / h;
      t = DSN_EV_CONFIRM;
    }
    if (t == DSN_EV_BACK) return 0;
    if (t == DSN_EV_PREV && item > 0) item--;
    else if (t == DSN_EV_NEXT && item < 2) item++;
    else if (t == DSN_EV_CONFIRM) {
      if (item == 2) return 0;
      if (item == 0) {
        char email[128], password[128];
        if (!ask("J-Novel Club email", email, sizeof email)) continue;
        if (!ask("J-Novel Club password", password, sizeof password)) continue;
        scopy(cfg.email, sizeof cfg.email, email, slen(email));
        scopy(cfg.password, sizeof cfg.password, password, slen(password));
        busy("Signing in", "Checking your email and password with J-Novel Club\xE2\x80\xA6", 0);
        token[0] = 0;
        if (login()) {
          if (save_config() < 0) set_status("Signed in, but config.json could not be saved.", 0);
          else set_status("Signed in as ", cfg.email);
          return 1;
        }
        load_config();  // keep the saved login when the new one fails
      } else if (item == 1) {
        if (!cfg.server[0]) {
          set_status("Set up the optimizer server on the reader's web page first.", 0);
        } else if (!viaServer() && !cfg.optimizer_key[0]) {
          set_status("The optimizer has no password yet. Set it on the web page.", 0);
        } else {
          apply_optimizer(!viaServer());
          if (save_config() < 0) set_status("Could not save config.json.", 0);
          else set_status(viaServer() ? "Downloads now go through the optimizer." : "Downloads now come straight from J-Novel Club.", 0);
        }
      }
    }
  }
}

// ---------------------------------------------------------------- main

static void show(int newMode, int newSkip, int newSel) {
  mode = newMode, skip = newSkip;
  load_rows();
  int n = actions() + rowCount;
  sel = newSel < 0 ? 0 : newSel >= n ? (n ? n - 1 : 0) : newSel;
}

// The library grew if J-Novel Club has a volume past the cached count; this
// holds whatever order it lists purchases in. Failures change nothing.
static int library_grew(void) {
  if (!cacheLoaded || volCount >= MAX_VOLUMES || !cfg.email[0]) return 0;
  char url[160];
  Sb s;
  sb_init(&s, url, sizeof url);
  sb_add(&s, JNC_BASE "/app/v2/me/library?include=serie&format=json&skip=");
  sb_int(&s, volCount);
  sb_add(&s, "&limit=1");
  int r = authed_get(url, 0);
  if (r < 200 || r >= 300) return 0;
  return jidx(body, bodyLen, jkey(body, bodyLen, 0, "books", 5), 0) >= 0;
}

static void refresh_library(void) {
  status[0] = 0;
  if (build_cache()) show(SERIES, 0, 2);
  else show(mode, skip, sel);
}

int main(void) {
  dsn_device_info info;
  dsn_device(&info, sizeof info);
  W = dsn_screen_width(), H = dsn_screen_height();
  hintH = info.hint_height;
  gutter = W > 600 ? 28 : 16;
  titleLh = dsn_line_height(DSN_FONT_TITLE);
  bodyLh = dsn_line_height(DSN_FONT_BODY);
  smallLh = dsn_line_height(DSN_FONT_SMALL);

  if (dsn_fs_app_dir(appDir, sizeof appDir) < 0) appDir[0] = 0;
  load_config();
  load_token();
  load_cache();
  limit = rows_per_screen();
  haveDestDir = dsn_fs_list(destDir, slen(destDir), resp, 4) != DSN_ERR_IO;
  if (cacheLoaded) {
    show(SERIES, 0, 2);
    set_status("Checking for new purchases\xE2\x80\xA6", 0);
    draw_list();
    if (library_grew()) {
      refresh_library();
    } else if (seq(status, "Checking for new purchases\xE2\x80\xA6")) {
      status[0] = 0;
    }
  } else if (cfg.email[0] && cfg.password[0]) {
    refresh_library();
  } else {
    set_status("Sign in first: open Settings and account.", 0);
    show(SERIES, 0, 0);
  }

  for (;;) {
    draw_list();
    int e = dsn_wait_event(), t = DSN_EV_TYPE(e), n = actions();
    if (t == DSN_EV_TAP) {
      int y = DSN_EV_Y(e), hit = -1;
      for (int i = 0; i < n + rowCount; i++)
        if (y >= itemTop[i] && y < itemTop[i + 1]) hit = i;
      if (hit < 0) continue;
      sel = hit;
      t = DSN_EV_CONFIRM;
    }
    if (t == DSN_EV_BACK) {
      if (mode == SERIES) return 0;
      status[0] = 0;
      show(SERIES, seriesSkip, seriesSel);
    } else if (t == DSN_EV_PREV || t == DSN_EV_SWIPE_DOWN) {
      if (t == DSN_EV_PREV && sel > 0) sel--;
      else if (skip > 0) status[0] = 0, show(mode, skip > limit ? skip - limit : 0, n + limit - 1);
    } else if (t == DSN_EV_NEXT || t == DSN_EV_SWIPE_UP) {
      if (t == DSN_EV_NEXT && sel < n + rowCount - 1) sel++;
      else if (skip + limit < total) status[0] = 0, show(mode, skip + limit, n);
    } else if (t == DSN_EV_CONFIRM) {
      if (mode == SERIES && sel == 0) {
        if (settings()) refresh_library();
        else show(SERIES, skip, sel);
      } else if (mode == SERIES && sel == 1) {
        refresh_library();
      } else if (mode == SERIES && sel >= n && sel < n + rowCount) {
        seriesSkip = skip, seriesSel = sel, curSeries = skip + sel - n;
        status[0] = 0;
        show(VOLUMES, 0, 0);
      } else if (mode == VOLUMES && sel < rowCount) {
        Row *row = &rows[sel];
        if (row->onReader) open_row(row);
        else download(row);
      }
    }
  }
}
