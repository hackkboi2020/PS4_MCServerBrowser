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
#include <orbis/ImeDialog.h>
#include <orbis/CommonDialog.h>
#include <sys/stat.h>
#include <ctype.h>
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_NO_SIMD
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_FAILURE_STRINGS
#include "../third_party/stb_image.h"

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
struct Font { int cw, ch, count; u32 *cps; u8 *a; };
static Img imLogo = {0, 0, 0}, imDirt = {0, 0, 0}, imBtn[3] = {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}}, imPing = {0, 0, 0};
static Font fnt = {0, 0, 0, 0, 0};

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
    uint32_t hd[3]; if (fread(hd, 4, 3, f) != 3) { fclose(f); return false; }
    fnt.cw = hd[0]; fnt.ch = hd[1]; fnt.count = hd[2];
    fnt.cps = (u32 *)malloc((size_t)fnt.count * 4); if (fread(fnt.cps, 4, fnt.count, f) != (size_t)fnt.count) { fclose(f); return false; }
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
static double g_anim = 0;
static int hexv(int c) { if (c >= '0' && c <= '9') return c - '0'; if (c >= 'a' && c <= 'f') return c - 'a' + 10; if (c >= 'A' && c <= 'F') return c - 'A' + 10; return -1; }
static int glyphIdx(u32 cp) {
    int lo = 0, hi = fnt.count - 1;
    while (lo <= hi) { int m = (lo + hi) / 2; u32 c = fnt.cps[m]; if (c == cp) return m; if (c < cp) lo = m + 1; else hi = m - 1; }
    return -1;
}
static u32 nextCp(const u8 *&p) {
    u32 c = *p; if (c < 0x80) { p++; return c; }
    int n = (c >= 0xF0) ? 3 : (c >= 0xE0) ? 2 : (c >= 0xC0) ? 1 : 0; if (!n) { p++; return '?'; }
    u32 cp = c & (0x3F >> n); p++;
    for (int i = 0; i < n; i++) { if ((*p & 0xC0) != 0x80) return '?'; cp = (cp << 6) | (*p & 0x3F); p++; }
    return cp;
}
// Text markers: byte 1 + code char = Minecraft format code (colour, l o n m k r, x-hex); byte 2 + 6 hex digits = RGB colour
static int textWidth(const char *s, int sc) {
    int n = 0; const u8 *p = (const u8 *)s;
    while (*p) {
        if (*p == 1) { p++; if (*p) p++; continue; }
        if (*p == 2) { p++; for (int i = 0; i < 6 && *p; i++) p++; continue; }
        nextCp(p); n++;
    }
    return n * fnt.cw * sc;
}
static void drawGlyph(int gi, int x, int y, int sc, u32 col, int a, bool italic) {
    if (!fnt.a || gi < 0) return;
    const u8 *ga = fnt.a + gi * fnt.cw; int stride = fnt.cw * fnt.count;
    for (int gy = 0; gy < fnt.ch; gy++) {
        int dx = italic ? (fnt.ch - 1 - gy) * sc / 8 : 0;
        for (int gx = 0; gx < fnt.cw; gx++) if (ga[gy * stride + gx] > 127) fillRect(x + gx * sc + dx, y + gy * sc, sc, sc, col, a);
    }
}
static void drawStr(const char *s, int x, int y, int sc, u32 col, int a = 255, bool shadow = true) {
    static const char *obf = "!#$%&*+<>?@ABCDEFGHJKLMNPQRSTUVWXYZabcdefghkmnpqrstuvwxyz0123456789"; const int nobf = strlen(obf);
    for (int pass = shadow ? 0 : 1; pass < 2; pass++) {
        u32 c = col; bool B = false, I = false, U = false, S = false, O = false; int px = x + (pass == 0 ? sc : 0), py = y + (pass == 0 ? sc : 0), k = 0;
        const u8 *p = (const u8 *)s;
        while (*p) {
            if (*p == 1) {
                p++; int code = tolower(*p); if (!code) break; p++;
                if (code >= '0' && code <= '9') { c = PAL[code - '0']; B = I = U = S = O = false; }
                else if (code >= 'a' && code <= 'f') { c = PAL[10 + code - 'a']; B = I = U = S = O = false; }
                else if (code == 'l') B = true; else if (code == 'o') I = true; else if (code == 'n') U = true; else if (code == 'm') S = true; else if (code == 'k') O = true;
                else if (code == 'r') { c = col; B = I = U = S = O = false; }
                else if (code == 'x') {
                    const u8 *q = p; u32 rgb = 0; int ok = 0;
                    for (int i = 0; i < 6; i++) { if (q[0] == 1 && q[1] && hexv(q[1]) >= 0) { rgb = (rgb << 4) | hexv(q[1]); q += 2; ok++; } else break; }
                    if (ok == 6) { c = rgb; p = q; B = I = U = S = O = false; }
                }
                continue;
            }
            if (*p == 2) { p++; u32 rgb = 0; for (int i = 0; i < 6 && *p; i++) { int h = hexv(*p); rgb = (rgb << 4) | (h < 0 ? 0 : h); p++; } c = rgb; continue; }
            u32 cp = nextCp(p); int gi = glyphIdx(cp); if (gi < 0) gi = glyphIdx('?');
            if (O && cp != ' ') { unsigned hs = (unsigned)k * 2654435761u + (unsigned)(g_anim * 14) * 40503u + (unsigned)px * 7u; gi = glyphIdx(obf[(hs >> 8) % nobf]); }
            u32 cc = pass == 0 ? ((c >> 2) & 0x3F3F3F) : c;
            drawGlyph(gi, px, py, sc, cc, a, I); if (B) drawGlyph(gi, px + sc, py, sc, cc, a, I);
            if (U) fillRect(px, py + (fnt.ch - 1) * sc, fnt.cw * sc, sc, cc, a);
            if (S) fillRect(px, py + 4 * sc, fnt.cw * sc, sc, cc, a);
            px += fnt.cw * sc; k++;
        }
    }
}
static void drawCentered(const char *s, int cx, int y, int sc, u32 col, int a = 255) { drawStr(s, cx - textWidth(s, sc) / 2, y, sc, col, a); }
static void drawRight(const char *s, int rx, int y, int sc, u32 col, int a = 255) { drawStr(s, rx - textWidth(s, sc), y, sc, col, a); }

