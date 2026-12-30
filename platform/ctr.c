// Nintendo 3DS platform layer (libctru).
#include <3ds.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <sys/stat.h>
#include "port.h"
#include "gpu3ds.h"

#define DATA_DIR "sdmc:/3ds/pinball-rs"

u32 __stacksize__ = 0x40000;

// ---- video -------------------------------------------------------------
#define TOP_W 400
#define TOP_H 240
#define BOT_W 320
#define BOT_H 240

static int sConsole = 1;                            // log lines also go to the bottom screen until the game draws

static void ClearTop(void)
{
    for (int i = 0; i < 2; i++) {
        u16 w, h;
        u8 *fb = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, &w, &h);
        memset(fb, 0, (size_t)w * h * 2);
        if (!sConsole) {                            // the bottom screen is double buffered too once the game draws
            fb = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, &w, &h);
            memset(fb, 0, (size_t)w * h * 2);
        }
        gfxSwapBuffers();
        gspWaitForVBlank();
    }
}

// Which picture layout is on the panels: 0 = the plain 240x160 centred on the top screen, 1 = the tall table over both.
static int sLayout;

static void ClearBottom(void)
{
    u16 w, h;
    u8 *fb = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, &w, &h);
    memset(fb, 0, (size_t)w * h * 2);
}

static void SetLayout(int layout)
{
    if (sConsole) {
        // From here the game draws the bottom screen every frame: double buffer it like the top one,
        // or the panel shows half-drawn frames (tearing).
        sConsole = 0;
        gfxSetDoubleBuffering(GFX_BOTTOM, true);
        ClearTop();
        LayoutRepaint();
    }
    if (layout == sLayout) return;
    sLayout = layout;
    ClearTop();                                     // both buffers: nothing of the old picture may linger
    ClearBottom();
    gfxFlushBuffers();
}

static void BlitCols(u16 *fb, int panelW, const u16 *img, int c0, int c1);
static void BlitColsDim(u16 *fb, int panelW, const u16 *img, int c0, int c1, int level);
static int s3d;                                 // stereo output is switched on
static int sGpuActive;                          // the last frame was drawn by the GPU presenter (gpu3ds.c)

void PlatPresent(const u16 *src)
{
    if (sGpuActive) { GpuIdle(); sGpuActive = 0; }   // the GPU's last frame must be on the screens before the CPU writes them
    SetLayout(0);
    u32 t0 = PlatTicksUs();
    // 3D: the picture sits back behind its frame (layout.c builds the right eye); the slider sets how far
    int depth = PlatDepth(), on3d = depth > 0;
    if (on3d != s3d) { s3d = on3d; gfxSet3D(on3d); LayoutRepaint(); }
    LayoutMenuFrame(src);
    u16 w, h;
    u16 *top = (u16 *)gfxGetFramebuffer(GFX_TOP, GFX_LEFT, &w, &h);
    if (LayoutMarginsDirty()) {
        BlitCols(top, TOP_W, LayoutTop(), 0, 16);
        BlitCols(top, TOP_W, LayoutTop(), 384, TOP_W);
        BlitCols((u16 *)gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, &w, &h), BOT_W, LayoutBot(), 0, BOT_W);
        LayoutMarginsDone();
    }
    BlitCols(top, TOP_W, LayoutTop(), 16, 384);
    if (s3d) {                                      // the right eye differs at every edge of the picture: all of it, every frame
        LayoutMenuStereo(depth);
        BlitCols((u16 *)gfxGetFramebuffer(GFX_TOP, GFX_RIGHT, &w, &h), TOP_W, LayoutTopR(), 0, TOP_W);
    }
    gfxFlushBuffers();
    gfxSwapBuffers();
    u32 t1 = PlatTicksUs();
    gspWaitForVBlank();
    PerfAdd(PERF_BLIT, t1 - t0);
    PerfAdd(PERF_VSYNC, PlatTicksUs() - t1);
}

