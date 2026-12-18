// MC Server Status for PS4 (OpenOrbis) v1.0
// Minecraft-style multiplayer menu showing live status of your servers.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/select.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <orbis/libkernel.h>
#include <orbis/VideoOut.h>
#include <orbis/Pad.h>
#include <orbis/UserService.h>
#include <orbis/AudioOut.h>
#include <orbis/Net.h>
#include <orbis/Sysmodule.h>

#ifndef SO_NOSIGPIPE
#define SO_NOSIGPIPE 0x00000800
#endif
#define W 1920
#define H 1080
#define LIST_TOP 128
#define LIST_BOT 825
#define ROW_H 144
#define ROW_W 1220
#define LIST_X ((W - ROW_W) / 2)
#define BTN_Y 880

typedef uint32_t u32;
typedef uint8_t u8;

// ---------------------------------------------------------------- assets
struct Img { int w, h; u32 *px; };
struct Font { int cw, ch, first, count; u8 *a; };
static Img imDirt = {0, 0, 0}, imBtn[3] = {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}}, imPing = {0, 0, 0};
static Font fnt = {0, 0, 32, 0, 0};

static bool loadImg(const char *name, Img &im) {
    char path[128]; snprintf(path, sizeof path, "/app0/assets/images/%s.bin", name);
    FILE *f = fopen(path, "rb"); if (!f) return false;
    uint32_t hd[2]; if (fread(hd, 4, 2, f) != 2) { fclose(f); return false; }
    im.w = hd[0]; im.h = hd[1]; size_t n = (size_t)im.w * im.h;
    u8 *raw = (u8 *)malloc(n * 4); im.px = (u32 *)malloc(n * 4);
    size_t got = fread(raw, 1, n * 4, f); fclose(f);
    if (got != n * 4) return false;
    for (size_t i = 0; i < n; i++)
        im.px[i] = ((u32)raw[i * 4 + 3] << 24) | ((u32)raw[i * 4] << 16) | ((u32)raw[i * 4 + 1] << 8) | raw[i * 4 + 2];
    free(raw); return true;
}
static bool loadFont() {
    FILE *f = fopen("/app0/assets/images/font.bin", "rb"); if (!f) return false;
    uint32_t hd[4]; if (fread(hd, 4, 4, f) != 4) { fclose(f); return false; }
    fnt.cw = hd[0]; fnt.ch = hd[1]; fnt.first = hd[2]; fnt.count = hd[3];
    size_t n = (size_t)fnt.cw * fnt.count * fnt.ch; fnt.a = (u8 *)malloc(n);
    size_t got = fread(fnt.a, 1, n, f); fclose(f); return got == n;
}

// ---------------------------------------------------------------- drawing
static u32 *bb = 0, *bg = 0;
static int cx0 = 0, cy0 = 0, cx1 = W, cy1 = H;

static inline u32 mix(u32 d, u32 s, int a) {
    if (a >= 255) return 0xFF000000 | (s & 0xFFFFFF);
    if (a <= 0) return d;
    int ia = 255 - a;
    u32 r = (((d >> 16) & 255) * ia + ((s >> 16) & 255) * a + 127) / 255;
    u32 g = (((d >> 8) & 255) * ia + ((s >> 8) & 255) * a + 127) / 255;
    u32 b = ((d & 255) * ia + (s & 255) * a + 127) / 255;
    return 0xFF000000 | (r << 16) | (g << 8) | b;
}
static void fillRect(int x, int y, int w, int h, u32 col, int a = 255) {
    int x0 = x < cx0 ? cx0 : x, y0 = y < cy0 ? cy0 : y;
    int x1 = x + w > cx1 ? cx1 : x + w, y1 = y + h > cy1 ? cy1 : y + h;
    for (int j = y0; j < y1; j++) { u32 *p = bb + j * W; for (int i = x0; i < x1; i++) p[i] = mix(p[i], col, a); }
}
static void blitRegion(const Img &im, int sx, int sy, int sw, int sh, int dx, int dy, int dw, int dh, int alpha = 255) {
    if (!im.px || dw <= 0 || dh <= 0) return;
    for (int j = 0; j < dh; j++) {
        int y = dy + j; if (y < cy0 || y >= cy1) continue;
        int syy = sy + (int)((int64_t)j * sh / dh);
        for (int i = 0; i < dw; i++) {
            int x = dx + i; if (x < cx0 || x >= cx1) continue;
            int sxx = sx + (int)((int64_t)i * sw / dw);
            u32 s = im.px[syy * im.w + sxx]; int a = (s >> 24) & 255;
            if (alpha < 255) a = a * alpha / 255;
            if (a) bb[y * W + x] = mix(bb[y * W + x], s, a);
        }
    }
}
static void drawBtn(const Img &im, int x, int y, int w, int h, int alpha = 255) {
    const int cap = 11;
    blitRegion(im, 0, 0, cap, im.h, x, y, cap, h, alpha);
    blitRegion(im, im.w - cap, 0, cap, im.h, x + w - cap, y, cap, h, alpha);
    blitRegion(im, cap, 0, im.w - 2 * cap, im.h, x + cap, y, w - 2 * cap, h, alpha);
}
// signal bars: fillCols of 5 columns drawn in fillColor (0 = icon's own colour), rest in restColor
static void drawPing(int x, int y, int dw, int dh, int fillCols, u32 fillColor, u32 restColor, int alpha = 255) {
    if (!imPing.px) return;
    for (int j = 0; j < dh; j++) {
        int yy = y + j; if (yy < cy0 || yy >= cy1) continue;
        int sy = j * imPing.h / dh;
        for (int i = 0; i < dw; i++) {
            int xx = x + i; if (xx < cx0 || xx >= cx1) continue;
            u32 s = imPing.px[sy * imPing.w + i * imPing.w / dw]; int a = (s >> 24) & 255;
            if (a < 50) continue; a = a * alpha / 255;
            bool filled = i < fillCols * dw / 5;
            u32 c = filled ? (fillColor ? fillColor : s) : restColor;
            bb[yy * W + xx] = mix(bb[yy * W + xx], c, a);
        }
    }
}