// ---------------------------------------------------------------- audio (synthesised sfx + ADPCM music stream)
struct Snd { int16_t *d; int n; };
struct Voice { const Snd *s; int pos; float vol; };
static Snd sClick, sTick, sRefresh, sStart, sBlip, sLand, sWhoosh, sOk, sDel, sErr, sType;
static Voice vc[8];
static int audH = -1;
static bool musicOn = true; static float mvol = 0, mtarget = 0;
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
static float fType(float t, float) { return expf(-t * 220) * (sinf(6.2832f * 1500 * t) + 0.3f * frand()); }
static float fRefresh(float t, float d) { return sinf(3.1416f * t / d) * (0.5f * sinf(6.2832f * (300 * t + 700 * t * t / d)) + 0.25f * frand()); }
static float fWhoosh(float t, float d) { float e = sinf(3.1416f * t / d); return e * e * (0.35f * sinf(6.2832f * (180 * t + 900 * t * t / d)) + 0.3f * frand()); }
static float fBlip(float t, float) { return expf(-t * 35) * sinf(6.2832f * 1175 * t); }
static float fLand(float t, float) { return expf(-t * 13) * (sinf(6.2832f * (70 - 30 * t) * t) + 0.9f * frand() * expf(-t * 45)); }
static float fOk(float t, float) { return t < 0.11f ? sinf(6.2832f * 784 * t) * expf(-t * 10) : sinf(6.2832f * 1175 * (t - 0.11f)) * expf(-(t - 0.11f) * 9); }
static float fDel(float t, float) { return expf(-t * 8) * sinf(6.2832f * (520 * t - 900 * t * t)); }
static float fErr(float t, float) { return expf(-t * 14) * (fmodf(t * 110, 1.f) < 0.5f ? 1.f : -1.f) * 0.7f; }
static float fStart(float t, float) {
    static const float fr[4] = {523.25f, 659.25f, 783.99f, 1046.5f}; float v = 0;
    for (int k = 0; k < 4; k++) { float tt = t - k * 0.11f; if (tt >= 0) v += expf(-tt * 5) * (sinf(6.2832f * fr[k] * tt) + 0.3f * sinf(12.566f * fr[k] * tt)) * 0.35f; }
    return v;
}
static void play(const Snd &s, float vol = 1.f) {
    if (audH < 0) return;
    for (int i = 0; i < 8; i++) if (!vc[i].s) { vc[i].pos = 0; vc[i].vol = vol; vc[i].s = &s; return; }
}
// IMA ADPCM stereo stream, 1024-frame blocks of 1032 bytes (see tools/ in the repo notes)
static FILE *mf = 0; static int16_t mblk[1024 * 2]; static int mpos = 1024;
static const int stepTab[89] = {7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767};
static const int idxTab[16] = {-1,-1,-1,-1,2,4,6,8,-1,-1,-1,-1,2,4,6,8};
static void musicNext() {
    u8 b[1032];
    if (fread(b, 1, 1032, mf) != 1032) { fseek(mf, 0, SEEK_SET); if (fread(b, 1, 1032, mf) != 1032) { memset(mblk, 0, sizeof mblk); mpos = 0; return; } }
    int pred[2], idx[2];
    for (int c = 0; c < 2; c++) { pred[c] = (int16_t)(b[c * 4] | (b[c * 4 + 1] << 8)); idx[c] = b[c * 4 + 2]; if (idx[c] > 88) idx[c] = 88; }
    for (int f = 0; f < 1024; f++) {
        u8 by = b[8 + f];
        for (int c = 0; c < 2; c++) {
            int code = (by >> (c * 4)) & 15, step = stepTab[idx[c]], vp = step >> 3;
            if (code & 4) vp += step; if (code & 2) vp += step >> 1; if (code & 1) vp += step >> 2;
            pred[c] += (code & 8) ? -vp : vp; if (pred[c] > 32767) pred[c] = 32767; if (pred[c] < -32768) pred[c] = -32768;
            idx[c] += idxTab[code]; if (idx[c] < 0) idx[c] = 0; if (idx[c] > 88) idx[c] = 88;
            mblk[f * 2 + c] = (int16_t)pred[c];
        }
    }
    mpos = 0;
}
static void *audioThread(void *) {
    static int16_t buf[256 * 2];
    for (;;) {
        for (int i = 0; i < 256; i++) {
            float l = 0;
            for (int v = 0; v < 8; v++) {
                const Snd *s = vc[v].s; if (!s) continue;
                if (vc[v].pos < s->n) { l += s->d[vc[v].pos * 2] * vc[v].vol; vc[v].pos++; }
                if (vc[v].pos >= s->n) vc[v].s = 0;
            }
            float r = l;
            if (mf && (mtarget > 0 || mvol > 0.0005f)) {
                if (mpos >= 1024) musicNext();
                mvol += (mtarget - mvol) * 0.00012f; l += mblk[mpos * 2] * mvol; r += mblk[mpos * 2 + 1] * mvol; mpos++;
            }
            if (l > 32000) l = 32000; if (l < -32000) l = -32000; if (r > 32000) r = 32000; if (r < -32000) r = -32000;
            buf[i * 2] = (int16_t)l; buf[i * 2 + 1] = (int16_t)r;
        }
        sceAudioOutOutput(audH, buf);
    }
    return 0;
}
static void audioInit(int userId) {
    sClick = mkSnd(120, fClick, 0.7f); sTick = mkSnd(40, fTick, 0.35f); sRefresh = mkSnd(300, fRefresh, 0.5f);
    sStart = mkSnd(900, fStart, 0.8f); sBlip = mkSnd(110, fBlip, 0.3f); sLand = mkSnd(450, fLand, 0.9f); sWhoosh = mkSnd(550, fWhoosh, 0.6f);
    sOk = mkSnd(330, fOk, 0.6f); sDel = mkSnd(300, fDel, 0.6f); sErr = mkSnd(200, fErr, 0.5f); sType = mkSnd(40, fType, 0.4f);
    mf = fopen("/app0/assets/audio/music.adpcm", "rb"); if (mf) setvbuf(mf, NULL, _IOFBF, 131072);
    if (sceAudioOutInit() != 0) return;
    audH = sceAudioOutOpen(ORBIS_USER_SERVICE_USER_ID_SYSTEM, ORBIS_AUDIO_OUT_PORT_TYPE_MAIN, 0, 256, 48000, ORBIS_AUDIO_OUT_PARAM_FORMAT_S16_STEREO);
    if (audH < 0) return;
    pthread_t th; pthread_create(&th, NULL, audioThread, NULL); pthread_detach(th);
}

