/*
 * osd_colors - colours for the goggles' own OSD text (battery, bitrate, timer ...).
 *
 * DJI draws these readouts as Embedded Wizard text views in the DuFontOSDFontSize* faces, one colour
 * per view. This mod interposes functions that tinkerglass itself or other mods already use on the goggles:
 *
 *   EwLoadResource   remembers the font objects of the four OSD faces
 *   ViewsText_Draw   draws a WHITE text in one of those faces in vertical strips, each in its own
 *                    colour, or in orange/red when a dynamic alert threshold is crossed,
 *                    by setting the view's colour for the duration of the draw
 *
 * and CoreRoot__DoesNeedUpdate, only to know the UI's root group: after a change of the settings the mod
 * asks for one redraw of the screen, or a text that stands still would keep its old colour.
 *
 * Nothing of the UI's state changes: the colour is put back right after the draw. Texts that are not
 * white (DJI's yellow and red warnings) and every other font are never touched.
 *
 * Where the font, the string and the colours are inside a text view is not hard-coded: it is measured
 * once on a text view of our own, through DJI's own setters and with fault-free reads. If anything is
 * not exactly as expected, the affected feature stays off and DJI draws as always.
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE   /* process_vm_readv, RTLD_NEXT */
#endif
#include <dlfcn.h>
#include <stdint.h>
#include <string.h>
#include <sys/uio.h>
#include <unistd.h>

#include "tg.h"

TG_MOD("osd_colors");

#define EXPORT __attribute__((visibility("default")))
typedef struct { int x, y; } XPoint;
typedef struct { int x1, y1, x2, y2; } XRect;
typedef struct { uint8_t r, g, b, a; } XColor;

typedef void *(*load_fn)(const void *, const void *);
typedef void (*draw_fn)(void *, void *, XRect, XPoint, int, int);

static const tg_host *H;

/* ---- palettes & alert colours ------------------------------------------------- */

#define MAXC 8
typedef struct { const char *name; int n; XColor c[MAXC]; int warm; } palette;   /* warm: has red or orange */
#define C(h) { (h) >> 16 & 255, (h) >> 8 & 255, (h) & 255, 255 }
static const palette PAL[] = {
    { "Rainbow", 7, { C(0xFF3B3B), C(0xFF9327), C(0xFFDD33), C(0x6BFF33), C(0x33EEFF), C(0x5C98FF), C(0xC07BFF) }, 1 },
    { "Neon",    3, { C(0xFF4FD8), C(0x33EEFF), C(0xB4FF2B) }, 0 },
    { "Fire",    4, { C(0xFF5A3C), C(0xFF8A2A), C(0xFFB31F), C(0xFFE14A) }, 1 },
    { "Pink",    1, { C(0xFF4FD8) }, 0 },
    { "Cyan",    1, { C(0x33EEFF) }, 0 },
    { "Green",   1, { C(0x6BFF33) }, 0 },
    { "Orange",  1, { C(0xFF9327) }, 1 },
};
#define NPAL ((int)(sizeof PAL / sizeof *PAL))

static const XColor COL_WARN = C(0xFF9327);  /* orange: simple alarm */
static const XColor COL_CRIT = C(0xFF2B2B);  /* red: critical alarm */
static const XColor COL_WHITE = C(0xFFFFFF);
#define ALERT_STRIP 12                   /* alert colour and white in turn, where the palette has red or orange itself */

static int g_pal = -1;                   /* index into PAL, -1 = DJI's white */
static int g_strip = 24;                 /* strip width in pixels */
static int g_dyn_alerts = 1;             /* 1 = enabled, 0 = disabled */
static int g_bitrate_warn = 25;          /* Mbps (<= warn -> orange) */
static int g_bitrate_crit = 15;          /* Mbps (<= crit -> red) */
static int g_latency_warn = 35;          /* ms   (>= warn -> orange) */
static int g_latency_crit = 50;          /* ms   (>= crit -> red) */
static int g_battery = 0;                /* 1 = every "%" text counts as a battery */
static int g_battery_warn = 30;          /* %    (<= warn -> orange) */
static int g_battery_crit = 15;          /* %    (<= crit -> red) */