// Rotates columns [c0, c1) of a row-major panel image onto the console panel (c0 and c1 multiples of 8).
static void BlitCols(u16 *fb, int panelW, const u16 *img, int c0, int c1)
{
    const int H = TOP_H;
    for (int x0 = c0; x0 < c1; x0 += 8) {
        u16 *col = fb + x0 * H + (H - 1);
        const u16 *s = img + x0;
        for (int y = 0; y < H; y++, s += panelW) {
            u16 *d = col - y;
            d[0] = s[0];
            d[H] = s[1];
            d[2 * H] = s[2];
            d[3 * H] = s[3];
            d[4 * H] = s[4];
            d[5 * H] = s[5];
            d[6 * H] = s[6];
            d[7 * H] = s[7];
        }
    }
}

// BlitCols at (16 - level) / 16 brightness, a row of 8 columns at a time.
static void BlitColsDim(u16 *fb, int panelW, const u16 *img, int c0, int c1, int level)
{
    const int H = TOP_H;
    u16 t[8];
    for (int x0 = c0; x0 < c1; x0 += 8) {
        u16 *col = fb + x0 * H + (H - 1);
        const u16 *s = img + x0;
        for (int y = 0; y < H; y++, s += panelW) {
            u16 *d = col - y;
            LayoutDimRow(t, s, 8, level);
            for (int i = 0; i < 8; i++) d[i * H] = t[i];
        }
    }
}

// The tall table, arranged by layout.c: the upper half on the top screen, the lower half on the bottom one.
int PlatDepth(void)
{
    float v = osGet3DSliderState();
    static const int strength[3] = { 144, 256, 384 };    // the 3D EFFECT setting: soft, normal, strong
    return v < 0.03f ? 0 : (int)(v * strength[gCfg.depth]);
}

void PlatPresentTall(const u16 *src, const u16 *right)
{
    SetLayout(1);
    int on3d = right != NULL;
    if (GpuInit()) {                                // GPU presenter: textures and a few rectangles instead of the CPU zoom and rotate
        if (on3d != s3d) { s3d = on3d; gfxSet3D(on3d); LayoutRepaint(); }
        LayoutPrepare();
        sGpuActive = 1;
        GpuPresentTall(src, right);
        return;
    }
    u32 t0 = PlatTicksUs();
    if (on3d != s3d) { s3d = on3d; gfxSet3D(on3d); LayoutRepaint(); }
    LayoutFrame(src, right);
    int tx, tw, bx, bw;
    LayoutTableCols(&tx, &tw, &bx, &bw);
    u16 w, h;
    u16 *top = (u16 *)gfxGetFramebuffer(GFX_TOP, GFX_LEFT, &w, &h);
    u16 *topR = on3d ? (u16 *)gfxGetFramebuffer(GFX_TOP, GFX_RIGHT, &w, &h) : NULL;
    u16 *bot = (u16 *)gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, &w, &h);
    int fade = LayoutFade();
    if (fade) {                                     // switching views: everything dimmed, every column, every frame
        BlitColsDim(top, TOP_W, LayoutTop(), 0, TOP_W, fade);
        if (topR) BlitColsDim(topR, TOP_W, LayoutTopR(), 0, TOP_W, fade);
        BlitColsDim(bot, BOT_W, LayoutBot(), 0, BOT_W, fade);
        LayoutMarginsDone();
    } else {
        if (LayoutMarginsDirty()) {
            BlitCols(top, TOP_W, LayoutTop(), 0, tx);
            BlitCols(top, TOP_W, LayoutTop(), tx + tw, TOP_W);
            if (topR) {
                BlitCols(topR, TOP_W, LayoutTopR(), 0, tx);
                BlitCols(topR, TOP_W, LayoutTopR(), tx + tw, TOP_W);
            }
            BlitCols(bot, BOT_W, LayoutBot(), 0, BOT_W);
            LayoutMarginsDone();
        }
        BlitCols(top, TOP_W, LayoutTop(), tx, tx + tw);
        if (topR) BlitCols(topR, TOP_W, LayoutTopR(), tx, tx + tw);
        BlitCols(bot, BOT_W, LayoutBot(), bx, bx + bw);
    }
    gfxFlushBuffers();
    gfxSwapBuffers();
    u32 t1 = PlatTicksUs();
    gspWaitForVBlank();
    PerfAdd(PERF_BLIT, t1 - t0);
    PerfAdd(PERF_VSYNC, PlatTicksUs() - t1);
}

