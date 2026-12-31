/* Clockwise for PS4: front end for src/core.h. Stick = cursor, X = grab/throw, Square = add a friend. */
typedef unsigned long Window;
#include "core.h"
#include <pthread.h>
#include <orbis/libkernel.h>
#include <orbis/VideoOut.h>
#include <orbis/Pad.h>
#include <orbis/UserService.h>
#include <orbis/SystemService.h>
#include "font.h"

/* The toolchain's realloc crashes when it shrinks a large block: the PS4 has no mremap, and its
   fallback copies the OLD size into the new, smaller block. Linked over it with --wrap=realloc. */
void *__wrap_realloc(void *p, size_t n)
{
    if (!p) return malloc(n);
    size_t old = (((size_t *)p)[-1] & ~(size_t)1) - 2 * sizeof(size_t);   /* usable size (musl chunk header) */
    void *q = malloc(n);
    if (!q) return NULL;
    memcpy(q, p, n < old ? n : old);
    free(p);
    return q;
}

#define SW 1280
#define SH 720
#define FLOOR 690
static uint32_t *fb;
static int g_cx = 640, g_cy = 300, g_held;
typedef struct { uint32_t *buf; int w, h, x, y, alpha; } Shot;
static Shot g_ghost[128], g_img[WHO_COUNT];
static Shot *img_of(int who) { return who >= 1000 ? &g_ghost[who - 1000] : &g_img[who]; }
static Blood g_blood;
static wchar_t g_say[WHO_COUNT][96];
static uint32_t g_bg[1280 * 720];
static int g_scene, g_menu, g_sel, g_list[WHO_COUNT], g_n;
static uint32_t g_blood_bits[FLOOR * SW];
/* two shelves they can climb and sit on, standing in for desktop windows */
static const int shelf[2][4] = { { 140, 430, 500, 450 }, { 780, 300, 1140, 320 } };

static int win_rect(Window w, int *x0, int *yt, int *x1, int *yb)
{
    if (w < 1 || w > 2) return 0;
    const int *s = shelf[w - 1]; *x0 = s[0]; *yt = s[1]; *x1 = s[2]; *yb = s[3]; return 1;
}
static void pointer_pos(int *x, int *y) { *x = g_cx; *y = g_cy; }
static int mouse_buttons(void) { return g_held; }
static void plat_present(Pet *p, const uint32_t *bits, int W, int H, int x, int y, int alpha)
{
    Shot *s = img_of(p->who);
    uint32_t *nb = (uint32_t *)realloc(s->buf, (size_t)W * H * 4); if (!nb) return;
    s->buf = nb; memcpy(s->buf, bits, (size_t)W * H * 4);
    s->w = W; s->h = H; s->x = x; s->y = y; s->alpha = alpha;
}
static void plat_move(Pet *p, int x, int y) { Shot *s = img_of(p->who); s->x = x; s->y = y; s->alpha = p->alpha; }
static void plat_say(Pet *p, const wchar_t *text, int ticks) {
    if (p->who < WHO_COUNT) { int i = 0; while (i < 95 && text[i]) { g_say[p->who][i] = text[i]; i++; } g_say[p->who][i] = 0; }
    p->b_life = ticks;
}
static void plat_bubble_place(Pet *p) { (void)p; }
static void plat_bubble_hide(Pet *p) { (void)p; }
static void plat_pet_create(Pet *p) { (void)p; }
static void plat_pet_destroy(Pet *p) { Shot *s = img_of(p->who); free(s->buf); memset(s, 0, sizeof *s); }
static int plat_mon_at(double x, double y, int work[4], int mon[4])
{
    if (x < 0 || x >= SW || y < 0 || y >= SH) return 0;
    work[0] = work[1] = mon[0] = mon[1] = 0; work[2] = mon[2] = SW; work[3] = FLOOR; mon[3] = SH; return 1;
}
static void plat_pet_monitor(Pet *p)
{
    p->work_l = p->work_t = p->mon_l = p->mon_t = 0; p->work_r = p->mon_r = SW;
    p->work_b = FLOOR; p->mon_b = SH; p->dpi_k = 1;
}
static Blood *plat_blood(Pet *p, float *ox, float *oy) { (void)p; *ox = 0; *oy = 0; return &g_blood; }
static void plat_blood_release(Pet *p) { bl_release(&g_blood, p); }
static void plat_blood_clear(void) { bl_clear(&g_blood); }
static void plat_shot_sound(int w) { (void)w; }
static uint32_t *plat_load_image(const wchar_t *path, int *w, int *h) { (void)path; (void)w; (void)h; return NULL; }
static int ini_get(const wchar_t *s, const wchar_t *k, int def) { (void)s; (void)k; return def; }
static void ini_put(const wchar_t *s, const wchar_t *k, int v) { (void)s; (void)k; (void)v; }
static void ini_gets(const wchar_t *s, const wchar_t *k, wchar_t *out, int cap) { (void)s; (void)k; (void)cap; out[0] = 0; }
static void ini_puts(const wchar_t *s, const wchar_t *k, const wchar_t *v) { (void)s; (void)k; (void)v; }
static int plat_custom_file(int slot, char *path, int cap) { (void)slot; (void)path; (void)cap; return 0; }
static void plat_win_nudge(Window w, int dx, int dy, int dw, int dh) { (void)w; (void)dx; (void)dy; (void)dw; (void)dh; }
static void plat_evil_sound(int which) { (void)which; }
static void plat_quit(void) { }
static void refresh_plats(void)
{
    plats_begin();
    for (int i = 0; i < 2; i++) plats_window(i + 1, shelf[i][0], shelf[i][1], shelf[i][2], shelf[i][3], 1);
}