static int parse_int_cfg(const char *key, int def, int lo, int hi) {
    char v[64];
    if (H->cfg_get(NULL, key, v, sizeof v) <= 0) return def;
    int val = 0, got = 0;
    for (const char *p = v; *p >= '0' && *p <= '9' && val < 10000; p++) {
        val = val * 10 + (*p - '0');
        got = 1;
    }
    if (!got) return def;
    if (val < lo) val = lo;
    if (val > hi) val = hi;
    return val;
}

static void settings_read(void) {
    char v[64];
    int pal = -1;
    if (H->cfg_get(NULL, "color", v, sizeof v) > 0)
        for (int i = 0; i < NPAL; i++) if (!strcmp(v, PAL[i].name)) pal = i;

    int strip = parse_int_cfg("strip_width", 24, 12, 96);

    int dyn = 1;
    if (H->cfg_get(NULL, "dynamic_alerts", v, sizeof v) > 0) {
        if (!strcmp(v, "Off") || !strcmp(v, "off") || !strcmp(v, "false") || !strcmp(v, "0"))
            dyn = 0;
        else if (!strcmp(v, "On") || !strcmp(v, "on") || !strcmp(v, "true") || !strcmp(v, "1"))
            dyn = 1;
    }

    int bat = H->cfg_get(NULL, "battery_alerts", v, sizeof v) > 0 && !strcmp(v, "On");

    int br_w = parse_int_cfg("bitrate_warn", 25, 1, 100);
    int br_c = parse_int_cfg("bitrate_crit", 15, 1, 100);
    int lat_w = parse_int_cfg("latency_warn", 35, 10, 200);
    int lat_c = parse_int_cfg("latency_crit", 50, 10, 200);
    int bat_w = parse_int_cfg("battery_warn", 30, 5, 95);
    int bat_c = parse_int_cfg("battery_crit", 15, 5, 95);

    __atomic_store_n(&g_strip, strip, __ATOMIC_RELAXED);
    __atomic_store_n(&g_pal, pal, __ATOMIC_RELAXED);
    __atomic_store_n(&g_dyn_alerts, dyn, __ATOMIC_RELAXED);
    __atomic_store_n(&g_battery, bat, __ATOMIC_RELAXED);
    __atomic_store_n(&g_bitrate_warn, br_w, __ATOMIC_RELAXED);
    __atomic_store_n(&g_bitrate_crit, br_c, __ATOMIC_RELAXED);
    __atomic_store_n(&g_latency_warn, lat_w, __ATOMIC_RELAXED);
    __atomic_store_n(&g_latency_crit, lat_c, __ATOMIC_RELAXED);
    __atomic_store_n(&g_battery_warn, bat_w, __ATOMIC_RELAXED);
    __atomic_store_n(&g_battery_crit, bat_c, __ATOMIC_RELAXED);
}

/* ---- the layout of a text view, measured (UI thread) ------------------------------ */

#define SCAN 0x180
#define MAXSLOT 4
static int g_ready;                      /* 0 not measured yet, 1 usable, -1 off for good */
static int g_font_at, g_col_at[MAXSLOT], g_cols;
static int g_str_ready;                  /* 1 if string pointer offset was measured safely */
static int g_str_at;

/* reads that fail instead of crashing; 0 = all of it was read */
static int peek(void *dst, const void *src, size_t n) {
    if (!src) return -1;
    struct iovec l = { dst, n }, r = { (void *)(uintptr_t)src, n };
    return process_vm_readv(getpid(), &l, 1, &r, 1, 0) == (ssize_t)n ? 0 : -1;
}

/* reads a UTF-16LE XString into an ASCII buffer without crashing, even near a page boundary */
static int peek_ascii(char *out, size_t cap, const void *xstr) {
    if (!xstr || cap < 2) return 0;
    uint16_t raw[32];
    size_t want = cap - 1;
    if (want > 32) want = 32;
    struct iovec l = { raw, want * sizeof(uint16_t) };
    struct iovec r = { (void *)(uintptr_t)xstr, want * sizeof(uint16_t) };
    ssize_t got = process_vm_readv(getpid(), &l, 1, &r, 1, 0);
    if (got < (ssize_t)sizeof(uint16_t)) return 0;
    size_t count = (size_t)got / sizeof(uint16_t);
    size_t n = 0;
    for (size_t i = 0; i < count && raw[i] != 0; i++) {
        uint16_t ch = raw[i];
        out[n++] = (ch >= 0x20 && ch <= 0x7E) ? (char)ch : ' ';
    }
    out[n] = '\0';
    return (int)n;
}