// ---- second thread -----------------------------------------------------
static Thread sWorker;
static LightEvent sGo, sDone;
static void (*sJobFn)(void *);
static void *sJobArg;
static volatile int sWorkerState;                 // 0 untried, 1 running, -1 unavailable
static volatile int sQuit;

static void WorkerMain(void *arg)
{
    (void)arg;
    for (;;) {
        LightEvent_Wait(&sGo);
        if (sQuit) return;
        sJobFn(sJobArg);
        LightEvent_Signal(&sDone);
    }
}

int PlatJobStart(void (*fn)(void *), void *arg)
{
    if (sWorkerState == 0) {
        LightEvent_Init(&sGo, RESET_ONESHOT);
        LightEvent_Init(&sDone, RESET_ONESHOT);
        s32 prio = 0x30;
        svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
        sWorker = threadCreate(WorkerMain, NULL, 64 * 1024, prio, 2, false);   // core 2: free on the New 3DS
        sWorkerState = sWorker ? 1 : -1;
        PlatLog("worker thread: %s", sWorker ? "running on core 2" : "unavailable, drawing on one core");
    }
    if (sWorkerState < 0) return 0;
    sJobFn = fn; sJobArg = arg;
    LightEvent_Signal(&sGo);
    return 1;
}

void PlatJobWait(void) { LightEvent_Wait(&sDone); }

// ---- input -------------------------------------------------------------
static PortPad sPad;

int PlatPump(void)
{
    static const struct { u32 key, pad; } map[] = {
        { KEY_A, PAD_A }, { KEY_B, PAD_B }, { KEY_X, PAD_X }, { KEY_Y, PAD_Y }, { KEY_SELECT, PAD_SELECT }, { KEY_START, PAD_START },
        { KEY_DRIGHT, PAD_RIGHT }, { KEY_DLEFT, PAD_LEFT }, { KEY_DUP, PAD_UP }, { KEY_DDOWN, PAD_DOWN },
        { KEY_L, PAD_L }, { KEY_R, PAD_R }, { KEY_ZL, PAD_ZL }, { KEY_ZR, PAD_ZR }, { KEY_TOUCH, PAD_TOUCH },
        { KEY_CPAD_RIGHT, PAD_CRIGHT }, { KEY_CPAD_LEFT, PAD_CLEFT }, { KEY_CPAD_UP, PAD_CUP }, { KEY_CPAD_DOWN, PAD_CDOWN },
    };
    if (!aptMainLoop()) return 0;
    hidScanInput();
    const u32 held = hidKeysHeld(), down = hidKeysDown();
    sPad.held = sPad.down = 0;
    for (unsigned i = 0; i < sizeof map / sizeof map[0]; i++) {
        if (held & map[i].key) sPad.held |= map[i].pad;
        if (down & map[i].key) sPad.down |= map[i].pad;
    }
    sPad.touch = (held & KEY_TOUCH) != 0;
    if (sPad.touch) { touchPosition t; hidTouchRead(&t); sPad.tx = t.px; sPad.ty = t.py; }
    return 1;
}

void PlatPad(PortPad *p) { *p = sPad; }

int PlatBattery(int *level, int *charging)
{
    static int state;                             // 0 not tried, 1 service open, -1 not there
    if (!state) state = R_SUCCEEDED(ptmuInit()) ? 1 : -1;
    u8 l = 0, c = 0;
    if (state < 0 || R_FAILED(PTMU_GetBatteryLevel(&l)) || R_FAILED(PTMU_GetBatteryChargeState(&c))) return 0;
    *level = l > 5 ? 5 : l;
    *charging = c != 0;
    return 1;
}

// ---- helper thread for files -----------------------------------------------
// On the game's own core at a lower priority: it runs while the game waits for the screen, and most of its time is
// spent waiting for the SD card anyway.
static Thread sBgThread;
static LightEvent sBgGo, sBgDone;
static void (*sBgFn)(void *);
static void *sBgArg;
static int sBgState;                              // 0 untried, 1 running, -1 unavailable
static volatile int sBgQuit, sBgIdle = 1;

static void BgMain(void *arg)
{
    (void)arg;
    for (;;) {
        LightEvent_Wait(&sBgGo);
        if (sBgQuit) return;
        sBgFn(sBgArg);
        __dmb();
        sBgIdle = 1;
        LightEvent_Signal(&sBgDone);
    }
}