static const u32 PAL[16] = {0x000000, 0x0000AA, 0x00AA00, 0x00AAAA, 0xAA0000, 0xAA00AA, 0xFFAA00, 0xAAAAAA,
                            0x555555, 0x5555FF, 0x55FF55, 0x55FFFF, 0xFF5555, 0xFF55FF, 0xFFFF55, 0xFFFFFF};
static int textWidth(const char *s, int sc) {
    int n = 0;
    for (const u8 *p = (const u8 *)s; *p; p++) { if (*p == 1) { if (p[1]) p++; continue; } n++; }
    return n * fnt.cw * sc;
}
static void drawGlyph(int gi, int x, int y, int sc, u32 col, int a) {
    if (!fnt.a) return;
    const u8 *ga = fnt.a + gi * fnt.cw; int stride = fnt.cw * fnt.count;
    for (int gy = 0; gy < fnt.ch; gy++)
        for (int gx = 0; gx < fnt.cw; gx++)
            if (ga[gy * stride + gx] > 127) fillRect(x + gx * sc, y + gy * sc, sc, sc, col, a);
}
static void drawStr(const char *s, int x, int y, int sc, u32 col, int a = 255, bool shadow = true) {
    for (int pass = shadow ? 0 : 1; pass < 2; pass++) {
        u32 c = col; int px = x + (pass == 0 ? sc : 0), py = y + (pass == 0 ? sc : 0);
        for (const u8 *p = (const u8 *)s; *p; p++) {
            if (*p == 1) {
                char k = p[1]; if (!k) break; p++;
                if (k >= '0' && k <= '9') c = PAL[k - '0'];
                else if (k >= 'a' && k <= 'f') c = PAL[10 + k - 'a'];
                else if (k == 'r') c = col;
                continue;
            }
            int gi = (*p >= 32 && *p < 127) ? *p - 32 : '?' - 32;
            u32 cc = pass == 0 ? ((c >> 2) & 0x3F3F3F) : c;
            drawGlyph(gi, px, py, sc, cc, a);
            px += fnt.cw * sc;
        }
    }
}
static void drawCentered(const char *s, int cx, int y, int sc, u32 col, int a = 255) { drawStr(s, cx - textWidth(s, sc) / 2, y, sc, col, a); }
static void drawRight(const char *s, int rx, int y, int sc, u32 col, int a = 255) { drawStr(s, rx - textWidth(s, sc), y, sc, col, a); }