static int find_colour(const void *view, XColor want, int *at) {
    unsigned char m[SCAN];
    if (peek(m, view, sizeof m) != 0) return -1;
    int n = 0;
    for (int o = 0; o + 4 <= SCAN; o += 4)
        if (!memcmp(m + o, &want, 4)) { if (n == MAXSLOT) return -1; at[n++] = o; }
    return n;
}

static void measure_string(void *v) {
    void (*set_str)(void *, const void *) = (void (*)(void *, const void *))dlsym(RTLD_DEFAULT, "ViewsText_OnSetString");
    const void *(*new_str)(const char *) = (const void *(*)(const char *))dlsym(RTLD_DEFAULT, "EwNewStringAnsi");
    if (!set_str || !new_str) {
        TG_LOG(H, TG_WARN, "dynamic alerts off: missing%s%s",
               set_str ? "" : " ViewsText_OnSetString",
               new_str ? "" : " EwNewStringAnsi");
        return;
    }
    const void *s1 = new_str("A");
    const void *s2 = new_str("B");
    if (!s1 || !s2 || s1 == s2) {
        TG_LOG(H, TG_WARN, "dynamic alerts off: failed to allocate probe strings");
        return;
    }

    unsigned char ms1[SCAN], ms2[SCAN];
    set_str(v, s1);
    if (peek(ms1, v, SCAN) != 0) return;
    set_str(v, s2);
    if (peek(ms2, v, SCAN) != 0) return;

    int step = (int)sizeof(void *);
    int so = 0, hits = 0;
    for (int o = 0; o + step <= SCAN; o += step) {
        if (!memcmp(ms1 + o, &s1, sizeof(void *)) && !memcmp(ms2 + o, &s2, sizeof(void *))) {
            so = o;
            hits++;
        }
    }

    /* Fallback: if ViewsText_OnSetString duplicated the string instead of storing s1/s2 directly */
    if (hits == 0) {
        for (int o = 0; o + step <= SCAN; o += step) {
            void *p1 = NULL, *p2 = NULL;
            memcpy(&p1, ms1 + o, sizeof(void *));
            memcpy(&p2, ms2 + o, sizeof(void *));
            if (p1 && p2 && p1 != p2) {
                char b1[8], b2[8];
                if (peek_ascii(b1, sizeof b1, p1) == 1 && b1[0] == 'A' &&
                    peek_ascii(b2, sizeof b2, p2) == 1 && b2[0] == 'B') {
                    so = o;
                    hits++;
                }
            }
        }
    }

    if (hits != 1) {
        TG_LOG(H, TG_WARN, "dynamic alerts off: string offset not found (%d)", hits);
        return;
    }
    g_str_at = so;
    g_str_ready = 1;
    TG_LOG(H, TG_INFO, "dynamic alerts ready: string +0x%x", so);
}