static void blend(const uint32_t *src, int w, int h, int ox, int oy, int alpha)
{
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        int X = ox + x, Y = oy + y; if (X < 0 || Y < 0 || X >= SW || Y >= SH) continue;
        uint32_t p = src[(size_t)y * w + x], a = (p >> 24) * alpha / 255, o = 0xff000000u; if (!a) continue;
        uint32_t d = fb[Y * SW + X];
        for (int c = 0; c < 24; c += 8) { uint32_t v = ((p >> c) & 255) * alpha / 255 + ((d >> c) & 255) * (255 - a) / 255; o |= (v > 255 ? 255 : v) << c; }
        fb[Y * SW + X] = o;
    }
}
static void fill(int x0, int y0, int x1, int y1, uint32_t c)
{
    for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) if (x >= 0 && y >= 0 && x < SW && y < SH) fb[y * SW + x] = c;
}
static void text(int x, int y, const wchar_t *t, int max, uint32_t c)
{
    for (int n = 0; t[n] && n < max; n++, x += 12) {
        int ch = t[n] >= 'a' && t[n] <= 'z' ? t[n] - 32 : t[n] == 0x2019 ? '\'' : t[n];
        if (ch < 32 || ch > 90) ch = '?';
        for (int i = 0; i < 5; i++) for (int j = 0; j < 7; j++)
            if (FONT[ch - 32][i] >> j & 1) fill(x + i * 2, y + j * 2, x + i * 2 + 2, y + j * 2 + 2, c);
    }
}
static void box(int x, int y, int w, int h, uint32_t c) { fill(x, y, x + w, y + h, c); }
/* paint the scenery once; each frame just copies it */
static void paint_scene(void)
{
    uint32_t *old = fb; fb = g_bg;
    uint32_t shelf_c = 0xffc9ced8;
    if (g_scene == 0) {                      /* house */
        box(0, 0, SW, FLOOR, 0xffd9b98c);
        for (int x = 0; x < SW; x += 80) box(x, 0, 30, FLOOR, 0xffd2ae7e);
        box(0, FLOOR, SW, SH - FLOOR, 0xff6e4326);
        box(540, 90, 220, 180, 0xff6b4a2f); box(552, 102, 196, 156, 0xff9fd4f0);
        box(646, 102, 8, 156, 0xff6b4a2f); box(552, 176, 196, 8, 0xff6b4a2f);
        box(60, 520, 70, 170, 0xff8a3b3b); box(60, 600, 280, 90, 0xffa84848);    /* sofa */
        box(1180, 480, 12, 210, 0xff3a3a3a); box(1145, 440, 82, 50, 0xfff4d77a); /* lamp */
        box(880, 130, 150, 100, 0xff6b4a2f); box(892, 142, 126, 76, 0xff5f8f5a); /* picture */
        shelf_c = 0xff6b4a2f;
    } else if (g_scene == 1) {               /* city at night */
        box(0, 0, SW, FLOOR, 0xff141a3c);
        for (int i = 0; i < 90; i++) box((i * 397) % SW, (i * 211) % 300, 2, 2, 0xffd8d8ff);
        box(1080, 60, 70, 70, 0xfff2efc8);
        for (int i = 0, x = 0; x < SW; i++, x += 130) {
            int top = 260 + (i * 137) % 250;
            box(x, top, 112, FLOOR - top, 0xff262b4f);
            for (int y = top + 16; y < FLOOR - 24; y += 34) for (int k = 0; k < 3; k++)
                box(x + 14 + k * 32, y, 18, 20, (i + y / 34 + k * 3) % 4 ? 0xff3a4066 : 0xffffd36b);
        }
        box(0, FLOOR, SW, SH - FLOOR, 0xff33333a);
        for (int x = 20; x < SW; x += 110) box(x, 704, 50, 4, 0xffe0c040);
    } else { box(0, 0, SW, FLOOR, 0xff17336b); box(0, FLOOR, SW, SH - FLOOR, 0xff101c3a); }
    for (int i = 0; i < 2; i++) fill(shelf[i][0], shelf[i][1], shelf[i][2], shelf[i][3], shelf_c);
    fb = old;
}
static void compose(void)
{
    memcpy(fb, g_bg, sizeof g_bg);
    blend(g_blood_bits, SW, FLOOR, 0, 0, 255);
    for (int i = 0; i < 128; i++) if (g_ghost[i].buf) blend(g_ghost[i].buf, g_ghost[i].w, g_ghost[i].h, g_ghost[i].x, g_ghost[i].y, g_ghost[i].alpha);
    for (int i = 0; i < WHO_COUNT; i++) if (g_pets[i].alive && g_img[i].buf) blend(g_img[i].buf, g_img[i].w, g_img[i].h, g_img[i].x, g_img[i].y, g_img[i].alpha);
    for (int i = 0; i < WHO_COUNT; i++) if (g_pets[i].alive && g_pets[i].b_life > 0 && g_say[i][0]) {
        int len = (int)wcslen(g_say[i]), cols = len < 28 ? len : 28, rows = (len + 27) / 28;
        int w = cols * 12 + 16, h = rows * 20 + 12, x = g_img[i].x + g_img[i].w / 2 - w / 2, y = g_img[i].y - h;
        x = x < 0 ? 0 : x > SW - w ? SW - w : x; y = y < 0 ? 0 : y;
        box(x, y, w, h, 0xff101014); box(x + 2, y + 2, w - 4, h - 4, 0xffffffff);
        for (int r = 0; r < rows; r++) text(x + 8, y + 8 + r * 20, g_say[i] + r * 28, 28, 0xff101014);
    }
    if (g_menu) {
        box(20, 20, SW - 40, SH - 40, 0xf0101828);
        text(44, 40, L"CHARACTERS   X: ADD / REMOVE   CIRCLE: CLOSE   * = ON SCREEN", 90, 0xffffd36b);
        int first = g_sel / 80 * 80;
        for (int k = first; k < g_n && k < first + 80; k++) {
            int who = g_list[k], x = 44 + (k - first) % 4 * 300, y = 80 + (k - first) / 4 * 30;
            if (k == g_sel) box(x - 6, y - 6, 296, 26, 0xff3b5c90);
            if (g_pets[who].alive && g_pets[who].st != ST_BYE) text(x, y, L"*", 1, 0xff7dff7d);
            text(x + 18, y, CHARS[who].name, 22, 0xffffffff);
        }
    } else {
        text(16, 700, L"X GRAB   TRIANGLE CHARACTERS   SQUARE ADD ONE   R1 SCENE", 80, 0xffffffff);
        fill(g_cx - 8, g_cy - 1, g_cx + 9, g_cy + 2, 0xffffff40); fill(g_cx - 1, g_cy - 8, g_cx + 2, g_cy + 9, 0xffffff40);
    }
}