// ---------------------------------------------------------------- audio (synthesised, no external files)
struct Snd { int16_t *d; int n; };
struct Voice { const Snd *s; int pos; float vol; };
static Snd sClick, sTick, sRefresh, sStart, sBlip;
static Voice vc[6];
static int audH = -1;
typedef float (*SynthFn)(float t, float dur);
static float frand() { return (float)rand() / 2147483647.0f * 2.f - 1.f; }
static Snd mkSnd(int ms, SynthFn fn, float gain) {
    Snd s; s.n = 48000 * ms / 1000; s.d = (int16_t *)malloc(s.n * 4); float dur = ms / 1000.f;
    for (int i = 0; i < s.n; i++) {
        float v = fn(i / 48000.f, dur) * gain; if (v > 1) v = 1; if (v < -1) v = -1;
        s.d[i * 2] = s.d[i * 2 + 1] = (int16_t)(v * 32000);
    }
    return s;
}
static float fClick(float t, float) { return expf(-t * 70) * (0.8f * sinf(6.2832f * 200 * t) + 0.35f * frand()); }
static float fTick(float t, float) { return expf(-t * 150) * sinf(6.2832f * 880 * t); }
static float fRefresh(float t, float d) { return sinf(3.1416f * t / d) * (0.5f * sinf(6.2832f * (300 * t + 700 * t * t / d)) + 0.25f * frand()); }
static float fBlip(float t, float) { return expf(-t * 35) * sinf(6.2832f * 1175 * t); }
static float fStart(float t, float) {
    static const float fr[4] = {523.25f, 659.25f, 783.99f, 1046.5f}; float v = 0;
    for (int k = 0; k < 4; k++) { float tt = t - k * 0.11f; if (tt >= 0) v += expf(-tt * 5) * (sinf(6.2832f * fr[k] * tt) + 0.3f * sinf(12.566f * fr[k] * tt)) * 0.35f; }
    return v;
}
static void play(const Snd &s, float vol = 1.f) {
    if (audH < 0) return;
    for (int i = 0; i < 6; i++) if (!vc[i].s) { vc[i].pos = 0; vc[i].vol = vol; vc[i].s = &s; return; }
}
static void *audioThread(void *) {
    static int16_t buf[256 * 2];
    for (;;) {
        for (int i = 0; i < 256; i++) {
            float l = 0;
            for (int v = 0; v < 6; v++) {
                const Snd *s = vc[v].s; if (!s) continue;
                if (vc[v].pos < s->n) { l += s->d[vc[v].pos * 2] * vc[v].vol; vc[v].pos++; }
                if (vc[v].pos >= s->n) vc[v].s = 0;
            }
            if (l > 32000) l = 32000; if (l < -32000) l = -32000;
            buf[i * 2] = buf[i * 2 + 1] = (int16_t)l;
        }
        sceAudioOutOutput(audH, buf);
    }
    return 0;
}
static void audioInit(int userId) {
    sClick = mkSnd(120, fClick, 0.7f); sTick = mkSnd(40, fTick, 0.35f); sRefresh = mkSnd(300, fRefresh, 0.5f);
    sStart = mkSnd(900, fStart, 0.8f); sBlip = mkSnd(110, fBlip, 0.3f);
    if (sceAudioOutInit() != 0) return;
    audH = sceAudioOutOpen(userId, ORBIS_AUDIO_OUT_PORT_TYPE_MAIN, 0, 256, 48000, ORBIS_AUDIO_OUT_PARAM_FORMAT_S16_STEREO);
    if (audH < 0) return;
    pthread_t th; pthread_create(&th, NULL, audioThread, NULL); pthread_detach(th);
}

// ---------------------------------------------------------------- servers + Minecraft status ping
struct Srv {
    char name[64], host[128]; int port;
    volatile int state;  // 0 pending, 1 online, 2 offline
    int online, max, ping; char motd[2][200]; char err[64];
    volatile int gen, busy, again; uint64_t t0; int shown;
};
static Srv sv[16]; static int nsv = 0;
static int netPool = -1;
#define MC_SYSMODULE_NET 0x8000001C  // libSceNet (same value as ORBIS_SYSMODULE_INTERNAL_NET)
// Older SDK headers declare these without prototypes, so call them through explicit function pointer types.
typedef int (*fnResCreate)(const char *, int, int);
typedef int (*fnResNtoa)(int, const char *, void *, int, int, int);
typedef int (*fnResDestroy)(int);
typedef int (*fnPoolCreate)(const char *, int, int);
typedef int (*fnModLoad)(uint32_t);