static void measure(void *font) {
    g_ready = -1;                        /* also while we are in here: no recursion */
    void *(*new_obj)(const void *, int) = (void *(*)(const void *, int))dlsym(RTLD_DEFAULT, "EwNewObjectIndirect");
    void *vmt = dlsym(RTLD_DEFAULT, "__vmt_ViewsText");
    void (*set_col)(void *, XColor) = (void (*)(void *, XColor))dlsym(RTLD_DEFAULT, "ViewsText_OnSetColor");
    void (*set_font)(void *, void *) = (void (*)(void *, void *))dlsym(RTLD_DEFAULT, "ViewsText_OnSetFont");
    if (!new_obj || !vmt || !set_col || !set_font) {
        TG_LOG(H, TG_WARN, "off: missing%s%s%s%s", new_obj ? "" : " EwNewObjectIndirect", vmt ? "" : " __vmt_ViewsText",
               set_col ? "" : " ViewsText_OnSetColor", set_font ? "" : " ViewsText_OnSetFont");
        return;
    }
    void *v = new_obj(vmt, 0);           /* never shown; the UI's garbage collector takes it */
    if (!v) { TG_LOG(H, TG_WARN, "off: no text view"); return; }

    const XColor a = { 0x13, 0x57, 0x9B, 0xDF }, b = { 0x24, 0x68, 0xAC, 0xE1 };
    int at[MAXSLOT], bt[MAXSLOT];
    set_col(v, a);
    int n = find_colour(v, a, at);
    set_col(v, b);
    int k = find_colour(v, b, bt);
    if (n < 1 || n != k || memcmp(at, bt, (size_t)n * sizeof *at)) {
        TG_LOG(H, TG_WARN, "off: colour not found (%d, %d)", n, k);
        return;
    }
    unsigned char m0[SCAN], m1[SCAN];
    if (peek(m0, v, SCAN) != 0) return;
    set_font(v, font);
    if (peek(m1, v, SCAN) != 0) return;
    int f = 0, hits = 0;
    for (int o = 0; o + (int)sizeof(void *) <= SCAN; o += (int)sizeof(void *))
        if (!memcmp(m1 + o, &font, sizeof(void *)) && memcmp(m0 + o, &font, sizeof(void *))) { f = o; hits++; }
    if (hits != 1) { TG_LOG(H, TG_WARN, "off: font not found (%d)", hits); return; }

    g_font_at = f;
    g_cols = n;
    memcpy(g_col_at, at, sizeof at);
    measure_string(v);
    g_ready = 1;
    TG_LOG(H, TG_INFO, "ready: font +0x%x, %d colour(s) from +0x%x", f, n, at[0]);
}

/* ---- dynamic alert parsing ---------------------------------------------------------- */