static void *run(void *arg)
{
    (void)arg;
    int video = sceVideoOutOpen(ORBIS_VIDEO_USER_MAIN, ORBIS_VIDEO_OUT_BUS_MAIN, 0, 0);
    size_t one = 0x400000, total = one * 2; off_t phys = 0; void *mem = NULL;
    sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(), total, 0x200000, 3, &phys);
    sceKernelMapDirectMemory(&mem, total, 0x33, 0, phys, 0x200000);
    void *bufs[2] = { mem, (char *)mem + one };
    OrbisVideoOutBufferAttribute attr;
    sceVideoOutSetBufferAttribute(&attr, 0x80000000, 1, 0, SW, SH, SW);
    sceVideoOutRegisterBuffers(video, 0, bufs, 2, &attr);
    OrbisKernelEqueue q; sceKernelCreateEqueue(&q, "flip"); sceVideoOutAddFlipEvent(q, video, 0);

    int user = 0; sceUserServiceInitialize(NULL); sceUserServiceGetInitialUser(&user);
    scePadInit(); int pad = scePadOpen(user, 0, 0, NULL);

    srand((unsigned)time(NULL));
    work_r = SW; work_b = FLOOR;
    core_init();
    g_size = SIZE_MEDIUM;
    bl_init(&g_blood, SW, FLOOR, 1.0f);
    refresh_plats();
    spawn(WHO_CLOCKWISE, NULL);
    for (int i = 0; i < WHO_COUNT; i++) if (who_exists(i)) g_list[g_n++] = i;
    paint_scene();
    sceSystemServiceHideSplashScreen();

    Pet *grab = NULL; uint32_t prev = 0; double acc = 0; int next = 0, back = 0;
    uint64_t last = sceKernelGetProcessTime();
    for (;;) {
        OrbisPadData d; memset(&d, 0, sizeof d);
        if (scePadReadState(pad, &d) == 0 && d.connected) {
            int lx = d.leftStick.x - 128, ly = d.leftStick.y - 128;
            if (!g_menu && abs(lx) > 20) g_cx += lx / 9;
            if (!g_menu && abs(ly) > 20) g_cy += ly / 9;
            g_cx = g_cx < 0 ? 0 : g_cx >= SW ? SW - 1 : g_cx;
            g_cy = g_cy < 0 ? 0 : g_cy >= SH ? SH - 1 : g_cy;
        } else d.buttons = 0;
        uint32_t hit = d.buttons & ~prev; prev = d.buttons;
        if (hit & ORBIS_PAD_BUTTON_R1) { g_scene = (g_scene + 1) % 3; paint_scene(); }
        if (hit & ORBIS_PAD_BUTTON_TRIANGLE) {
            g_menu = !g_menu;
            if (grab) { if (grab->dragging) end_drag(grab); grab->pressed = 0; grab = NULL; }
        }
        if (g_menu) {
            int step = (hit & ORBIS_PAD_BUTTON_RIGHT) ? 1 : (hit & ORBIS_PAD_BUTTON_LEFT) ? -1
                     : (hit & ORBIS_PAD_BUTTON_DOWN) ? 4 : (hit & ORBIS_PAD_BUTTON_UP) ? -4 : 0;
            g_sel = (g_sel + step + g_n) % g_n;
            if (hit & ORBIS_PAD_BUTTON_CROSS) {
                Pet *p = &g_pets[g_list[g_sel]];
                if (!p->alive) spawn(g_list[g_sel], NULL); else despawn(p);
            }
            if (hit & ORBIS_PAD_BUTTON_CIRCLE) g_menu = 0;
            /* pause the pets while choosing */
            last = sceKernelGetProcessTime(); acc = 0;
            hit = 0; d.buttons = 0;
        }
        g_held = (d.buttons & ORBIS_PAD_BUTTON_CROSS) != 0;
        if (hit & ORBIS_PAD_BUTTON_CROSS)
            for (int i = 0; i < WHO_COUNT && !grab; i++) {
                Shot *s = &g_img[i]; int x = g_cx - s->x, y = g_cy - s->y;
                if (g_pets[i].alive && s->buf && x >= 0 && y >= 0 && x < s->w && y < s->h && (s->buf[y * s->w + x] >> 24)) {
                    grab = &g_pets[i]; grab->pressed = 1; grab->down_x = g_cx; grab->down_y = g_cy;
                    /* like the desktop builds: a plain click does not drag, except to catch him mid-air */
                    if (grab->rb_on && (grab->st == ST_FALL || grab->st == ST_RAGDOLL || grab->st == ST_WHANG || grab->st == ST_EDGE)) begin_drag(grab);
                }
            }
        if (grab && g_held && !grab->dragging && abs(g_cx - grab->down_x) + abs(g_cy - grab->down_y) > 6) begin_drag(grab);
        if (!g_held && grab) { if (grab->dragging) end_drag(grab); grab->pressed = 0; grab = NULL; }
        if (hit & ORBIS_PAD_BUTTON_SQUARE)
            for (int n = 0; n < WHO_COUNT; n++) { next = (next + 1) % WHO_COUNT; if (!g_pets[next].alive) { spawn(next, NULL); break; } }

        /* run the engine at 60 Hz even if drawing is slower */
        uint64_t now = sceKernelGetProcessTime(); acc += (now - last) / 1000.0; last = now;
        if (acc > 100) acc = 100;
        static double tick_acc;
        while (acc >= FRAME_DT * 1000.0) {
            acc -= FRAME_DT * 1000.0; tick_acc += FRAME_DT * 1000.0;
            int legacy = 0, refreshed = 0;
            if (tick_acc >= TICK_MS) { tick_acc -= TICK_MS; legacy = 1; refreshed = (++g_tick % 2) == 0; if (refreshed) refresh_plats(); }
            core_frame(legacy, refreshed);
            if (legacy) { int rc[4]; bl_step(&g_blood, NULL, 0); bl_draw(&g_blood, g_blood_bits, rc); }
        }
        fb = (uint32_t *)bufs[back]; compose();
        sceVideoOutSubmitFlip(video, back, ORBIS_VIDEO_OUT_FLIP_VSYNC, 0);
        OrbisKernelEvent ev; int n = 0; sceKernelWaitEqueue(q, &ev, 1, &n, 0);
        back ^= 1;
    }
}

/* The physics uses very large stack frames, so run it on a thread with a desktop-sized stack. */
int main(void)
{
    pthread_attr_t a; pthread_t t;
    pthread_attr_init(&a); pthread_attr_setstacksize(&a, 8 * 1024 * 1024);
    if (pthread_create(&t, &a, run, NULL) == 0) pthread_join(t, NULL);
    else run(NULL);
    return 0;
}