static int putVar(u8 *b, int v) { int n = 0; uint32_t u = (uint32_t)v; do { u8 t = u & 0x7F; u >>= 7; if (u) t |= 0x80; b[n++] = t; } while (u); return n; }
static const char *jkey(const char *j, const char *key) {
    char pat[40]; snprintf(pat, sizeof pat, "\"%s\"", key);
    const char *p = strstr(j, pat); if (!p) return 0; p += strlen(pat);
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (*p != ':') return 0; p++;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    return p;
}
static void put(char *out, int cap, char c) { int n = strlen(out); if (n < cap - 1) { out[n] = c; out[n + 1] = 0; } }
// parse a JSON string at p (opening quote); appends to out (\u00a7 and UTF-8 section sign become marker byte 1)
static const char *parseStr(const char *p, char *out, int cap) {
    p++;
    while (*p && *p != '"') {
        u8 c = *p;
        if (c == '\\') {
            p++; c = *p; if (!c) break;
            if (c == 'n') { put(out, cap, '\n'); p++; }
            else if (c == 'u') {
                unsigned v = 0; int k = 1;
                for (; k <= 4 && p[k]; k++) { char h = p[k]; v <<= 4; v |= (h >= '0' && h <= '9') ? h - '0' : (h >= 'a' && h <= 'f') ? h - 'a' + 10 : (h >= 'A' && h <= 'F') ? h - 'A' + 10 : 0; }
                p += k;
                if (v == 0xA7) put(out, cap, 1); else if (v >= 32 && v < 127) put(out, cap, (char)v); else put(out, cap, '?');
            } else { if (c >= 32) put(out, cap, c); p++; }
        } else if (c == 0xC2 && (u8)p[1] == 0xA7) { put(out, cap, 1); p += 2; }
        else if (c >= 0x80) { put(out, cap, '?'); p++; while (((u8)*p & 0xC0) == 0x80) p++; }
        else { if (c >= 32) put(out, cap, c); p++; }
    }
    if (*p == '"') p++;
    return p;
}
static char colorCode(const char *name) {
    static const char *nm[16] = {"black", "dark_blue", "dark_green", "dark_aqua", "dark_red", "dark_purple", "gold", "gray",
                                 "dark_gray", "blue", "green", "aqua", "red", "light_purple", "yellow", "white"};
    for (int i = 0; i < 16; i++) if (!strcmp(name, nm[i])) return i < 10 ? '0' + i : 'a' + i - 10;
    return 0;
}
static void extractMotd(const char *j, char *out, int cap) {
    out[0] = 0; const char *p = jkey(j, "description"); if (!p) return;
    if (*p == '"') { parseStr(p, out, cap); return; }
    if (*p != '{') return;
    const char *e = p; int d = 0; bool in = false;
    for (; *e; e++) {
        if (in) { if (*e == '\\' && e[1]) e++; else if (*e == '"') in = false; }
        else { if (*e == '"') in = true; else if (*e == '{') d++; else if (*e == '}') { d--; if (!d) { e++; break; } } }
    }
    int len = e - p; if (len > 16000) len = 16000;
    char *buf = (char *)malloc(len + 1); memcpy(buf, p, len); buf[len] = 0;
    const char *q = buf; char pend = 0;
    while (*q) {
        const char *t = strstr(q, "\"text\""), *c = strstr(q, "\"color\"");
        bool isColor = c && (!t || c < t); const char *k = isColor ? c : t; if (!k) break;
        k += isColor ? 7 : 6; while (*k == ' ' || *k == ':') k++;
        if (*k != '"') { q = k; continue; }
        if (isColor) { char tmp[40]; tmp[0] = 0; q = parseStr(k, tmp, sizeof tmp); pend = colorCode(tmp); }
        else {
            if (pend) { put(out, cap, 1); put(out, cap, pend); pend = 0; }
            q = parseStr(k, out, cap);
        }
    }
    free(buf);
}
static void splitMotd(const char *m, char l[2][200]) {
    l[0][0] = l[1][0] = 0; const char *nl = strchr(m, '\n');
    int n0 = nl ? (int)(nl - m) : (int)strlen(m); if (n0 > 199) n0 = 199;
    memcpy(l[0], m, n0); l[0][n0] = 0;
    if (nl) { strncpy(l[1], nl + 1, 199); l[1][199] = 0; char *z = strchr(l[1], '\n'); if (z) *z = 0; }
    for (int i = 0; i < 2; i++) { char *s = l[i]; while (*s == ' ') s++; memmove(l[i], s, strlen(s) + 1); int n = strlen(l[i]); while (n > 0 && l[i][n - 1] == ' ') l[i][--n] = 0; }
}
static int queryServer(const char *host, int port, Srv *o) {
    o->err[0] = 0; uint32_t ip = 0; in_addr_t ia = inet_addr(host);
    if (ia != (in_addr_t)-1) ip = ia;
    else {
        int rid = ((fnResCreate)sceNetResolverCreate)("mcres", netPool, 0);
        if (rid < 0) { strcpy(o->err, "Network error"); return 0; }
        uint32_t a = 0;
        int rc = ((fnResNtoa)sceNetResolverStartNtoa)(rid, host, &a, 2000000, 2, 0); ((fnResDestroy)sceNetResolverDestroy)(rid);
        if (rc < 0) { strcpy(o->err, "Can't resolve hostname"); return 0; }
        ip = a;
    }
    int s = socket(AF_INET, SOCK_STREAM, 0); if (s < 0) { strcpy(o->err, "Network error"); return 0; }
    struct sockaddr_in sa; memset(&sa, 0, sizeof sa);
    sa.sin_len = sizeof sa; sa.sin_family = AF_INET; sa.sin_port = (uint16_t)((port >> 8) | (port << 8)); sa.sin_addr.s_addr = ip;
    int one = 1; setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
    int fl = fcntl(s, F_GETFL, 0); bool nb = fl >= 0 && fcntl(s, F_SETFL, fl | O_NONBLOCK) >= 0;
    int rc = connect(s, (struct sockaddr *)&sa, sizeof sa);
    if (rc < 0 && nb && errno == EINPROGRESS) {
        fd_set ws; FD_ZERO(&ws); FD_SET(s, &ws); struct timeval tv = {4, 0};
        rc = select(s + 1, NULL, &ws, NULL, &tv);
        if (rc > 0) { int e = 0; socklen_t el = sizeof e; getsockopt(s, SOL_SOCKET, SO_ERROR, &e, &el); rc = e ? -1 : 0; } else rc = -1;
    }
    if (rc < 0) { close(s); strcpy(o->err, "Can't connect to server"); return 0; }
    if (nb) fcntl(s, F_SETFL, fl);
    struct timeval tmo = {3, 0}; setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tmo, sizeof tmo); setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tmo, sizeof tmo);
    u8 body[400], pk[420]; int n = 0, hl = strlen(host);
    body[n++] = 0; n += putVar(body + n, 767); n += putVar(body + n, hl); memcpy(body + n, host, hl); n += hl;
    body[n++] = port >> 8; body[n++] = port & 255; n += putVar(body + n, 1);
    int m = putVar(pk, n); memcpy(pk + m, body, n); m += n; send(s, pk, m, 0);
    u8 req[2] = {1, 0}; uint64_t ts = sceKernelGetProcessTime(); send(s, req, 2, 0);
    const int CAP = 131072; u8 *buf = (u8 *)malloc(CAP + 1); int got = 0, need = -1, hdr = 0; uint64_t first = 0;
    while (got < CAP) {
        int r = recv(s, buf + got, CAP - got, 0); if (r <= 0) break; if (!first) first = sceKernelGetProcessTime(); got += r;
        if (need < 0) { int l = 0, sh = 0, i = 0; for (; i < got && i < 5; i++) { l |= (buf[i] & 0x7F) << sh; sh += 7; if (!(buf[i] & 0x80)) { i++; need = l; hdr = i; break; } } }
        if (need >= 0 && got >= hdr + need) break;
    }
    if (need < 0 || got < hdr + 3) { free(buf); close(s); strcpy(o->err, "Bad response"); return 0; }
    buf[got] = 0; int pos = hdr;
    auto rdVar = [&](void) { int v = 0, sh = 0; while (pos < got) { u8 b = buf[pos++]; v |= (b & 0x7F) << sh; sh += 7; if (!(b & 0x80)) break; } return v; };
    int pid = rdVar(); int slen = rdVar(); (void)slen; (void)pid;
    const char *json = (const char *)buf + pos;
    const char *pl = jkey(json, "players");
    if (pl) { const char *v = jkey(pl, "online"); if (v) o->online = atoi(v); v = jkey(pl, "max"); if (v) o->max = atoi(v); }
    const char *ve = jkey(json, "version"); o->motd[0][0] = 0;
    if (ve) { const char *nm = jkey(ve, "name"); if (nm && *nm == '"') { char tmp[64]; tmp[0] = 0; parseStr(nm, tmp, sizeof tmp); strncpy(o->err, "", 1); (void)tmp; } }
    char *mt = (char *)malloc(1024); mt[0] = 0; extractMotd(json, mt, 1024); splitMotd(mt, o->motd); free(mt);
    int lat = first ? (int)((first - ts) / 1000) : 0;
    u8 pp[10] = {9, 1, 0, 0, 0, 0, 0, 0, 0, 0}; uint64_t tp = sceKernelGetProcessTime();
    if (send(s, pp, 10, 0) == 10) { u8 rb[16]; int r = recv(s, rb, 16, 0); if (r >= 2) lat = (int)((sceKernelGetProcessTime() - tp) / 1000); }
    o->ping = lat < 1 ? 1 : lat;
    free(buf); close(s); return 1;
}
static void *worker(void *arg) {
    Srv &s = sv[(int)(intptr_t)arg];
    for (;;) {
        int g = s.gen; Srv r; memset(&r, 0, sizeof r); int ok = queryServer(s.host, s.port, &r);
        if (g == s.gen) {
            s.online = r.online; s.max = r.max; s.ping = r.ping; memcpy(s.motd, r.motd, sizeof s.motd); memcpy(s.err, r.err, sizeof s.err);
            s.state = ok ? 1 : 2;
        }
        if (s.again) { s.again = 0; continue; }
        break;
    }
    s.busy = 0; return 0;
}
static void refreshAll() {
    for (int i = 0; i < nsv; i++) {
        Srv &s = sv[i]; s.state = 0; s.gen++; s.shown = 0; s.t0 = sceKernelGetProcessTime();
        if (s.busy) s.again = 1;
        else { s.busy = 1; pthread_t th; pthread_create(&th, NULL, worker, (void *)(intptr_t)i); pthread_detach(th); }
    }
}
static void addServer(const char *name, const char *hostport) {
    if (nsv >= 16) return; Srv &s = sv[nsv]; memset(&s, 0, sizeof s);
    strncpy(s.name, name, 63); strncpy(s.host, hostport, 127); s.port = 25565;
    char *c = strrchr(s.host, ':'); if (c) { s.port = atoi(c + 1); *c = 0; }
    nsv++;
}
static void loadServers() {
    const char *paths[2] = {"/data/mcstatus/servers.txt", "/app0/assets/misc/servers.txt"};
    for (int k = 0; k < 2 && !nsv; k++) {
        FILE *f = fopen(paths[k], "r"); if (!f) continue; char line[256];
        while (fgets(line, sizeof line, f)) {
            int n = strlen(line); while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r' || line[n - 1] == ' ')) line[--n] = 0;
            if (!n || line[0] == '#') continue;
            char *bar = strchr(line, '|'); if (bar) { *bar = 0; addServer(line, bar + 1); } else addServer(line, line);
        }
        fclose(f);
    }
    if (!nsv) addServer("SCPStealSMP", "scpstealsmp.mcsh.gg");
}