// ---------------------------------------------------------------- servers + Minecraft status ping
struct Srv {
    char name[64], host[128]; int port;  // port 0 = automatic (SRV lookup, then 25565)
    volatile int state;                  // 0 pending, 1 online, 2 offline
    int online, max, ping, proto, nplayers; char motd[2][512]; char err[64], ver[64]; char players[12][24]; u32 iconPx[64 * 64]; int hasIcon;
    volatile int gen, busy, again, dead; uint64_t t0, lastOk; int shown;
};
static Srv *sv[16]; static int nsv = 0;
static int netPool = -1;
#define MC_SYSMODULE_NET 0x8000001C  // libSceNet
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
                if (v == 0xA7) put(out, cap, 1);
                else if (v >= 32 && v < 128) put(out, cap, (char)v);
                else if (v >= 0xD800 && v <= 0xDBFF) put(out, cap, '?');
                else if (v >= 0xDC00 && v <= 0xDFFF) { }
                else if (v < 0x800) { put(out, cap, (char)(0xC0 | (v >> 6))); put(out, cap, (char)(0x80 | (v & 0x3F))); }
                else { put(out, cap, (char)(0xE0 | (v >> 12))); put(out, cap, (char)(0x80 | ((v >> 6) & 0x3F))); put(out, cap, (char)(0x80 | (v & 0x3F))); }
            } else { if (c >= 32) put(out, cap, c); p++; }
        } else if (c == 0xC2 && (u8)p[1] == 0xA7) { put(out, cap, 1); p += 2; }
        else if (c >= 0x80) { put(out, cap, (char)c); p++; }
        else { if (c >= 32) put(out, cap, c); p++; }
    }
    if (*p == '"') p++;
    return p;
}
static void stripMarkers(char *s) {
    char *w = s; for (u8 *r = (u8 *)s; *r; r++) { if (*r == 1) { if (r[1]) r++; continue; } *w++ = *r; } *w = 0;
}
static char colorCode(const char *name) {
    static const char *nm[16] = {"black", "dark_blue", "dark_green", "dark_aqua", "dark_red", "dark_purple", "gold", "gray",
                                 "dark_gray", "blue", "green", "aqua", "red", "light_purple", "yellow", "white"};
    for (int i = 0; i < 16; i++) if (!strcmp(name, nm[i])) return i < 10 ? '0' + i : 'a' + i - 10;
    return 0;
}
struct Sty { char pal; char hex[8]; signed char b, i, u, s, o; };
static void skipWs(const char *&p) { while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++; }
static void skipValue(const char *&p) {
    skipWs(p);
    if (*p == '"') { p++; while (*p && *p != '"') { if (*p == '\\' && p[1]) p++; p++; } if (*p) p++; return; }
    if (*p == '{' || *p == '[') {
        int d = 0; bool in = false;
        for (; *p; p++) {
            if (in) { if (*p == '\\' && p[1]) p++; else if (*p == '"') in = false; }
            else { if (*p == '"') in = true; else if (*p == '{' || *p == '[') d++; else if (*p == '}' || *p == ']') { d--; if (!d) { p++; break; } } }
        }
        return;
    }
    while (*p && *p != ',' && *p != '}' && *p != ']') p++;
}
static void setColor(Sty &st, const char *name) {
    if (name[0] == '#' && strlen(name) == 7) { memcpy(st.hex, name + 1, 6); st.hex[6] = 0; st.pal = 0; }
    else { char c = colorCode(name); if (c) { st.pal = c; st.hex[0] = 0; } }
}
static void emitSty(const Sty &st, const char *txt, char *out, int cap, bool &last) {
    bool styled = st.pal || st.hex[0] || st.b > 0 || st.i > 0 || st.u > 0 || st.s > 0 || st.o > 0;
    if (styled || last) {
        put(out, cap, 1); put(out, cap, 'r');
        if (st.pal) { put(out, cap, 1); put(out, cap, st.pal); } else if (st.hex[0]) { put(out, cap, 2); for (int i = 0; i < 6; i++) put(out, cap, st.hex[i]); }
        if (st.b > 0) { put(out, cap, 1); put(out, cap, 'l'); } if (st.i > 0) { put(out, cap, 1); put(out, cap, 'o'); }
        if (st.u > 0) { put(out, cap, 1); put(out, cap, 'n'); } if (st.s > 0) { put(out, cap, 1); put(out, cap, 'm'); }
        if (st.o > 0) { put(out, cap, 1); put(out, cap, 'k'); }
    }
    for (const char *q = txt; *q; q++) put(out, cap, *q);
    last = styled;
}
static void walkComp(const char *&p, Sty st, char *out, int cap, int depth, bool &last) {
    skipWs(p);
    if (depth > 8) { skipValue(p); return; }
    if (*p == '"') { char tmp[700]; tmp[0] = 0; p = parseStr(p, tmp, sizeof tmp); emitSty(st, tmp, out, cap, last); return; }
    if (*p == '[') {
        p++;
        for (;;) { skipWs(p); if (*p == ']') { p++; break; } if (!*p) break; walkComp(p, st, out, cap, depth + 1, last); skipWs(p); if (*p == ',') p++; }
        return;
    }
    if (*p == '{') {
        p++; const char *textP = 0, *extraP = 0; Sty me = st;
        for (;;) {
            skipWs(p); if (*p == '}') { p++; break; } if (*p != '"') break;
            char key[24]; key[0] = 0; p = parseStr(p, key, sizeof key); skipWs(p); if (*p == ':') p++; skipWs(p);
            bool tv = (*p == 't') || (*p == '"' && p[1] == 't');
            if (!strcmp(key, "text")) { textP = p; skipValue(p); }
            else if (!strcmp(key, "extra")) { extraP = p; skipValue(p); }
            else if (!strcmp(key, "color")) { if (*p == '"') { char c[24]; c[0] = 0; p = parseStr(p, c, sizeof c); setColor(me, c); } else skipValue(p); }
            else if (!strcmp(key, "bold")) { me.b = tv; skipValue(p); }
            else if (!strcmp(key, "italic")) { me.i = tv; skipValue(p); }
            else if (!strcmp(key, "underlined")) { me.u = tv; skipValue(p); }
            else if (!strcmp(key, "strikethrough")) { me.s = tv; skipValue(p); }
            else if (!strcmp(key, "obfuscated")) { me.o = tv; skipValue(p); }
            else skipValue(p);
            skipWs(p); if (*p == ',') p++;
        }
        if (textP && *textP == '"') { char tmp[700]; tmp[0] = 0; parseStr(textP, tmp, sizeof tmp); emitSty(me, tmp, out, cap, last); }
        if (extraP) { const char *q = extraP; walkComp(q, me, out, cap, depth + 1, last); }
        return;
    }
    skipValue(p);
}
static void extractMotd(const char *j, char *out, int cap) {
    out[0] = 0; const char *p = jkey(j, "description"); if (!p) return;
    Sty st; memset(&st, 0, sizeof st); bool last = false; walkComp(p, st, out, cap, 0, last);
}
static void cleanLine(char *l) {  // drop leading/trailing spaces (keeping format markers)
    char *w = l; bool lead = true; u8 *r = (u8 *)l;
    while (*r) {
        if (*r == 1) { *w++ = *r++; if (*r) *w++ = *r++; continue; }
        if (*r == 2) { *w++ = *r++; for (int i = 0; i < 6 && *r; i++) *w++ = *r++; continue; }
        if (lead && *r == ' ') { r++; continue; }
        lead = false; *w++ = *r++;
    }
    *w = 0; int n = strlen(l); while (n > 0 && l[n - 1] == ' ') l[--n] = 0;
}
static void splitMotd(const char *m, char l[2][512]) {
    l[0][0] = l[1][0] = 0; const char *nl = strchr(m, '\n');
    int n0 = nl ? (int)(nl - m) : (int)strlen(m); if (n0 > 511) n0 = 511;
    memcpy(l[0], m, n0); l[0][n0] = 0;
    if (nl) { strncpy(l[1], nl + 1, 511); l[1][511] = 0; char *z = strchr(l[1], '\n'); if (z) *z = 0; }
    cleanLine(l[0]); cleanLine(l[1]);
}

// ---- DNS over UDP (fallback when the system resolver fails; also used for SRV records)
static int dnsName(u8 *b, const char *n) {
    int p = 0;
    while (*n) { const char *d = strchr(n, '.'); int l = d ? (int)(d - n) : (int)strlen(n); if (l <= 0 || l > 63) return -1; b[p++] = l; memcpy(b + p, n, l); p += l; n += l; if (d) n++; }
    b[p++] = 0; return p;
}
static int skipName(const u8 *b, int len, int p) { while (p < len) { u8 c = b[p]; if (c == 0) return p + 1; if ((c & 0xC0) == 0xC0) return p + 2; p += c + 1; } return -1; }
static void readName(const u8 *b, int len, int p, char *out, int cap) {
    int n = 0, jumps = 0; out[0] = 0;
    while (p < len) {
        u8 c = b[p]; if (c == 0) break;
        if ((c & 0xC0) == 0xC0) { if (p + 1 >= len || ++jumps > 10) return; p = ((c & 0x3F) << 8) | b[p + 1]; continue; }
        p++; if (p + c > len) return; if (n && n < cap - 1) out[n++] = '.';
        for (int i = 0; i < c && n < cap - 1; i++) out[n++] = b[p + i];
        out[n] = 0; p += c;
    }
}
static bool dnsQuery(const char *name, int type, uint32_t *ip, int *port, char *target, int tcap) {
    static const char *servers[2] = {"1.1.1.1", "8.8.8.8"};
    for (int si = 0; si < 2; si++) {
        int s = socket(AF_INET, SOCK_DGRAM, 0); if (s < 0) return false;
        struct timeval tv = {2, 0}; setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        u8 q[300]; int n = 0; static const u8 hd[12] = {0x12, 0x34, 0x01, 0x00, 0, 1, 0, 0, 0, 0, 0, 0};
        memcpy(q, hd, 12); n = 12; int nl = dnsName(q + n, name); if (nl < 0) { close(s); return false; } n += nl;
        q[n++] = type >> 8; q[n++] = type & 255; q[n++] = 0; q[n++] = 1;
        struct sockaddr_in sa; memset(&sa, 0, sizeof sa); sa.sin_len = sizeof sa; sa.sin_family = AF_INET; sa.sin_port = (uint16_t)((53 >> 8) | (53 << 8)); sa.sin_addr.s_addr = inet_addr(servers[si]);
        sendto(s, q, n, 0, (struct sockaddr *)&sa, sizeof sa);
        u8 r[1500]; int rl = recv(s, r, sizeof r, 0); close(s);
        if (rl < 12 || (r[3] & 15) != 0) continue;
        int qd = (r[4] << 8) | r[5], an = (r[6] << 8) | r[7], p = 12;
        for (int i = 0; i < qd; i++) { p = skipName(r, rl, p); if (p < 0) break; p += 4; }
        for (int i = 0; i < an && p > 0; i++) {
            p = skipName(r, rl, p); if (p < 0 || p + 10 > rl) break;
            int t = (r[p] << 8) | r[p + 1], rd = (r[p + 8] << 8) | r[p + 9]; p += 10; if (p + rd > rl) break;
            if (t == type) {
                if (type == 1 && rd == 4) { memcpy(ip, r + p, 4); return true; }
                if (type == 33 && rd >= 7) { if (port) *port = (r[p + 4] << 8) | r[p + 5]; readName(r, rl, p + 6, target, tcap); return true; }
            }
            p += rd;
        }
    }
    return false;
}
static bool resolveHost(const char *host, uint32_t *ip) {
    in_addr_t ia = inet_addr(host); if (ia != (in_addr_t)-1) { *ip = ia; return true; }
    int rid = ((fnResCreate)sceNetResolverCreate)("mcres", netPool, 0);
    if (rid >= 0) {
        uint32_t a = 0; int rc = ((fnResNtoa)sceNetResolverStartNtoa)(rid, host, &a, 0, 0, 0); ((fnResDestroy)sceNetResolverDestroy)(rid);
        if (rc >= 0 && a) { *ip = a; return true; }
    }
    return dnsQuery(host, 1, ip, 0, 0, 0);
}

