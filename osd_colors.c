/*
 * osd_colors - colours for the goggles' own OSD text (battery, bitrate, timer ...).
 *
 * DJI draws these readouts as Embedded Wizard text views in the DuFontOSDFontSize* faces, one colour
 * per view. This mod interposes functions that tinkerglass itself or other mods already use on the goggles:
 *
 *   EwLoadResource   remembers the font objects of the four OSD faces
 *   ViewsText_Draw   draws a WHITE text in one of those faces in vertical strips, each in its own
 *                    colour, by setting the view's colour for the duration of the draw
 *
 * and CoreRoot__DoesNeedUpdate, only to know the UI's root group: after a change of the settings the mod
 * asks for one redraw of the screen, or a text that stands still would keep its old colour.
 *
 * Nothing of the UI's state changes: the colour is put back right after the draw. Texts that are not
 * white (DJI's yellow and red warnings) and every other font are never touched.
 *
 * Where the font and the colours are inside a text view is not hard-coded: it is measured once on a
 * text view of our own, through DJI's own setters and with fault-free reads. If anything is not
 * exactly as expected, the mod stays off and DJI draws as always.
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

/* ---- palettes ----------------------------------------------------------------- */

#define MAXC 8
typedef struct { const char *name; int n; XColor c[MAXC]; } palette;
#define C(h) { (h) >> 16 & 255, (h) >> 8 & 255, (h) & 255, 255 }
static const palette PAL[] = {
    { "Rainbow", 7, { C(0xFF3B3B), C(0xFF9327), C(0xFFDD33), C(0x6BFF33), C(0x33EEFF), C(0x5C98FF), C(0xC07BFF) } },
    { "Neon",       3, { C(0xFF4FD8), C(0x33EEFF), C(0xB4FF2B) } },
    { "Fire",      4, { C(0xFF5A3C), C(0xFF8A2A), C(0xFFB31F), C(0xFFE14A) } },
    { "Pink",       1, { C(0xFF4FD8) } },
    { "Cyan",       1, { C(0x33EEFF) } },
    { "Green",      1, { C(0x6BFF33) } },
    { "Orange",     1, { C(0xFF9327) } },
};
#define NPAL ((int)(sizeof PAL / sizeof *PAL))
static int g_pal = -1;                   /* index into PAL, -1 = DJI's white */
static int g_strip = 24;                 /* strip width in pixels */

static void settings_read(void) {
    char v[64];
    int pal = -1, strip = 24;
    if (H->cfg_get(NULL, "color", v, sizeof v) > 0)
        for (int i = 0; i < NPAL; i++) if (!strcmp(v, PAL[i].name)) pal = i;
    if (H->cfg_get(NULL, "strip_width", v, sizeof v) > 0) {
        strip = 0;
        for (const char *p = v; *p >= '0' && *p <= '9' && strip < 1000; p++) strip = strip * 10 + (*p - '0');
        if (strip < 12) strip = 12;
        if (strip > 96) strip = 96;
    }
    __atomic_store_n(&g_strip, strip, __ATOMIC_RELAXED);
    __atomic_store_n(&g_pal, pal, __ATOMIC_RELAXED);
}

/* ---- the layout of a text view, measured (UI thread) ------------------------------ */

#define SCAN 0x180
#define MAXSLOT 4
static int g_ready;                      /* 0 not measured yet, 1 usable, -1 off for good */
static int g_font_at, g_col_at[MAXSLOT], g_cols;

/* reads that fail instead of crashing; 0 = all of it was read */
static int peek(void *dst, const void *src, size_t n) {
    struct iovec l = { dst, n }, r = { (void *)(uintptr_t)src, n };
    return process_vm_readv(getpid(), &l, 1, &r, 1, 0) == (ssize_t)n ? 0 : -1;
}

static int find_colour(const void *view, XColor want, int *at) {
    unsigned char m[SCAN];
    if (peek(m, view, sizeof m) != 0) return -1;
    int n = 0;
    for (int o = 0; o + 4 <= SCAN; o += 4)
        if (!memcmp(m + o, &want, 4)) { if (n == MAXSLOT) return -1; at[n++] = o; }
    return n;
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
    for (int o = 0; o + 8 <= SCAN; o += 8)
        if (!memcmp(m1 + o, &font, 8) && memcmp(m0 + o, &font, 8)) { f = o; hits++; }
    if (hits != 1) { TG_LOG(H, TG_WARN, "off: font not found (%d)", hits); return; }

    g_font_at = f;
    g_cols = n;
    memcpy(g_col_at, at, sizeof at);
    g_ready = 1;
    TG_LOG(H, TG_INFO, "ready: font +0x%x, %d colour(s) from +0x%x", f, n, at[0]);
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
    int mine = 0;
    XColor was[MAXSLOT];
    if (g_ready == 1 && pal >= 0 && self) {
        void *font;
        memcpy(&font, (char *)self + g_font_at, sizeof font);
        for (int i = 0; font && i < FACES; i++) mine |= g_font[i] == font;
        for (int i = 0; mine && i < g_cols; i++) {
            memcpy(&was[i], (char *)self + g_col_at[i], 4);
            if (!whiteish(was[i])) mine = 0;
        }
    }
    if (!mine) { real(self, canvas, clip, at, opacity, blend); return; }

    const palette *p = &PAL[pal];
    int w = __atomic_load_n(&g_strip, __ATOMIC_RELAXED);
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
    TG_LOG(H, TG_INFO, "colour %s, strips %d px", pal < 0 ? "off" : PAL[pal].name, __atomic_load_n(&g_strip, __ATOMIC_RELAXED));
    redraw();
}

EXPORT int tg_mod_init(const tg_host *host) {
    H = host;
    g_display = H->service_get ? (const tg_display_api *)H->service_get(TG_SERVICE_DISPLAY, 2) : NULL;
    settings_read();
    TG_LOG(H, TG_INFO, "loaded, colour %s", g_pal < 0 ? "off" : PAL[g_pal].name);
    return 0;
}