// ---------------------------------------------------------------- video
static int video = -1, flipId = 0, curBuf = 0; static u32 *fb[2]; static OrbisKernelEqueue flipQ;
static bool videoInit() {
    video = sceVideoOutOpen(ORBIS_VIDEO_USER_MAIN, ORBIS_VIDEO_OUT_BUS_MAIN, 0, 0); if (video < 0) return false;
    if (sceKernelCreateEqueue(&flipQ, "mcflip") < 0) return false;
    sceVideoOutAddFlipEvent(flipQ, video, 0);
    size_t fsz = (size_t)W * H * 4, total = (fsz * 2 + 0x1FFFFF) / 0x200000 * 0x200000; off_t off; void *mem = 0;
    if (sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(), total, 0x200000, 3, &off) < 0) return false;
    if (sceKernelMapDirectMemory(&mem, total, 0x33, 0, off, 0x200000) < 0) return false;
    fb[0] = (u32 *)mem; fb[1] = (u32 *)((char *)mem + fsz);
    OrbisVideoOutBufferAttribute attr; sceVideoOutSetBufferAttribute(&attr, 0x80000000, 1, 0, W, H, W);
    if (sceVideoOutRegisterBuffers(video, 0, (void **)fb, 2, &attr) != 0) return false;
    sceVideoOutSetFlipRate(video, 0); return true;
}
static void present() {
    memcpy(fb[curBuf], bb, (size_t)W * H * 4);
    sceVideoOutSubmitFlip(video, curBuf, ORBIS_VIDEO_OUT_FLIP_VSYNC, flipId);
    for (;;) {
        OrbisVideoOutFlipStatus st; OrbisKernelEvent ev; int cnt;
        sceVideoOutGetFlipStatus(video, &st); if (st.flipArg == flipId) break;
        if (sceKernelWaitEqueue(flipQ, &ev, 1, &cnt, 0) != 0) break;
    }
    curBuf ^= 1; flipId++;
}