static int b64val(int c) { if (c >= 'A' && c <= 'Z') return c - 'A'; if (c >= 'a' && c <= 'z') return c - 'a' + 26; if (c >= '0' && c <= '9') return c - '0' + 52; if (c == '+' || c == '-') return 62; if (c == '/' || c == '_') return 63; return -1; }
static int b64decode(const char *p, u8 *out, int cap) {
    int n = 0, acc = 0, bits = 0;
    for (; *p && *p != '"'; p++) {
        if (*p == '\\') { if (p[1]) p++; continue; }
        int v = b64val((u8)*p); if (v < 0) continue;
        acc = ((acc << 6) | v) & 0xFFFFFF; bits += 6; if (bits >= 8) { bits -= 8; if (n < cap) out[n++] = (acc >> bits) & 255; }
    }
    return n;
}
static bool decodeIcon(const u8 *data, int n, u32 *out) {  // PNG or JPEG, any size -> 64x64 ARGB
    int w = 0, h = 0, ch = 0; u8 *px = stbi_load_from_memory(data, n, &w, &h, &ch, 4); if (!px) return false;
    if (w < 1 || h < 1) { stbi_image_free(px); return false; }
    for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) { u8 *q = px + ((size_t)(y * h / 64) * w + (x * w / 64)) * 4; out[y * 64 + x] = ((u32)q[3] << 24) | ((u32)q[0] << 16) | ((u32)q[1] << 8) | q[2]; }
    stbi_image_free(px); return true;
}
static void loadCustomIcon(const char *name, Srv *r) {  // /data/mcstatus/icons/<name>.png|jpg|jpeg overrides the server's own icon
    char safe[64]; int n = 0; for (const char *c = name; *c && n < 60; c++) safe[n++] = (isalnum((u8)*c) || *c == '-' || *c == '_') ? *c : '_'; safe[n] = 0;
    static const char *ext[3] = {"png", "jpg", "jpeg"};
    for (int e = 0; e < 3; e++) {
        char path[160]; snprintf(path, sizeof path, "/data/mcstatus/icons/%s.%s", safe, ext[e]);
        FILE *f = fopen(path, "rb"); if (!f) continue;
        fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
        if (sz > 0 && sz < 8 * 1024 * 1024) { u8 *b = (u8 *)malloc(sz); if (fread(b, 1, sz, f) == (size_t)sz && decodeIcon(b, (int)sz, r->iconPx)) r->hasIcon = 1; free(b); }
        fclose(f); if (r->hasIcon) return;
    }
}
static int queryServer(const char *host, int port, Srv *o) {
    o->err[0] = 0; char connHost[128]; strncpy(connHost, host, 127); connHost[127] = 0; int cport = port ? port : 25565;
    if (!port && inet_addr(host) == (in_addr_t)-1) {
        char q[200]; snprintf(q, sizeof q, "_minecraft._tcp.%s", host); uint32_t d; int sp = 0; char tg[128]; tg[0] = 0;
        if (dnsQuery(q, 33, &d, &sp, tg, sizeof tg) && sp > 0 && tg[0]) { strncpy(connHost, tg, 127); cport = sp; }
    }
    uint32_t ip = 0; if (!resolveHost(connHost, &ip)) { strcpy(o->err, "Can't resolve hostname"); return 0; }
    int s = socket(AF_INET, SOCK_STREAM, 0); if (s < 0) { strcpy(o->err, "Network error"); return 0; }
    struct sockaddr_in sa; memset(&sa, 0, sizeof sa);
    sa.sin_len = sizeof sa; sa.sin_family = AF_INET; sa.sin_port = (uint16_t)((cport >> 8) | (cport << 8)); sa.sin_addr.s_addr = ip;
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
    body[n++] = cport >> 8; body[n++] = cport & 255; n += putVar(body + n, 1);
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
    if (pl) {
        const char *v = jkey(pl, "online"); if (v) o->online = atoi(v); v = jkey(pl, "max"); if (v) o->max = atoi(v);
        const char *sm = jkey(pl, "sample");
        if (sm && *sm == '[') {
            const char *end = strchr(sm, ']'); const char *q = sm;
            while (o->nplayers < 12) {
                const char *k = strstr(q, "\"name\""); if (!k || (end && k > end)) break;
                const char *val = jkey(k, "name"); if (!val || *val != '"') break;
                char tmp[40]; tmp[0] = 0; q = parseStr(val, tmp, sizeof tmp); stripMarkers(tmp);
                strncpy(o->players[o->nplayers], tmp, 23); o->players[o->nplayers][23] = 0; o->nplayers++;
            }
        }
    }
    const char *ve = jkey(json, "version");
    if (ve) {
        const char *nm = jkey(ve, "name"); if (nm && *nm == '"') { o->ver[0] = 0; parseStr(nm, o->ver, sizeof o->ver); stripMarkers(o->ver); }
        const char *pr = jkey(ve, "protocol"); if (pr) o->proto = atoi(pr);
    }
    const char *fv = jkey(json, "favicon");
    if (fv && *fv == '"') {
        const char *b64 = strstr(fv, "base64,");
        if (b64 && b64 - fv < 80) { b64 += 7; size_t cap2 = strlen(b64) * 3 / 4 + 16; if (cap2 < 600000) { u8 *raw = (u8 *)malloc(cap2); int n2 = b64decode(b64, raw, (int)cap2); if (n2 > 8 && decodeIcon(raw, n2, o->iconPx)) o->hasIcon = 1; free(raw); } }
    }
    char *mt = (char *)malloc(4096); mt[0] = 0; extractMotd(json, mt, 4096); splitMotd(mt, o->motd); free(mt);
    int lat = first ? (int)((first - ts) / 1000) : 0;
    u8 pp[10] = {9, 1, 0, 0, 0, 0, 0, 0, 0, 0}; uint64_t tp = sceKernelGetProcessTime();
    if (send(s, pp, 10, 0) == 10) { u8 rb[16]; int r = recv(s, rb, 16, 0); if (r >= 2) lat = (int)((sceKernelGetProcessTime() - tp) / 1000); }
    o->ping = lat < 1 ? 1 : lat;
    free(buf); close(s); return 1;
}
static void *worker(void *arg) {
    Srv *s = (Srv *)arg;
    for (;;) {
        int g = s->gen; char h[128]; strncpy(h, s->host, 127); h[127] = 0; int pt = s->port;
        Srv *r = (Srv *)calloc(1, sizeof(Srv)); int ok = queryServer(h, pt, r); loadCustomIcon(s->name, r);
        if (g == s->gen) {
            s->online = r->online; s->max = r->max; s->ping = r->ping; s->proto = r->proto; s->nplayers = r->nplayers;
            memcpy(s->motd, r->motd, sizeof s->motd); memcpy(s->err, r->err, sizeof s->err); memcpy(s->ver, r->ver, sizeof s->ver); memcpy(s->players, r->players, sizeof s->players);
            if (r->hasIcon) { memcpy(s->iconPx, r->iconPx, sizeof s->iconPx); s->hasIcon = 1; } else if (ok) s->hasIcon = 0;
            if (ok) s->lastOk = sceKernelGetProcessTime();
            s->state = ok ? 1 : 2;
        }
        free(r);
        if (s->again) { s->again = 0; continue; }
        break;
    }
    int dead = s->dead; s->busy = 0; if (dead) free(s);
    return 0;
}
static void refreshOne(Srv *s, bool soft) {
    s->gen++; if (!soft) { s->state = 0; s->shown = 0; } s->t0 = sceKernelGetProcessTime();
    if (s->busy) s->again = 1;
    else { s->busy = 1; pthread_t th; pthread_create(&th, NULL, worker, s); pthread_detach(th); }
}
static void refreshAll(bool soft) { for (int i = 0; i < nsv; i++) refreshOne(sv[i], soft); }
static void trim(char *s) {
    int n = strlen(s); while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\n' || s[n - 1] == '\r')) s[--n] = 0;
    char *p = s; while (*p == ' ') p++; if (p != s) memmove(s, p, strlen(p) + 1);
}
static void parseHostPort(const char *in, char *host, int cap, int *port) {
    strncpy(host, in, cap - 1); host[cap - 1] = 0; trim(host); *port = 0;
    char *c = strrchr(host, ':'); if (c && c[1] >= '0' && c[1] <= '9') { *port = atoi(c + 1); *c = 0; }
}
static Srv *newServer(const char *name, const char *hostport) {
    if (nsv >= 16) return 0; Srv *s = (Srv *)calloc(1, sizeof(Srv));
    parseHostPort(hostport, s->host, sizeof s->host, &s->port);
    strncpy(s->name, name, 63); trim(s->name); for (char *c = s->name; *c; c++) if (*c == '|') *c = '-';
    if (!s->name[0]) strncpy(s->name, s->host, 63);
    sv[nsv++] = s; return s;
}
static bool saveServers() {
    mkdir("/data/mcstatus", 0777);
    FILE *f = fopen("/data/mcstatus/servers.txt", "w"); if (!f) return false;
    fprintf(f, "# Name|host[:port]\n");
    for (int i = 0; i < nsv; i++) { if (sv[i]->port) fprintf(f, "%s|%s:%d\n", sv[i]->name, sv[i]->host, sv[i]->port); else fprintf(f, "%s|%s\n", sv[i]->name, sv[i]->host); }
    fclose(f); return true;
}
static void loadServers() {
    const char *paths[2] = {"/data/mcstatus/servers.txt", "/app0/assets/misc/servers.txt"};
    for (int k = 0; k < 2; k++) {
        FILE *f = fopen(paths[k], "r"); if (!f) continue; char line[256];
        while (fgets(line, sizeof line, f)) {
            trim(line); if (!line[0] || line[0] == '#') continue;
            char *bar = strchr(line, '|'); if (bar) { *bar = 0; newServer(line, bar + 1); } else newServer(line, line);
        }
        fclose(f); return;
    }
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

static u32 *bgFull = 0, *bgSplash = 0;
static int g_uid = 0; static double g_t0 = 0;
enum { M_LIST, M_EDIT, M_CONFIRM };
static int mode = M_LIST, sel = 0, edFocus = 0, edIdx = -1, cfFocus = 1; static bool showDetails = false;
static char edName[64], edHost[128];
static bool splashDone = false; static double splashEnd = -1, tMenu = 0;
static char toastMsg[96]; static double toastT = -100;
static double btnT[5] = {-10, -10, -10, -10, -10};
static float scrollY = 0;
static void toast(const char *m) { snprintf(toastMsg, sizeof toastMsg, "%s", m); toastT = nowS() - g_t0; }

static void bakeBg() {
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            u32 s = imDirt.px ? imDirt.px[(y % imDirt.h) * imDirt.w + (x % imDirt.w)] : 0x00302018; s &= 0xFFFFFF;
            u32 r = (s >> 16) & 255, g = (s >> 8) & 255, b = s & 255;
            bgFull[y * W + x] = 0xFF000000 | s;
            int pct = 30; u32 lr = r * pct / 100, lg = g * pct / 100, lb = b * pct / 100;
            bg[y * W + x] = (y >= LIST_TOP && y < LIST_BOT) ? (0xFF000000 | (lr << 16) | (lg << 8) | lb) : (0xFF000000 | s);
            float dx = (x - 960) / 960.f, dy = (y - 540) / 540.f; int sp = 90 - (int)((dx * dx + dy * dy) * 45); if (sp < 25) sp = 25; sp = sp * 45 / 100;
            bgSplash[y * W + x] = 0xFF000000 | ((r * sp / 100) << 16) | ((g * sp / 100) << 8) | (b * sp / 100);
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
static void drawToast(double t) {
    double a = t - toastT; if (a > 2.6 || a < 0) return;
    int al = a < 0.2 ? (int)(a / 0.2 * 255) : a > 2.2 ? (int)((2.6 - a) / 0.4 * 255) : 255;
    drawCentered(toastMsg, W / 2, 1040, 3, 0xFFFF55, al);
}
static void drawField(int x, int y, int w, const char *text, bool focus, double t) {
    fillRect(x, y, w, 72, focus ? 0xFFFFFF : 0xA0A0A0); fillRect(x + 4, y + 4, w - 8, 64, 0x000000);
    int vis = (w - 40) / (fnt.cw * 4), n = strlen(text); const char *p = n > vis ? text + (n - vis) : text;
    drawStr(p, x + 16, y + 18, 4, 0xFFFFFF, 255, true);
    if (focus && ((int)(t * 2) & 1)) drawStr("_", x + 16 + (int)strlen(p) * fnt.cw * 4, y + 18, 4, 0xFFFFFF, 255, true);
}
static void drawBtnLabel(int style, const char *label, const char *hint, int bx, int by, int bw, bool enabled, bool pressed, bool focus) {
    int tex = !enabled ? 2 : (pressed || focus) ? 1 : 0;
    drawBtn(imBtn[tex], bx, by, bw, 80);
    u32 col = !enabled ? 0xA0A0A0 : (pressed || focus) ? 0xFFFFA0 : 0xFFFFFF;
    if (hint) { drawCentered(label, bx + bw / 2, by + 10 + (pressed ? 3 : 0), 4, col); drawCentered(hint, bx + bw / 2, by + 54, 2, enabled ? 0x909090 : 0x606060); }
    else drawCentered(label, bx + bw / 2, by + 22 + (pressed ? 3 : 0), 4, col);
    (void)style;
}

static float bounce(float t) {
    t = clamp01(t);
    if (t < 1 / 2.75f) return 7.5625f * t * t;
    if (t < 2 / 2.75f) { t -= 1.5f / 2.75f; return 7.5625f * t * t + 0.75f; }
    if (t < 2.5f / 2.75f) { t -= 2.25f / 2.75f; return 7.5625f * t * t + 0.9375f; }
    t -= 2.625f / 2.75f; return 7.5625f * t * t + 0.984375f;
}
static void drawSplash(double t) {
    memcpy(bb, bgSplash, (size_t)W * H * 4);
    for (int k = 0; k < 28; k++) {  // drifting pixels
        int x = (k * 173 + 40) % W; float yy = H - fmodf((float)t * 45 + k * 71, H + 40); int sz = 6 + (k % 3) * 4;
        fillRect(x, (int)yy, sz, sz, (k & 1) ? 0x55FF55 : 0x8B5A2B, 55);
    }
    const double T0 = 0.9, FALL = 1.1; const int size = 480, groundY = 150;
    float fp = (float)((t - T0) / FALL), bp = bounce(fp);
    int ly = -size - 40 + (int)((groundY + size + 40) * bp);
    if (fp >= 1) ly = groundY + (int)(sinf((float)(t - T0 - FALL) * 2.2f) * 10);
    static int landStage = 0; double ti = T0 + 0.364 * FALL;
    if (landStage == 0 && t > ti) { play(sLand); landStage = 1; }
    if (landStage == 1 && t > T0 + 0.727 * FALL) { play(sLand, 0.4f); landStage = 2; }
    int shx = 0, shy = 0; double sa = t - ti; if (sa > 0 && sa < 0.35) { float m = (float)(1 - sa / 0.35) * 10; shx = (int)(sinf((float)sa * 90) * m); shy = (int)(cosf((float)sa * 70) * m); }
    int cx = W / 2 + shx, lx = cx - size / 2;
    int sw = 200 + (int)(220 * (fp > 1 ? 1 : fp < 0 ? 0 : fp)); int sy = groundY + size - 20 + shy;
    fillRect(cx - sw / 2, sy, sw, 20, 0x000000, 70); fillRect(cx - sw / 2 + 24, sy - 8, sw - 48, 36, 0x000000, 40);
    blitRegion(imLogo, 0, 0, imLogo.w, imLogo.h, lx, ly + shy, size, size, 255);
    if (sa > 0 && sa < 0.9) {  // dust burst at impact
        for (int k = 0; k < 24; k++) {
            float vx = (k - 11.5f) * 42, vy = -(160 + (k * 53) % 220), age = (float)sa;
            int x = W / 2 + (int)(vx * age), y = groundY + size - 30 + (int)(vy * age + 450 * age * age);
            fillRect(x, y, 14, 14, (k & 1) ? 0x6FCB4A : 0x7A5236, (int)((1 - age / 0.9f) * 230));
        }
    }
    const char *title = "MC Server Status"; int full = strlen(title), nch = 0;
    if (t >= 2.5) { nch = (int)((t - 2.5) / 0.085) + 1; if (nch > full) nch = full; }
    static int typed = 0; while (typed < nch) { play(sType, 0.7f); typed++; }
    char tb[32]; memcpy(tb, title, nch); tb[nch] = 0; int tx = (W - textWidth(title, 5)) / 2;
    if (nch) drawStr(tb, tx, 700, 5, 0xFFFFFF);
    if (nch < full && ((int)(t * 4) & 1) && t >= 2.4) drawStr("_", tx + nch * fnt.cw * 5, 700, 5, 0xFFFFFF);
    int sa2 = (int)(clamp01((float)((t - 4.0) / 0.6)) * 255); drawCentered("Live Minecraft server browser", W / 2, 765, 3, 0xAAAAAA, sa2);
    int ta = (int)(clamp01((float)((t - 2.0) / 0.6)) * 255);
    bool ready = true; for (int i = 0; i < nsv; i++) if (sv[i]->state == 0) ready = false;
    float target = clamp01((float)((t - 2.2) / 4.4)); if (!ready && target > 0.92f) target = 0.92f;
    static float prog = 0; prog += (target - prog) * 0.1f;
    int bx = (W - 800) / 2, by = 880;
    fillRect(bx - 6, by - 6, 812, 36, 0x808080, ta); fillRect(bx - 2, by - 2, 804, 28, 0x000000, ta);
    fillRect(bx, by, (int)(800 * prog), 24, 0x55FF55, ta); fillRect(bx, by, (int)(800 * prog), 8, 0xAAFFAA, ta);
    const char *st = t < 3.3 ? "Loading textures..." : t < 4.6 ? "Tuning the sound..." : t < 5.8 ? "Connecting to the network..." : ready ? "Almost there..." : "Pinging servers...";
    drawCentered(st, W / 2, 925, 3, 0x888888, ta);
    if (t > 2.5) drawCentered("Press X to skip", W / 2, 1030, 2, 0x555555, (int)(60 + 40 * sinf((float)t * 3)));
    if (splashEnd < 0 && t > 6.9 && ready && prog > 0.98f) splashEnd = t; if (splashEnd < 0 && t > 10.0) splashEnd = t;
    if (splashEnd >= 0) {
        float f = clamp01((float)((t - splashEnd) / 0.5)); fillRect(0, 0, W, H, 0x000000, (int)(f * 255));
        if (f >= 1) { splashDone = true; tMenu = t; play(sWhoosh); mtarget = musicOn ? 0.32f : 0.f; if (audH < 0) toast("Audio failed to open"); else if (!mf) toast("Music file missing"); }
    }
    float f0 = 1 - clamp01((float)(t / 0.6)); if (f0 > 0) fillRect(0, 0, W, H, 0x000000, (int)(f0 * 255));
}

static void drawMotdLine(const char *s, int x, int y, int availW, u32 col, int a, double t, int phase) {
    if (!s[0]) return; int w = textWidth(s, 4);
    if (w <= availW) { drawStr(s, x, y, 4, col, a); return; }
    int sx0 = cx0, sx1 = cx1; cx0 = x; cx1 = x + availW; int gap = 120; float off = fmodf((float)t * 70.f + phase * 37, (float)(w + gap));
    drawStr(s, x - (int)off, y, 4, col, a); drawStr(s, x - (int)off + w + gap, y, 4, col, a); cx0 = sx0; cx1 = sx1;
}
static void drawList(double tm, double t) {
    memcpy(bb, bg, (size_t)W * H * 4);
    cx0 = 0; cy0 = LIST_TOP; cx1 = W; cy1 = LIST_BOT;
    if (!nsv) {
        drawCentered("No servers yet", W / 2, 400, 4, 0xFFFFFF); drawCentered("Press Triangle to add one", W / 2, 460, 3, 0xAAAAAA);
    }
    for (int i = 0; i < nsv; i++) {
        Srv &s = *sv[i]; float p = easeOut((float)((tm - (0.45 + i * 0.12)) / 0.5)); if (p <= 0) continue;
        int a = (int)(p * 255), x = LIST_X + (int)((1 - p) * 260), y = LIST_TOP + 16 + i * ROW_H - (int)scrollY;
        if (y > LIST_BOT || y + ROW_H < LIST_TOP) continue;
        if (i == sel) { fillRect(x - 4, y - 4, ROW_W + 8, 136, 0x808080, a); fillRect(x, y, ROW_W, 128, 0x000000, a); }
        if (s.hasIcon) { Img ic = {64, 64, s.iconPx}; blitRegion(ic, 0, 0, 64, 64, x, y, 128, 128, s.state == 2 ? a / 2 : a); }
        else {
            blitRegion(imDirt, 0, 0, imDirt.w, imDirt.h, x, y, 128, 128, s.state == 2 ? a / 2 : a);
            char ltr[2] = {(char)((s.name[0] >= 'a' && s.name[0] <= 'z') ? s.name[0] - 32 : s.name[0]), 0};
            drawCentered(ltr, x + 64, y + 28, 8, 0xFFFFFF, a);
        }
        int tx = x + 140;
        drawStr(s.name, tx, y + 4, 4, 0xFFFFFF, a);
        if (s.state == 0) { char b[32]; snprintf(b, sizeof b, "Pinging%s", spinner(t)); drawStr(b, tx, y + 44, 4, 0xAAAAAA, a); }
        else if (s.state == 1) {
            drawMotdLine(s.motd[0], tx, y + 44, ROW_W - 280, 0xAAAAAA, a, t, i); drawMotdLine(s.motd[1], tx, y + 84, ROW_W - 164, 0xAAAAAA, a, t, i + 3);
            char c[32]; snprintf(c, sizeof c, "%d/%d", s.online, s.max); drawRight(c, x + ROW_W - 64, y + 4, 4, 0xAAAAAA, a);
            snprintf(c, sizeof c, "%dms", s.ping); drawRight(c, x + ROW_W - 64, y + 44, 3, 0x777777, a);
        } else drawStr(s.err[0] ? s.err : "Can't connect to server", tx, y + 44, 4, 0xFF5555, a);
        int cols = 5; u32 fc = 0;
        if (s.state == 0) { cols = (int)(t * 7) % 6; fc = 0x5C7CFF; }
        else if (s.state == 1) { cols = s.ping <= 150 ? 5 : s.ping <= 300 ? 4 : s.ping <= 600 ? 3 : s.ping <= 1000 ? 2 : 1; fc = s.ping <= 300 ? 0 : s.ping <= 700 ? 0xE8C84A : 0xE05050; }
        else fc = 0xAA2222;
        drawPing(x + ROW_W - 56, y + 4, 40, 32, cols, fc, 0x555555, a);
    }
    cx0 = 0; cy0 = 0; cx1 = W; cy1 = H;
    float tp = easeBack((float)((tm - 0.15) / 0.7)); drawCentered("Server Status", W / 2, 70 + (int)(-130 * (1 - tp)), 4, 0xFFFFFF);
    static const char *BL[5] = {"Add Server", "Edit", "Delete", "Refresh", "Cancel"}, *BH[5] = {"Triangle", "Square", "R1", "X", "O"};
    static const int BX[5] = {344, 760, 1176, 552, 968}, BY[5] = {845, 845, 845, 945, 945};
    for (int b = 0; b < 5; b++) {
        float pb = easeOut((float)((tm - 0.85 - b * 0.08) / 0.5)); if (pb <= 0) continue;
        bool en = (b == 1 || b == 2) ? nsv > 0 : true;
        drawBtnLabel(0, BL[b], BH[b], BX[b], BY[b] + (int)((1 - pb) * 220), 400, en, (t - btnT[b]) < 0.15, false);
    }
    float hp = clamp01((float)((tm - 1.3) / 0.4));
    if (hp > 0 && (t - toastT) > 2.6) drawCentered("Options  Details     L1  Music     Up/Down  Select", W / 2, 1040, 3, 0x888888, (int)(hp * 255));
    drawToast(t);
    float f = 1 - clamp01((float)(tm / 0.7)); if (f > 0) fillRect(0, 0, W, H, 0x000000, (int)(f * 255));
    if (showDetails && nsv) {
        Srv &s = *sv[sel]; fillRect(0, 0, W, H, 0x000000, 175);
        int px = 210, py = 110, pw = 1500, ph = 800;
        fillRect(px, py, pw, ph, 0x808080); fillRect(px + 4, py + 4, pw - 8, ph - 8, 0x000000, 240);
        char b[200]; int y = py + 28, x = px + 40;
        drawStr(s.name, x, y, 5, 0xFFFFFF); y += 70;
        if (s.port) snprintf(b, sizeof b, "Address: %s:%d", s.host, s.port); else snprintf(b, sizeof b, "Address: %s (auto port)", s.host);
        drawStr(b, x, y, 3, 0xAAAAAA); y += 44;
        if (s.state == 1) {
            snprintf(b, sizeof b, "Version: %s (protocol %d)", s.ver[0] ? s.ver : "unknown", s.proto); drawStr(b, x, y, 3, 0xFFFFFF); y += 40;
            snprintf(b, sizeof b, "Players: %d / %d", s.online, s.max); drawStr(b, x, y, 3, 0xFFFFFF); y += 40;
            snprintf(b, sizeof b, "Ping: %d ms    Updated %ds ago", s.ping, (int)((sceKernelGetProcessTime() - s.lastOk) / 1000000)); drawStr(b, x, y, 3, 0xFFFFFF); y += 56;
            drawStr(s.motd[0], x, y, 3, 0xAAAAAA); y += 36; drawStr(s.motd[1], x, y, 3, 0xAAAAAA); y += 56;
            if (s.nplayers) {
                drawStr("Online now:", x, y, 3, 0x55FF55); y += 40;
                for (int i = 0; i < s.nplayers; i++) drawStr(s.players[i], x + (i % 3) * 460, y + (i / 3) * 36, 3, 0xFFFFFF);
            } else if (s.online > 0) drawStr("Player names hidden by the server", x, y, 3, 0x777777);
        } else if (s.state == 2) drawStr(s.err[0] ? s.err : "Offline", x, y, 4, 0xFF5555);
        else drawStr("Pinging...", x, y, 4, 0xAAAAAA);
        drawCentered("O  Close", W / 2, py + ph - 56, 3, 0x888888);
    }
}
static void drawEdit(double t) {
    memcpy(bb, bgFull, (size_t)W * H * 4);
    drawCentered(edIdx < 0 ? "Add Server" : "Edit Server Info", W / 2, 70, 4, 0xFFFFFF);
    int fx = (W - 1000) / 2;
    drawStr("Server Name", fx, 205, 3, 0xA0A0A0); drawField(fx, 245, 1000, edName, edFocus == 0, t);
    drawStr("Server Address", fx, 365, 3, 0xA0A0A0); drawField(fx, 405, 1000, edHost, edFocus == 1, t);
    drawStr("host or host:port  (port is optional)", fx, 492, 2, 0x808080);
    drawBtnLabel(0, "Done", 0, (W - 800) / 2, 620, 800, edHost[0] != 0, false, edFocus == 2);
    drawBtnLabel(0, "Cancel", 0, (W - 800) / 2, 720, 800, true, false, edFocus == 3);
    drawCentered("Up/Down  Move      X  Select      O  Cancel", W / 2, 900, 3, 0x888888);
    drawToast(t);
}
static void drawConfirm(double t) {
    memcpy(bb, bgFull, (size_t)W * H * 4);
    char b[160]; snprintf(b, sizeof b, "'%s' will be lost forever! (A long time!)", nsv ? sv[sel]->name : "");
    drawCentered("Are you sure you want to remove this server?", W / 2, 280, 4, 0xFFFFFF); drawCentered(b, W / 2, 345, 3, 0xAAAAAA);
    drawBtnLabel(0, "Delete", 0, 552, 520, 400, true, false, cfFocus == 0); drawBtnLabel(0, "Cancel", 0, 968, 520, 400, true, false, cfFocus == 1);
    drawCentered("Left/Right  Move      X  Select      O  Cancel", W / 2, 700, 3, 0x888888);
    (void)t;
}
static void drawCurrent(double t) {
    if (!splashDone) { drawSplash(t); return; }
    if (mode == M_EDIT) drawEdit(t); else if (mode == M_CONFIRM) drawConfirm(t); else drawList(t - tMenu, t);
}
static void toU16(const char *s, uint16_t *o, int cap) { int i = 0; for (; s[i] && i < cap - 1; i++) o[i] = (u8)s[i]; o[i] = 0; }
static bool imeText(const char *title, char *buf, int maxLen) {
    static uint16_t tb[132], tt[64], ph[2]; memset(tb, 0, sizeof tb); memset(tt, 0, sizeof tt); ph[0] = ph[1] = 0;
    toU16(buf, tb, maxLen + 1); toU16(title, tt, 64);
    OrbisImeDialogSetting p; memset(&p, 0, sizeof p);
    p.userId = g_uid; p.type = ORBIS_TYPE_DEFAULT; p.supportedLanguages = 0; p.enterLabel = ORBIS_BUTTON_LABEL_DEFAULT; p.inputMethod = ORBIS__DEFAULT;
    p.filter = NULL; p.option = 0; p.maxTextLength = maxLen; p.inputTextBuffer = (wchar_t *)tb; p.posx = W / 2.f; p.posy = H / 2.f;
    p.horizontalAlignment = ORBIS_H_CENTER; p.verticalAlignment = ORBIS_V_CENTER; p.placeholder = (const wchar_t *)ph; p.title = (const wchar_t *)tt;
    if (sceImeDialogInit(&p, NULL) < 0) { toast("Keyboard not available"); return false; }
    for (int frames = 0;; frames++) {
        OrbisDialogStatus st = sceImeDialogGetStatus();
        if (st == ORBIS_DIALOG_STATUS_STOPPED || (st == ORBIS_DIALOG_STATUS_NONE && frames > 30)) break;
        drawCurrent(nowS() - g_t0); present();
    }
    OrbisDialogResult r; memset(&r, 0, sizeof r); sceImeDialogGetResult(&r); sceImeDialogTerm();
    if (r.endstatus != ORBIS_DIALOG_OK) return false;
    int n = 0; for (; tb[n] && n < maxLen; n++) buf[n] = (tb[n] >= 32 && tb[n] < 127) ? (char)tb[n] : '?';
    buf[n] = 0; return true;
}
static void openEdit(int idx) {
    edIdx = idx; edFocus = 0; mode = M_EDIT; play(sWhoosh, 0.5f);
    if (idx >= 0) {
        strncpy(edName, sv[idx]->name, 63); edName[63] = 0;
        if (sv[idx]->port) snprintf(edHost, sizeof edHost, "%s:%d", sv[idx]->host, sv[idx]->port); else strncpy(edHost, sv[idx]->host, 127);
    } else { edName[0] = 0; edHost[0] = 0; }
}
static void finishEdit() {
    trim(edHost); trim(edName);
    if (!edHost[0]) { toast("Enter a server address"); play(sErr); edFocus = 1; return; }
    if (edIdx < 0) {
        Srv *s = newServer(edName, edHost); if (!s) { toast("Server list is full (16)"); return; }
        sel = nsv - 1; refreshOne(s, false); play(sOk); toast(saveServers() ? "Server added" : "Added (could not save to /data)");
    } else {
        Srv *s = sv[edIdx]; parseHostPort(edHost, s->host, sizeof s->host, &s->port);
        strncpy(s->name, edName[0] ? edName : s->host, 63); s->name[63] = 0; for (char *c = s->name; *c; c++) if (*c == '|') *c = '-';
        refreshOne(s, false); play(sOk); toast(saveServers() ? "Server updated" : "Updated (could not save to /data)");
    }
    mode = M_LIST;
}
static void deleteSelected() {
    if (!nsv) return; Srv *d = sv[sel];
    for (int i = sel; i < nsv - 1; i++) sv[i] = sv[i + 1];
    nsv--; if (sel >= nsv) sel = nsv > 0 ? nsv - 1 : 0;
    if (d->busy) d->dead = 1; else free(d);
    play(sDel); toast(saveServers() ? "Server removed" : "Removed (could not save to /data)");
}

int main() {
    setvbuf(stdout, NULL, _IONBF, 0);
    if (!videoInit()) for (;;) sceKernelSleep(1);
    bb = (u32 *)malloc((size_t)W * H * 4); bg = (u32 *)malloc((size_t)W * H * 4); bgFull = (u32 *)malloc((size_t)W * H * 4); bgSplash = (u32 *)malloc((size_t)W * H * 4);
    loadImg("dirt", imDirt); loadImg("btn_normal", imBtn[0]); loadImg("btn_hover", imBtn[1]); loadImg("btn_disabled", imBtn[2]); loadImg("ping", imPing); loadImg("logo", imLogo); loadFont();
    ((fnModLoad)sceSysmoduleLoadModuleInternal)(MC_SYSMODULE_NET); sceNetInit(); netPool = ((fnPoolCreate)sceNetPoolCreate)("mcpool", 1024 * 1024, 0);
    sceSysmoduleLoadModule(ORBIS_SYSMODULE_IME_DIALOG); sceCommonDialogInitialize();
    scePadInit(); OrbisUserServiceInitializeParams up; memset(&up, 0, sizeof up); up.priority = ORBIS_KERNEL_PRIO_FIFO_LOWEST; sceUserServiceInitialize(&up);
    int uid = 0; sceUserServiceGetInitialUser(&uid); g_uid = uid; int pad = scePadOpen(uid, 0, 0, NULL); double padTry = 0;
    audioInit(uid); loadServers(); bakeBg();
    g_t0 = nowS(); double last = 0, exitAt = -1, lastAuto = 0, lastSel = 0; uint32_t prev = 0; bool startPlayed = false;
    refreshAll(false);
    for (;;) {
        double t = nowS() - g_t0, dt = t - last; last = t; if (dt > 0.1) dt = 0.1; g_anim = t;
        if (!startPlayed && t > 0.2) { play(sStart); startPlayed = true; }
        if (pad < 0 && t - padTry > 1.0) { padTry = t; pad = scePadOpen(uid, 0, 0, NULL); }
        uint32_t btn = 0; OrbisPadData pd; memset(&pd, 0, sizeof pd); if (pad >= 0) { scePadReadState(pad, &pd); btn = pd.buttons; }
        uint32_t pr = btn & ~prev; prev = btn;
        if (!splashDone && splashEnd < 0 && t > 1.5 && (pr & (ORBIS_PAD_BUTTON_CROSS | ORBIS_PAD_BUTTON_CIRCLE))) splashEnd = t;
        if (splashDone && (pr & ORBIS_PAD_BUTTON_L1)) { musicOn = !musicOn; mtarget = musicOn ? 0.32f : 0.f; toast(musicOn ? "Music on" : "Music off"); play(sClick); }
        if (splashDone && t - tMenu > 0.9 && exitAt < 0) {
            if (mode == M_LIST && showDetails) {
                if (pr & (ORBIS_PAD_BUTTON_CIRCLE | ORBIS_PAD_BUTTON_OPTIONS | ORBIS_PAD_BUTTON_CROSS)) { showDetails = false; play(sClick); }
            } else if (mode == M_LIST) {
                if ((pr & ORBIS_PAD_BUTTON_DOWN) && sel < nsv - 1) { sel++; play(sTick); }
                if ((pr & ORBIS_PAD_BUTTON_UP) && sel > 0) { sel--; play(sTick); }
                if (pr & ORBIS_PAD_BUTTON_CROSS) { btnT[3] = t; play(sClick); play(sRefresh, 0.8f); refreshAll(false); }
                if (pr & ORBIS_PAD_BUTTON_CIRCLE) { btnT[4] = t; play(sClick); exitAt = t + 0.25; }
                if (pr & ORBIS_PAD_BUTTON_TRIANGLE) { btnT[0] = t; play(sClick); openEdit(-1); }
                if ((pr & ORBIS_PAD_BUTTON_SQUARE) && nsv) { btnT[1] = t; play(sClick); openEdit(sel); }
                if ((pr & ORBIS_PAD_BUTTON_R1) && nsv) { btnT[2] = t; play(sClick); cfFocus = 1; mode = M_CONFIRM; play(sWhoosh, 0.5f); }
                if ((pr & ORBIS_PAD_BUTTON_OPTIONS) && nsv) { play(sClick); showDetails = true; }
            } else if (mode == M_EDIT) {
                if ((pr & ORBIS_PAD_BUTTON_DOWN) && edFocus < 3) { edFocus++; play(sTick); }
                if ((pr & ORBIS_PAD_BUTTON_UP) && edFocus > 0) { edFocus--; play(sTick); }
                if (pr & ORBIS_PAD_BUTTON_CIRCLE) { play(sClick); mode = M_LIST; }
                if (pr & ORBIS_PAD_BUTTON_CROSS) {
                    play(sClick);
                    if (edFocus == 0) { char tmp[64]; strcpy(tmp, edName); if (imeText("Server Name", tmp, 40)) { strcpy(edName, tmp); edFocus = 1; } prev = 0; }
                    else if (edFocus == 1) { char tmp[128]; strcpy(tmp, edHost); if (imeText("Server Address", tmp, 100)) { strcpy(edHost, tmp); edFocus = 2; } prev = 0; }
                    else if (edFocus == 2) finishEdit();
                    else mode = M_LIST;
                }
            } else if (mode == M_CONFIRM) {
                if (pr & (ORBIS_PAD_BUTTON_LEFT | ORBIS_PAD_BUTTON_RIGHT | ORBIS_PAD_BUTTON_UP | ORBIS_PAD_BUTTON_DOWN)) { cfFocus ^= 1; play(sTick); }
                if (pr & ORBIS_PAD_BUTTON_CIRCLE) { play(sClick); mode = M_LIST; }
                if (pr & ORBIS_PAD_BUTTON_CROSS) { play(sClick); if (cfFocus == 0) deleteSelected(); mode = M_LIST; }
            }
        }
        if (exitAt > 0 && t > exitAt) exit(0);
        uint64_t nu = sceKernelGetProcessTime();
        for (int i = 0; i < nsv; i++) {
            Srv &s = *sv[i];
            if (s.state == 0 && nu - s.t0 > 10000000ULL) { s.state = 2; strcpy(s.err, "Timed out"); }
            if (s.state != 0 && !s.shown) { s.shown = 1; if (s.state == 1 && splashDone) play(sBlip); }
        }
        if (splashDone && t - lastAuto > 45 && mode == M_LIST) { lastAuto = t; refreshAll(true); }
        if (splashDone && mode == M_LIST && nsv && t - lastSel > 5) { lastSel = t; refreshOne(sv[sel], true); }
        if (t - lastAuto > 1000) lastAuto = t;
        if (sel >= nsv) sel = nsv > 0 ? nsv - 1 : 0;
        float viewH = LIST_BOT - LIST_TOP, content = nsv * ROW_H + 16, maxS = content > viewH ? content - viewH : 0;
        float tgt = sel * ROW_H - (viewH - ROW_H) / 2; if (tgt < 0) tgt = 0; if (tgt > maxS) tgt = maxS;
        scrollY += (tgt - scrollY) * (dt * 12 > 1 ? 1 : dt * 12);
        drawCurrent(t);
        present();
    }
    return 0;
}