int PlatBgStart(void (*fn)(void *), void *arg)
{
    if (!sBgState) {
        LightEvent_Init(&sBgGo, RESET_ONESHOT);
        LightEvent_Init(&sBgDone, RESET_STICKY);
        s32 prio = 0x30;
        svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
        sBgThread = threadCreate(BgMain, NULL, 32 * 1024, prio < 0x3E ? prio + 1 : prio, -2, false);
        sBgState = sBgThread ? 1 : -1;
        if (!sBgThread) PlatLog("file thread: unavailable, saves are written between frames");
    }
    if (sBgState < 0) return 0;
    sBgFn = fn; sBgArg = arg;
    LightEvent_Clear(&sBgDone);
    sBgIdle = 0;
    __dmb();
    LightEvent_Signal(&sBgGo);
    return 1;
}
int PlatBgDone(void) { return sBgIdle; }
void PlatBgWait(void) { if (!sBgIdle) LightEvent_Wait(&sBgDone); }

// ---- audio -------------------------------------------------------------
#define NBUF 8
#define BUF_FRAMES 672
static ndspWaveBuf sWave[NBUF];
static s16 *sAudioMem;
static int sAudioOk, sNextBuf;

static void AudioInit(void)
{
    if (R_FAILED(ndspInit())) { PlatLog("audio: DSP firmware missing, running silent"); return; }
    sAudioMem = linearAlloc(NBUF * BUF_FRAMES * 4);
    if (!sAudioMem) { ndspExit(); return; }
    memset(sAudioMem, 0, NBUF * BUF_FRAMES * 4);
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    ndspChnReset(0);
    ndspChnSetInterp(0, NDSP_INTERP_LINEAR);
    ndspChnSetFormat(0, NDSP_FORMAT_STEREO_PCM16);
    float mix[12] = { 1.0f, 1.0f };
    ndspChnSetMix(0, mix);
    memset(sWave, 0, sizeof sWave);
    for (int i = 0; i < NBUF; i++) {
        sWave[i].data_pcm16 = sAudioMem + i * BUF_FRAMES * 2;
        sWave[i].status = NDSP_WBUF_DONE;
    }
    sAudioOk = 1;
}

void PlatAudioQueue(const s16 *stereo, int frames, int rate)
{
    static int sRateSet;
    if (!sAudioOk) return;
    if (!sRateSet) {
        // One block per displayed frame: match the block rate to the panel's
        // refresh so the queue neither drains nor piles up.
        ndspChnSetRate(0, (float)frames * 59.8261f);
        sRateSet = 1;
        (void)rate;
    }
    if (frames > BUF_FRAMES) frames = BUF_FRAMES;

    int queued = 0;
    for (int i = 0; i < NBUF; i++)
        if (sWave[i].status == NDSP_WBUF_QUEUED || sWave[i].status == NDSP_WBUF_PLAYING) queued++;
    if (queued >= NBUF - 1) return;                 // far ahead: drop this block
    int reps = queued == 0 ? 3 : 1;                 // ran dry: rebuild a small cushion
    while (reps--) {
        ndspWaveBuf *wb = &sWave[sNextBuf];
        if (wb->status == NDSP_WBUF_QUEUED || wb->status == NDSP_WBUF_PLAYING) return;
        if (reps) memset(wb->data_pcm16, 0, frames * 4);
        else memcpy(wb->data_pcm16, stereo, frames * 4);
        wb->nsamples = frames;
        DSP_FlushDataCache(wb->data_pcm16, frames * 4);
        ndspChnWaveBufAdd(0, wb);
        sNextBuf = (sNextBuf + 1) % NBUF;
    }
}

// ---- files / log -------------------------------------------------------
static FILE *sLog;

int PlatFileRead(const char *name, void *buf, size_t size)
{
    char path[160]; snprintf(path, sizeof path, DATA_DIR "/%s", name);
    FILE *f = fopen(path, "rb"); if (!f) return -1;
    int n = fread(buf, 1, size, f); fclose(f); return n;
}