// ---------------------------------------------------------------- scene
static double nowS() { return sceKernelGetProcessTime() / 1e6; }
static float clamp01(float t) { return t < 0 ? 0 : t > 1 ? 1 : t; }
static float easeOut(float t) { t = clamp01(t); return 1 - powf(1 - t, 3); }
static float easeBack(float t) { t = clamp01(t); float c1 = 1.70158f, c3 = c1 + 1; return 1 + c3 * powf(t - 1, 3) + c1 * powf(t - 1, 2); }

static void bakeBg() {
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            u32 s = imDirt.px ? imDirt.px[(y % imDirt.h) * imDirt.w + (x % imDirt.w)] : 0x00302018;
            if (y >= LIST_TOP && y < LIST_BOT) {
                u32 r = ((s >> 16) & 255) * 30 / 100, g = ((s >> 8) & 255) * 30 / 100, b = (s & 255) * 30 / 100; s = (r << 16) | (g << 8) | b;
            }
            bg[y * W + x] = 0xFF000000 | (s & 0xFFFFFF);
        }
    for (int i = 0; i < 16; i++) {
        int a = 170 - i * 170 / 16;
        for (int x = 0; x < W; x++) {
            u32 *t = &bg[(LIST_TOP + i) * W + x]; *t = mix(*t, 0, a);
            u32 *b = &bg[(LIST_BOT - 1 - i) * W + x]; *b = mix(*b, 0, a);
        }
    }
}
static const char *spinner(double t) { static const char *d[4] = {"", ".", "..", "..."}; return d[(int)(t * 3) & 3]; }