static char ascii_lower(char c) {
    return (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : c;
}

static int is_alpha(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

/* returns 0 = normal, 1 = warning (orange), 2 = critical (red) */
static int eval_alert(const char *s) {
    const char *p = s;
    while (*p && (*p < '0' || *p > '9')) p++;
    if (!*p) return 0;

    /* parse numeric value in tenths (e.g. "24.5" -> 245, "30" -> 300) */
    int val10 = 0;
    while (*p >= '0' && *p <= '9') {
        if (val10 < 100000) val10 = val10 * 10 + (*p - '0');
        p++;
    }
    val10 *= 10;
    if (*p == '.' || *p == ',') {
        p++;
        if (*p >= '0' && *p <= '9') {
            val10 += (*p - '0');
            p++;
        }
        while (*p >= '0' && *p <= '9') p++;
    }

    while (*p == ' ') p++;
    if (!*p) return 0;

    /* Bitrate: "Mbps" (lower is worse) */
    if (ascii_lower(p[0]) == 'm' && ascii_lower(p[1]) == 'b' &&
        ascii_lower(p[2]) == 'p' && ascii_lower(p[3]) == 's' && !is_alpha(p[4])) {
        int crit = __atomic_load_n(&g_bitrate_crit, __ATOMIC_RELAXED) * 10;
        int warn = __atomic_load_n(&g_bitrate_warn, __ATOMIC_RELAXED) * 10;
        if (val10 == 0) return 0;        /* no link: nothing is received, so there is no value to judge */
        if (val10 <= crit) return 2;
        if (val10 <= warn) return 1;
        return 0;
    }

    /* Latency: "ms" (higher is worse) */
    if (ascii_lower(p[0]) == 'm' && ascii_lower(p[1]) == 's' && !is_alpha(p[2])) {
        int crit = __atomic_load_n(&g_latency_crit, __ATOMIC_RELAXED) * 10;
        int warn = __atomic_load_n(&g_latency_warn, __ATOMIC_RELAXED) * 10;
        if (val10 >= crit) return 2;
        if (val10 >= warn) return 1;
        return 0;
    }

    /* Battery: "%" (lower is worse). The text does not say what the percentage is of, hence its own switch */
    if (p[0] == '%' && __atomic_load_n(&g_battery, __ATOMIC_RELAXED)) {
        int crit = __atomic_load_n(&g_battery_crit, __ATOMIC_RELAXED) * 10;
        int warn = __atomic_load_n(&g_battery_warn, __ATOMIC_RELAXED) * 10;
        if (val10 <= crit) return 2;
        if (val10 <= warn) return 1;
        return 0;
    }

    return 0;
}

/* Logs each kind of text with a number once per start (digits as 0, at most KINDS lines), with the place it
 * is drawn at: shows on the goggles whether DJI keeps value and unit in one text, and which "%" there are. */
#define KINDS 24
static void log_kind(const char *s, XRect clip) {
    static uint32_t seen[KINDS];
    static int n;
    char k[33];
    int digits = 0, i = 0;
    uint32_t h = 2166136261u;
    if (n >= KINDS) return;
    for (; s[i] && i < 32; i++) {
        int d = s[i] >= '0' && s[i] <= '9';
        digits |= d;
        k[i] = d ? '0' : s[i];
        h = (h ^ (uint8_t)k[i]) * 16777619u;
    }
    k[i] = 0;
    if (!digits) return;
    for (int j = 0; j < n; j++) if (seen[j] == h) return;
    seen[n++] = h;
    TG_LOG(H, TG_INFO, "text \"%s\" near %d,%d", k, clip.x1, clip.y1);
}

static int view_alert_level(const void *self, XRect clip) {
    if (!g_str_ready || !__atomic_load_n(&g_dyn_alerts, __ATOMIC_RELAXED)) return 0;
    void *xstr = NULL;
    if (peek(&xstr, (const char *)self + g_str_at, sizeof xstr) != 0 || !xstr) return 0;
    char buf[33];
    if (peek_ascii(buf, sizeof buf, xstr) <= 0) return 0;
    log_kind(buf, clip);
    return eval_alert(buf);
}

/* ---- the four faces --------------------------------------------------------------- */

#define FACES 4
static const char *const FACE[FACES] = { "DuFontOSDFontSize22", "DuFontOSDFontSize26", "DuFontOSDFontSize32", "DuFontOSDFontSize38" };
static const void *g_res[FACES];         /* DJI's descriptors */
static void *g_font[FACES];              /* the font objects the UI got for them */

EXPORT void *EwLoadResource(const void *res, const void *vmt) {
    static load_fn real;
    if (!real) real = (load_fn)dlsym(RTLD_NEXT, "EwLoadResource");
    if (!real) return NULL;
    void *obj = real(res, vmt);
    if (!H || !res || !obj || g_ready < 0) return obj;
    static int looked;
    if (!looked) {
        looked = 1;
        for (int i = 0; i < FACES; i++) g_res[i] = dlsym(RTLD_DEFAULT, FACE[i]);
    }
    for (int i = 0; i < FACES; i++) {
        if (g_res[i] == res) {
            g_font[i] = obj;
            if (!g_ready) measure(obj);
        } else if (g_font[i] == obj) {
            g_font[i] = NULL;            /* that object went away, and its place is another resource's now */
        }
    }
    return obj;
}

/* ---- drawing ------------------------------------------------------------------------ */

static int whiteish(XColor c) {
    int lo = c.r < c.g ? c.r : c.g, hi = c.r > c.g ? c.r : c.g;
    if (c.b < lo) lo = c.b;
    if (c.b > hi) hi = c.b;
    return lo >= 180 && hi - lo <= 24;
}

static void put(char *self, XColor c, const XColor *was) {
    for (int i = 0; i < g_cols; i++) {
        c.a = was[i].a;                  /* DJI's own transparency stays */
        memcpy(self + g_col_at[i], &c, 4);
    }
}

EXPORT void ViewsText_Draw(void *self, void *canvas, XRect clip, XPoint at, int opacity, int blend) {
    static draw_fn real;
    if (!real) real = (draw_fn)dlsym(RTLD_NEXT, "ViewsText_Draw");
    if (!real) return;

    int pal = __atomic_load_n(&g_pal, __ATOMIC_RELAXED);
    int dyn = __atomic_load_n(&g_dyn_alerts, __ATOMIC_RELAXED);
    int mine = 0;
    XColor was[MAXSLOT];

    if (g_ready == 1 && (pal >= 0 || (dyn && g_str_ready)) && self) {
        void *font;
        memcpy(&font, (char *)self + g_font_at, sizeof font);
        for (int i = 0; font && i < FACES; i++) mine |= g_font[i] == font;
        for (int i = 0; mine && i < g_cols; i++) {
            memcpy(&was[i], (char *)self + g_col_at[i], 4);
            if (!whiteish(was[i])) mine = 0;
        }
    }
    if (!mine) { real(self, canvas, clip, at, opacity, blend); return; }

    int alert = view_alert_level(self, clip);
    if (alert == 0 && pal < 0) {
        real(self, canvas, clip, at, opacity, blend);
        return;
    }

    const palette *p = pal >= 0 ? &PAL[pal] : NULL;
    int w = __atomic_load_n(&g_strip, __ATOMIC_RELAXED);
    palette warning;
    if (alert > 0) {
        warning = (palette){ "", p && p->warm ? 2 : 1, { alert == 2 ? COL_CRIT : COL_WARN, COL_WHITE }, 0 };
        p = &warning;
        w = ALERT_STRIP;
    }
    if (p->n == 1 || clip.x1 < -4096 || clip.x2 > 8192 || clip.x2 <= clip.x1) {
        put(self, p->c[0], was);
        real(self, canvas, clip, at, opacity, blend);
    } else {
        /* the strips belong to the canvas, so a partial redraw meets the colours already there */
        for (int x = clip.x1; x < clip.x2; ) {
            int s = (x + 8192) / w, end = (s + 1) * w - 8192;
            XRect part = { x, clip.y1, end < clip.x2 ? end : clip.x2, clip.y2 };
            put(self, p->c[s % p->n], was);
            real(self, canvas, part, at, opacity, blend);
            x = part.x2;
        }
    }
    for (int i = 0; i < g_cols; i++) memcpy((char *)self + g_col_at[i], &was[i], 4);
}

/* ---- redraw after a change of the settings ------------------------------------------- */

static void *volatile g_root;            /* the UI's root group */
static const tg_display_api *g_display;
static volatile int g_redraw_queued;     /* a slider sends many changes: one redraw at a time */

EXPORT int CoreRoot__DoesNeedUpdate(void *root) {
    static int (*real)(void *);
    if (!real) real = (int (*)(void *))dlsym(RTLD_NEXT, "CoreRoot__DoesNeedUpdate");
    __atomic_store_n(&g_root, root, __ATOMIC_RELEASE);
    return real ? real(root) : 0;
}

/* UI thread: Embedded Wizard objects may only be touched there */
static void redraw_ui(void *arg) {
    (void)arg;
    __atomic_store_n(&g_redraw_queued, 0, __ATOMIC_RELEASE);
    void *root = __atomic_load_n(&g_root, __ATOMIC_ACQUIRE);
    void (*invalidate)(void *, XRect) = (void (*)(void *, XRect))dlsym(RTLD_DEFAULT, "CoreGroup__InvalidateArea");
    if (root && invalidate) invalidate(root, (XRect){ 0, 0, 1920, 1080 });
    else TG_LOG(H, TG_WARN, "no redraw: %s", root ? "CoreGroup__InvalidateArea is missing" : "no root yet");
}

static void redraw(void) {
    if (!g_display || __atomic_exchange_n(&g_redraw_queued, 1, __ATOMIC_ACQ_REL)) return;
    if (g_display->ui_post(redraw_ui, NULL) < 0) __atomic_store_n(&g_redraw_queued, 0, __ATOMIC_RELEASE);
}

/* ---- loader ------------------------------------------------------------------------- */

EXPORT void tg_mod_changed(int what) {
    if (!H || !(what & TG_CHANGED_CONFIG)) return;
    settings_read();
    int pal = __atomic_load_n(&g_pal, __ATOMIC_RELAXED);
    TG_LOG(H, TG_INFO, "colour %s, strips %d px, dynamic alerts %s",
           pal < 0 ? "off" : PAL[pal].name,
           __atomic_load_n(&g_strip, __ATOMIC_RELAXED),
           __atomic_load_n(&g_dyn_alerts, __ATOMIC_RELAXED) ? "on" : "off");
    redraw();
}

EXPORT int tg_mod_init(const tg_host *host) {
    H = host;
    g_display = H->service_get ? (const tg_display_api *)H->service_get(TG_SERVICE_DISPLAY, 2) : NULL;
    settings_read();
    TG_LOG(H, TG_INFO, "loaded, colour %s, dynamic alerts %s",
           g_pal < 0 ? "off" : PAL[g_pal].name,
           g_dyn_alerts ? "on" : "off");
    return 0;
}