static int ReplaceSave(const char *path, const char *tmp, size_t size)
{
    struct stat info;
    if (stat(path, &info) != 0) {
        if (errno != ENOENT) return -1;
    } else if (info.st_size >= (off_t)size) {
        char backup[] = DATA_DIR "/" PORT_SAVE_NAME ".bak";
        // The 3DS filesystem can require the destination to be absent.
        if (remove(backup) != 0 && errno != ENOENT) return -1;
        if (rename(path, backup) != 0) return -1;
    } else if (remove(path) != 0) {
        // Keep the backup when replacing an incomplete primary.
        return -1;
    }
    return rename(tmp, path);
}

int PlatFileRename(const char *from, const char *to)
{
    char a[160], b[160];
    snprintf(a, sizeof a, DATA_DIR "/%s", from);
    snprintf(b, sizeof b, DATA_DIR "/%s", to);
    struct stat info;
    if (stat(a, &info) != 0) return -1;
    remove(b);                                      // the 3DS filesystem does not replace files by renaming
    return rename(a, b);
}

int PlatFileWrite(const char *name, const void *buf, size_t size)
{
    char path[160], tmp[168];
    snprintf(path, sizeof path, DATA_DIR "/%s", name);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb"); if (!f) return -1;
    size_t n = fwrite(buf, 1, size, f);
    int closed = fclose(f);
    if (n != size || closed != 0) { remove(tmp); return -1; }
    int result;
    if (!strcmp(name, PORT_SAVE_NAME)) {
        result = ReplaceSave(path, tmp, size);
    } else {
        result = remove(path);
        if (result == 0 || errno == ENOENT) result = rename(tmp, path);
    }
    if (result != 0) { remove(tmp); return -1; }
    return (int)n;
}


void PlatLog(const char *fmt, ...)
{
    char line[256];
    va_list ap; va_start(ap, fmt); vsnprintf(line, sizeof line, fmt, ap); va_end(ap);
    if (sConsole) printf("%s\n", line);
    if (sLog) { fprintf(sLog, "%s\n", line); fflush(sLog); }
    if (strncmp(line, "perf:", 5)) CrashNote("%s", line);     // perf lines live in log.txt; keep the crumbs for events
}

u32 PlatTicksMs(void) { return (u32)osGetTime(); }
u32 PlatTicksUs(void) { return (u32)(svcGetSystemTick() * 1000000ull / SYSCLOCK_ARM11); }

static aptHookCookie sAptCookie;

void PlatShutdown(void)
{
    aptUnhook(&sAptCookie);
    if (sBgState == 1) {                            // the file helper has nothing left to do (PortSystemSuspend waited for it)
        PlatBgWait();
        sBgQuit = 1;
        LightEvent_Signal(&sBgGo);
        if (R_SUCCEEDED(threadJoin(sBgThread, 1000000000ULL))) threadFree(sBgThread);
        sBgState = -1;
    }
    ptmuExit();
    // The drawing helper on core 2 is told to finish and waited for (at most a second), so it never runs during exit.
    if (sWorkerState == 1) {
        sQuit = 1;
        LightEvent_Signal(&sGo);
        if (R_SUCCEEDED(threadJoin(sWorker, 1000000000ULL))) threadFree(sWorker);
        sWorkerState = -1;
    }
    GpuShutdown(1);
    if (sLog) fclose(sLog);
    if (sAudioOk) { ndspChnWaveBufClear(0); ndspExit(); linearFree(sAudioMem); }
    gfxExit();
}

void PlatFatalScreen(const char *text)
{
    GpuShutdown(0);                                 // the text screen is drawn by the CPU; the boot guard stays, so the next boot is safe
    gfxSetDoubleBuffering(GFX_BOTTOM, false);
    consoleInit(GFX_BOTTOM, NULL);
    printf("\x1b[2J\x1b[H%s\n\nSaved to %s/crash.txt\nPress START to exit.\n", text, DATA_DIR);
    gfxFlushBuffers(); gfxSwapBuffers();
    while (aptMainLoop()) {
        hidScanInput();
        if (hidKeysDown() & KEY_START) break;
        gspWaitForVBlank();
    }
    PlatShutdown();
    exit(1);
}

// ---- CPU exceptions -> crash logger -------------------------------------
static u8 sExcStack[0x4000] __attribute__((aligned(8)));
extern char __start__[], __end__[];
extern char etext[] __attribute__((weak));