static float scrollY = 0;
static void drawScene(double t, int sel, double pressT) {
    memcpy(bb, bg, (size_t)W * H * 4);
    // list rows
    cx0 = 0; cy0 = LIST_TOP; cx1 = W; cy1 = LIST_BOT;
    for (int i = 0; i < nsv; i++) {
        Srv &s = sv[i]; float p = easeOut((float)((t - (0.45 + i * 0.12)) / 0.5)); if (p <= 0) continue;
        int a = (int)(p * 255), x = LIST_X + (int)((1 - p) * 260), y = LIST_TOP + 16 + i * ROW_H - (int)scrollY;
        if (y > LIST_BOT || y + ROW_H < LIST_TOP) continue;
        if (i == sel) { fillRect(x - 4, y - 4, ROW_W + 8, 136, 0x808080, a); fillRect(x, y, ROW_W, 128, 0x000000, a); }
        blitRegion(imDirt, 0, 0, imDirt.w, imDirt.h, x, y, 128, 128, s.state == 2 ? a / 2 : a);
        char ltr[2] = {(char)((s.name[0] >= 'a' && s.name[0] <= 'z') ? s.name[0] - 32 : s.name[0]), 0};
        drawCentered(ltr, x + 64, y + 28, 8, 0xFFFFFF, a);
        int tx = x + 140;
        drawStr(s.name, tx, y + 4, 4, 0xFFFFFF, a);
        if (s.state == 0) {
            char b[32]; snprintf(b, sizeof b, "Pinging%s", spinner(t)); drawStr(b, tx, y + 44, 4, 0xAAAAAA, a);
        } else if (s.state == 1) {
            drawStr(s.motd[0], tx, y + 44, 4, 0xAAAAAA, a); drawStr(s.motd[1], tx, y + 84, 4, 0xAAAAAA, a);
            char c[32]; snprintf(c, sizeof c, "%d/%d", s.online, s.max); drawRight(c, x + ROW_W - 64, y + 4, 4, 0xAAAAAA, a);
            snprintf(c, sizeof c, "%dms", s.ping); drawRight(c, x + ROW_W - 64, y + 44, 3, 0x777777, a);
        } else {
            drawStr(s.err[0] ? s.err : "Can't connect to server", tx, y + 44, 4, 0xFF5555, a);
        }
        // signal icon
        int cols = 5; u32 fc = 0;
        if (s.state == 0) { cols = (int)(t * 7) % 6; fc = 0x5C7CFF; }
        else if (s.state == 1) { cols = s.ping <= 150 ? 5 : s.ping <= 300 ? 4 : s.ping <= 600 ? 3 : s.ping <= 1000 ? 2 : 1; fc = s.ping <= 300 ? 0 : s.ping <= 700 ? 0xE8C84A : 0xE05050; }
        else { fc = 0xAA2222; }
        drawPing(x + ROW_W - 56, y + 4, 40, 32, cols, fc, 0x555555, a);
    }
    cx0 = 0; cy0 = 0; cx1 = W; cy1 = H;
    // title
    float tp = easeBack((float)((t - 0.15) / 0.7)); drawCentered("Server Status", W / 2, 70 + (int)(-130 * (1 - tp)), 4, 0xFFFFFF);
    // buttons
    const char *lbl[2] = {"Refresh", "Cancel"}; int bw = 400, gap = 16, x0 = (W - 2 * bw - gap) / 2;
    for (int b = 0; b < 2; b++) {
        float pb = easeOut((float)((t - 0.85 - b * 0.1) / 0.5)); if (pb <= 0) continue;
        int by = BTN_Y + (int)((1 - pb) * 220), bx = x0 + b * (bw + gap); bool pressed = b == 0 && (t - pressT) < 0.15;
        drawBtn(imBtn[pressed ? 1 : 0], bx, by, bw, 80);
        drawCentered(lbl[b], bx + bw / 2, by + 20 + (pressed ? 4 : 0), 4, pressed ? 0xFFFFA0 : 0xFFFFFF);
    }
    float hp = clamp01((float)((t - 1.3) / 0.4));
    if (hp > 0) drawCentered("X Refresh    O Cancel    Up/Down Select", W / 2, 990, 3, 0x888888, (int)(hp * 255));
    // fade in
    float f = 1 - clamp01((float)(t / 0.7)); if (f > 0) fillRect(0, 0, W, H, 0x000000, (int)(f * 255));
}