static void OnException(ERRF_ExceptionInfo *ex, CpuRegisters *regs)
{
    static const char *kinds[] = { "prefetch abort", "data abort", "undefined instruction", "VFP" };
    static char stk[400];
    int n = 0;
    u32 *sp = (u32 *)regs->sp;
    // Return addresses still on the stack, newest first: a poor man's backtrace.
    if (((u32)sp & 3) == 0 && (u32)sp >= 0x08000000)
        for (int i = 0; i < 300 && n < 380; i++) {
            u32 v = sp[i];
            if (v >= (u32)__start__ && v < (u32)__end__ && (v & 3) == 0 && v < (u32)__start__ + 0x400000)
                n += snprintf(stk + n, sizeof stk - n, "%08lx ", (unsigned long)v);
        }
    CrashFatal("%s\npc  %08lx  lr %08lx\nsp  %08lx  far %08lx\nr0  %08lx  r1 %08lx\nr2  %08lx  r3 %08lx\nr4  %08lx  r5 %08lx\nr6  %08lx  r7 %08lx\nstack: %s",
               ex->type < 4 ? kinds[ex->type] : "exception",
               (unsigned long)regs->pc, (unsigned long)regs->lr, (unsigned long)regs->sp, (unsigned long)ex->far,
               (unsigned long)regs->r[0], (unsigned long)regs->r[1], (unsigned long)regs->r[2], (unsigned long)regs->r[3],
               (unsigned long)regs->r[4], (unsigned long)regs->r[5], (unsigned long)regs->r[6], (unsigned long)regs->r[7], stk);
}

// HOME Menu, sleep (lid closed) and exit: write what is pending first; coming back, pause a table in play.
static void OnApt(APT_HookType hook, void *param)
{
    (void)param;
    switch (hook) {
    case APTHOOK_ONSUSPEND: case APTHOOK_ONSLEEP: case APTHOOK_ONEXIT:
        PortSystemSuspend();
        GpuSuspendNote();                           // the GPU presenter has been running fine: no SAFE BOOT if the console never wakes
        break;
    case APTHOOK_ONRESTORE: case APTHOOK_ONWAKEUP:
        PortSystemResume();
        break;
    default:
        break;
    }
}

void PlatInit(int argc, char **argv)
{
    (void)argc; (void)argv;
    osSetSpeedupEnable(true);                       // New 3DS: full clock speed
    gfxInitDefault();
    gfxSetScreenFormat(GFX_TOP, GSP_RGB565_OES);
    gfxSetScreenFormat(GFX_BOTTOM, GSP_RGB565_OES);
    gfxSetDoubleBuffering(GFX_TOP, true);
    gfxSetDoubleBuffering(GFX_BOTTOM, false);
    consoleInit(GFX_BOTTOM, NULL);
    threadOnException(OnException, sExcStack + sizeof sExcStack, WRITE_DATA_TO_HANDLER_STACK);

    mkdir("sdmc:/3ds", 0777);
    mkdir(DATA_DIR, 0777);
    sLog = fopen(DATA_DIR "/log.txt", "w");

    char mode;
    if (PlatFileRead("gpu.cfg", &mode, 1) == 1 && mode >= '0' && mode <= '3') {
        gPortGpuMode = gPortGpuStarted = mode;
        if (mode == '0') gPortGpuActiveMode = '0';
    }
    ClearTop();
    AudioInit();
    aptHook(&sAptCookie, OnApt, NULL);
}

void AgbMain(void);

int main(int argc, char **argv)
{
    PlatInit(argc, argv);
    CrashInit();
    PlatLog("Pokemon Pinball R&S 3DS port");
    PlatLog("build %s", PORT_BUILD_ID);
    {
        bool n3 = false;
        APT_CheckNew3DS(&n3);
        PlatLog("system: new3ds=%d heap=%uMB linear free=%uKB", (int)n3, (unsigned)(envGetHeapSize() >> 20),
                (unsigned)(linearSpaceFree() >> 10));
        PlatLog("perf lines below: fps, frame time, then ms per frame spent in game / ppu / blit / sound / idle (waiting for vsync)");
    }
    PortConfigLoad();
    PortStatsLoad();
    PortSaveInit();
    PortAudioInit();
    AgbMain();
    return 0;
}