int main() {
    setvbuf(stdout, NULL, _IONBF, 0);
    if (!videoInit()) for (;;) sceKernelSleep(1);
    bb = (u32 *)malloc((size_t)W * H * 4); bg = (u32 *)malloc((size_t)W * H * 4);
    loadImg("dirt", imDirt); loadImg("btn_normal", imBtn[0]); loadImg("btn_hover", imBtn[1]); loadImg("btn_disabled", imBtn[2]); loadImg("ping", imPing); loadFont();
    ((fnModLoad)sceSysmoduleLoadModuleInternal)(MC_SYSMODULE_NET); sceNetInit(); netPool = ((fnPoolCreate)sceNetPoolCreate)("mcpool", 1024 * 1024, 0);
    scePadInit(); OrbisUserServiceInitializeParams up; memset(&up, 0, sizeof up); sceUserServiceInitialize(&up);
    int uid = 0; sceUserServiceGetInitialUser(&uid); int pad = scePadOpen(uid, 0, 0, NULL);
    audioInit(uid); loadServers(); bakeBg();
    double t0 = nowS(), last = 0, pressT = -10, exitAt = -1; int sel = 0; uint32_t prev = 0; bool startPlayed = false;
    refreshAll();
    for (;;) {
        double t = nowS() - t0, dt = t - last; last = t; if (dt > 0.1) dt = 0.1;
        if (!startPlayed && t > 0.15) { play(sStart); startPlayed = true; }
        uint32_t btn = 0; OrbisPadData pd; if (pad >= 0 && scePadReadState(pad, &pd) == 0) btn = pd.buttons;
        uint32_t pr = btn & ~prev; prev = btn;
        if (t > 0.9 && exitAt < 0) {
            if ((pr & ORBIS_PAD_BUTTON_DOWN) && sel < nsv - 1) { sel++; play(sTick); }
            if ((pr & ORBIS_PAD_BUTTON_UP) && sel > 0) { sel--; play(sTick); }
            if (pr & ORBIS_PAD_BUTTON_CROSS) { pressT = t; play(sClick); play(sRefresh, 0.8f); refreshAll(); }
            if (pr & ORBIS_PAD_BUTTON_CIRCLE) { play(sClick); exitAt = t + 0.25; }
        }
        if (exitAt > 0 && t > exitAt) exit(0);
        uint64_t nu = sceKernelGetProcessTime();
        for (int i = 0; i < nsv; i++) {
            Srv &s = sv[i];
            if (s.state == 0 && nu - s.t0 > 10000000ULL) { s.state = 2; strcpy(s.err, "Timed out"); }
            if (s.state != 0 && !s.shown) { s.shown = 1; if (s.state == 1) play(sBlip); }
        }
        float viewH = LIST_BOT - LIST_TOP, content = nsv * ROW_H + 16, maxS = content > viewH ? content - viewH : 0;
        float tgt = sel * ROW_H - (viewH - ROW_H) / 2; if (tgt < 0) tgt = 0; if (tgt > maxS) tgt = maxS;
        scrollY += (tgt - scrollY) * (dt * 12 > 1 ? 1 : dt * 12);
        drawScene(t, sel, pressT);
        present();
    }
    return 0;
}
