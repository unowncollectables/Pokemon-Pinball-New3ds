// Headless test platform: runs the game with scripted input and dumps frames.
//   pinball_headless --frames N --dump 60,120 --keys "100:A,200:START" --out dir
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <signal.h>
#include <ucontext.h>
#include "port.h"

static u32 sMaxFrames = 600;
static char sOut[256] = ".";
static u32 sDump[4096]; static int sNumDump; static u32 sDumpEvery;
static struct { u32 frame, len, keys; int tx, ty; } sKeys[8192]; static int sNumKeys;
static FILE *sWav; static u32 sWavFrames; static int sWavRate;
static int sBonusCheck, sTrace;

int HeadlessBonusStep(int isBonusField)
{
    if (!sBonusCheck) return 0;
    if (gPortFrame == 1300 && !isBonusField) {
        PlatLog("check: enter bonus");
        return 1;
    }
    if (gPortFrame == 1600 && isBonusField) {
        PlatLog("check: leave bonus");
        return 1;
    }
    return 0;
}

// The buttons by name; CR CL CU CD is the circle pad, and T<x>.<y> touches the bottom screen there.
static u32 KeyBit(const char *n, int *tx, int *ty)
{
    static const char *names[] = { "A", "B", "SELECT", "START", "RIGHT", "LEFT", "UP", "DOWN", "R", "L", "X", "Y", "ZL", "ZR", "CR", "CL", "CU", "CD" };
    for (int i = 0; i < 18; i++) if (!strcmp(n, names[i])) return 1u << i;
    if (n[0] == 'T' && sscanf(n + 1, "%d.%d", tx, ty) == 2) return PAD_TOUCH;
    fprintf(stderr, "unknown button %s\n", n);
    exit(2);
}

// Settings a test asks for (after settings.cfg was read). The intro plays unless PORT_SKIP_INTRO is given, so that
// scripted button presses keep their timing.
static void TestSettings(void)
{
    static const struct { const char *env; int *value; } set[] = {
        { "PORT_VIEW", &gPortView }, { "PORT_MENU_SHARP", &gPortMenuSharp }, { "PORT_CONTROLS", &gCfg.controls }, { "PORT_CIRCLE", &gCfg.circle },
        { "PORT_TOUCH", &gCfg.touch }, { "PORT_FPS", &gCfg.fps }, { "PORT_BATTERY_SIGN", &gCfg.battery }, { "PORT_EXTRAS", &gPortExtras },
    };
    for (unsigned i = 0; i < sizeof set / sizeof set[0]; i++) if (getenv(set[i].env)) *set[i].value = atoi(getenv(set[i].env));
    gPortSkipIntro = getenv("PORT_SKIP_INTRO") != NULL;
}

void PlatInit(int argc, char **argv)
{
    sBonusCheck = getenv("PORT_TEST_BONUS") != NULL;
    sTrace = getenv("PORT_TEST_TRACE") != NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--frames")) sMaxFrames = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--out")) snprintf(sOut, sizeof sOut, "%s", argv[++i]);
        else if (!strcmp(argv[i], "--slow-ppu")) gPpuForceSlow = 1;
        else if (!strcmp(argv[i], "--every")) sDumpEvery = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--dump")) {
            for (char *t = strtok(argv[++i], ","); t; t = strtok(NULL, ",")) sDump[sNumDump++] = atoi(t);
        } else if (!strcmp(argv[i], "--keys")) {      // frame[+len]:KEY[+KEY]
            for (char *t = strtok(argv[++i], ","); t; t = strtok(NULL, ",")) {
                char *c = strchr(t, ':'); if (!c) continue; *c++ = 0;
                char *pl = strchr(t, '+');
                sKeys[sNumKeys].len = pl ? atoi(pl + 1) : 4;
                sKeys[sNumKeys].frame = atoi(t);
                u32 k = 0; char *q;
                int *tx = &sKeys[sNumKeys].tx, *ty = &sKeys[sNumKeys].ty;
                while ((q = strchr(c, '+'))) { *q = 0; k |= KeyBit(c, tx, ty); c = q + 1; }
                k |= KeyBit(c, tx, ty);
                sKeys[sNumKeys++].keys = k;
            }
        } else if (!strcmp(argv[i], "--wav")) {
            sWav = fopen(argv[++i], "wb");
            if (sWav) { char hdr[44] = {0}; fwrite(hdr, 1, 44, sWav); }
        }
    }
}

static void FinishWav(void)
{
    if (!sWav) return;
    u32 bytes = sWavFrames * 4, v;
    fseek(sWav, 0, SEEK_SET);
    fwrite("RIFF", 1, 4, sWav); v = 36 + bytes; fwrite(&v, 4, 1, sWav);
    fwrite("WAVEfmt ", 1, 8, sWav); v = 16; fwrite(&v, 4, 1, sWav);
    u16 h = 1; fwrite(&h, 2, 1, sWav); h = 2; fwrite(&h, 2, 1, sWav);
    v = sWavRate; fwrite(&v, 4, 1, sWav); v = sWavRate * 4; fwrite(&v, 4, 1, sWav);
    h = 4; fwrite(&h, 2, 1, sWav); h = 16; fwrite(&h, 2, 1, sWav);
    fwrite("data", 1, 4, sWav); fwrite(&bytes, 4, 1, sWav);
    fclose(sWav); sWav = NULL;
}

// Test hooks: PORT_TEST_SUSPEND=<frame> acts as if the HOME Menu opened and closed at that frame;
// PORT_TEST_BREAKBGM=<frame> breaks the music's read pointer, as the rare music cut-out did.
int PlatPump(void)
{
    static int sInit, sSuspendAt = -1, sBreakAt = -1;
    if (!sInit) {
        sInit = 1;
        const char *e = getenv("PORT_TEST_SUSPEND");
        if (e) sSuspendAt = atoi(e);
        e = getenv("PORT_TEST_BREAKBGM");
        if (e) sBreakAt = atoi(e);
    }
    if ((int)gPortFrame == sSuspendAt) {
        printf("check: suspend at frame %u, table state %d\n", (unsigned)gPortFrame, PortGamePauseState());
        PortSystemSuspend();
        PortSystemResume();
    }
    if ((int)gPortFrame == sBreakAt)
        printf("check: broke %d music track(s) at frame %u\n", PortAudioTestBreak(), (unsigned)gPortFrame);
    if (sSuspendAt >= 0 && (int)gPortFrame == sSuspendAt + 240)
        printf("check: table state %d at frame %u\n", PortGamePauseState(), (unsigned)gPortFrame);
    if (sTrace) {                       // the ball and the random numbers: two runs that print the same played the same
        int v[8];
        PortGameTrace(v);
        PlatLog("trace %u %d %d %d %d %x %d %d %d", gPortFrame, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7]);
    }
    return gPortFrame < sMaxFrames;
}

// PORT_TEST_BOT=1: a simple player. It launches, flips when the ball comes down to the flippers and answers what the game
// asks with A, so a long run sees real play. It goes by the state of the game alone: equal games get equal presses,
// and another number plays another game.
static void Bot(PortPad *p)
{
    static int on = -1, hold, wait;
    static u32 keys;
    if (on < 0) on = getenv("PORT_TEST_BOT") ? atoi(getenv("PORT_TEST_BOT")) : 0;
    int v[PORT_LIVE_N], t[8];
    PortGameLive(v);
    if (!on || !v[PORT_LIVE_ON] || v[PORT_LIVE_PAUSED]) return;
    PortGameTrace(t);
    if (hold > 0) { hold--; p->held |= keys; wait = 6; return; }
    if (wait > 0) { wait--; return; }
    const int x = t[0] / 256, y = t[1] / 256, field = v[PORT_LIVE_FIELD];
    if (v[PORT_LIVE_CHUTE]) { keys = PAD_R; hold = 20 + (gPortFrame + on * 7) % 40; return; }
    const int line = field < 2 ? 378 : 125;                  // about where the flippers are
    if (y > line && t[3] > -40 && x > 60 && x < 180) { keys = x < 100 ? PAD_L : x > 116 ? PAD_R : PAD_L | PAD_R; hold = 6 + (on + gPortFrame) % 5; return; }
    if (gPortFrame % 90 == 0) { keys = PAD_A; hold = 3; }
}

void PlatPad(PortPad *p)
{
    static u32 last;
    memset(p, 0, sizeof *p);
    for (int i = 0; i < sNumKeys; i++)
        if (gPortFrame >= sKeys[i].frame && gPortFrame < sKeys[i].frame + sKeys[i].len) {
            p->held |= sKeys[i].keys;
            if (sKeys[i].keys & PAD_TOUCH) { p->touch = 1; p->tx = sKeys[i].tx; p->ty = sKeys[i].ty; }
        }
    Bot(p);
    p->down = p->held & ~last;
    last = p->held;
}

int PlatBattery(int *level, int *charging)
{
    const char *e = getenv("PORT_BATTERY");              // "2" or "2+" (charging)
    if (!e) return 0;
    *level = atoi(e);
    *charging = strchr(e, '+') != NULL;
    return 1;
}

int PlatBgStart(void (*fn)(void *), void *arg) { (void)fn; (void)arg; return 0; }
int PlatBgDone(void) { return 1; }
void PlatBgWait(void) { }

static void DumpPpm(const u16 *fb, int h);
static void DumpPanels(int withRight);
int PlatDepth(void);
void PlatPresent(const u16 *fb)
{
    DumpPpm(fb, GBA_H);
    LayoutMenuFrame(fb);
    int depth = PlatDepth();
    if (depth) LayoutMenuStereo(depth);              // the picture sits back in its frame
    DumpPanels(depth != 0);
}
#include <pthread.h>
static pthread_t sWorker;
static pthread_mutex_t sMu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t sCv = PTHREAD_COND_INITIALIZER;
static void (*sJobFn)(void *);
static void *sJobArg;
static int sJobPending, sJobBusy, sWorkerState;

static void *WorkerMain(void *a)
{
    (void)a;
    pthread_mutex_lock(&sMu);
    for (;;) {
        while (!sJobPending) pthread_cond_wait(&sCv, &sMu);
        void (*fn)(void *) = sJobFn; void *arg = sJobArg;
        sJobPending = 0; sJobBusy = 1;
        pthread_mutex_unlock(&sMu);
        fn(arg);
        pthread_mutex_lock(&sMu);
        sJobBusy = 0;
        pthread_cond_broadcast(&sCv);
    }
    return NULL;
}

int PlatJobStart(void (*fn)(void *), void *arg)
{
    if (sWorkerState == 0) {
        sWorkerState = getenv("PORT_NOTHREAD") || pthread_create(&sWorker, NULL, WorkerMain, NULL) ? -1 : 1;
    }
    if (sWorkerState < 0) return 0;
    pthread_mutex_lock(&sMu);
    sJobFn = fn; sJobArg = arg; sJobPending = 1;
    pthread_cond_broadcast(&sCv);
    pthread_mutex_unlock(&sMu);
    return 1;
}

void PlatJobWait(void)
{
    pthread_mutex_lock(&sMu);
    while (sJobPending || sJobBusy) pthread_cond_wait(&sCv, &sMu);
    pthread_mutex_unlock(&sMu);
}

static void DumpPanels(int withRight)
{
    int want = sDumpEvery && gPortFrame % sDumpEvery == 0;
    for (int i = 0; i < sNumDump; i++) if (sDump[i] == gPortFrame) want = 1;
    if (!want || !getenv("PORT_LAYOUTDUMP")) return;
    static const int W[3] = { 400, 320, 400 };
    static u16 dim[400];
    const int fade = LayoutFade();                   // what the screens show while the view switches
    for (int p = 0; p < (withRight ? 3 : 2); p++) {
        char path[320];
        snprintf(path, sizeof path, "%s/f%05u_%s.ppm", sOut, (unsigned)gPortFrame, p == 2 ? "topR" : p ? "bot" : "top");
        FILE *f = fopen(path, "wb");
        if (!f) continue;
        const u16 *img = p == 2 ? LayoutTopR() : p ? LayoutBot() : LayoutTop();
        fprintf(f, "P6\n%d 240\n255\n", W[p]);
        for (int i = 0; i < W[p] * 240; i++) {
            if (fade && i % W[p] == 0) LayoutDimRow(dim, img + i, W[p], fade);
            u16 c = fade ? dim[i % W[p]] : img[i];
            u8 rgb[3] = { (c >> 11) << 3 | (c >> 11) >> 2, ((c >> 5) & 63) << 2 | ((c >> 5) & 63) >> 4, (c & 31) << 3 | (c & 31) >> 2 };
            fwrite(rgb, 1, 3, f);
        }
        fclose(f);
    }
}

int PlatDepth(void) { const char *e = getenv("PORT_DEPTH"); return e ? atoi(e) : 0; }

void PlatPresentTall(const u16 *fb, const u16 *right)
{
    const char *vs = getenv("PORT_TEST_VIEWSWITCH");    // frame of a Y press (the switch with its fade)
    if (vs && gPortFrame == (u32)atoi(vs) && !LayoutViewSwitch()) gPortView ^= 1;
    DumpPpm(fb, TALL_H);
    LayoutFrame(fb, right);
    DumpPanels(right != NULL);
    if (sTrace) {
        extern int gPortField, gPortBallY;
        int row, moving;
        LayoutFollowInfo(&row, &moving);
        PlatLog("check: tall %u %d %d %d %d", gPortFrame, gPortField, gPortBallY, row, moving);
    }
}

static void DumpPpm(const u16 *fb, int h)
{
    int want = sDumpEvery && gPortFrame % sDumpEvery == 0;
    for (int i = 0; i < sNumDump; i++) if (sDump[i] == gPortFrame) want = 1;
    if (!want) return;
    char path[320];
    snprintf(path, sizeof path, "%s/f%05u.ppm", sOut, (unsigned)gPortFrame);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", GBA_W, h);
    for (int i = 0; i < GBA_W * h; i++) {
        u16 c = fb[i];
        u8 rgb[3] = { (c >> 11) << 3 | (c >> 11) >> 2, ((c >> 5) & 63) << 2 | ((c >> 5) & 63) >> 4, (c & 31) << 3 | (c & 31) >> 2 };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
    if (getenv("PORT_DUMPMEM")) {              // raw hardware state, for analysis scripts
        static const struct { const char *n; const u8 *p; size_t len; } m[] = {
            { "io", gGbaIo, 0x400 }, { "vram", gGbaVram, 0x18000 }, { "pltt", gGbaPltt, 0x400 }, { "oam", gGbaOam, 0x400 },
            { "ewram", gGbaEwram, 0 }, };
        {
            extern u8 gBoardBGTileBuffer[], gBoardBGTileBufferAlt[];
            snprintf(path, sizeof path, "%s/f%05u.buf", sOut, (unsigned)gPortFrame);
            FILE *g = fopen(path, "wb");
            if (g) { fwrite(gBoardBGTileBuffer, 1, 32 * 0x400, g); fwrite(gBoardBGTileBufferAlt, 1, 32 * 0x400, g); fclose(g); }
        }
        for (int i = 0; i < 4; i++) {
            snprintf(path, sizeof path, "%s/f%05u.%s", sOut, (unsigned)gPortFrame, m[i].n);
            FILE *g = fopen(path, "wb");
            if (g) { fwrite(m[i].p, 1, m[i].len, g); fclose(g); }
        }
    }
}

void PlatAudioQueue(const s16 *stereo, int frames, int rate)
{
    if (!sWav) return;
    sWavRate = rate; sWavFrames += frames;
    fwrite(stereo, 4, frames, sWav);
}

u32 PlatTicksMs(void) { return 0; }
#include <time.h>
u32 PlatTicksUs(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (u32)(t.tv_sec * 1000000u + t.tv_nsec / 1000); }

int PlatFileRead(const char *name, void *buf, size_t size)
{
    char path[320]; snprintf(path, sizeof path, "%s/%s", sOut, name);
    FILE *f = fopen(path, "rb"); if (!f) return -1;
    int n = fread(buf, 1, size, f); fclose(f); return n;
}

int PlatFileRename(const char *from, const char *to)
{
    char a[320], b[320];
    snprintf(a, sizeof a, "%s/%s", sOut, from);
    snprintf(b, sizeof b, "%s/%s", sOut, to);
    return rename(a, b);
}

int PlatFileWrite(const char *name, const void *buf, size_t size)
{
    char path[320]; snprintf(path, sizeof path, "%s/%s", sOut, name);
    FILE *f = fopen(path, "wb"); if (!f) return -1;
    int n = fwrite(buf, 1, size, f); fclose(f); return n;
}

void PlatLog(const char *fmt, ...)
{
    va_list ap; va_start(ap, fmt); vfprintf(stderr, fmt, ap); va_end(ap); fputc('\n', stderr);
}

void PlatFatalScreen(const char *text) { fprintf(stderr, "FATAL:\n%s\n", text); FinishWav(); exit(3); }
void PlatShutdown(void) { FinishWav(); }

static void OnSignal(int sig, siginfo_t *si, void *ctx)
{
    ucontext_t *uc = ctx;
    extern char __executable_start[], etext[];
    static char stk[512]; int n = 0;
    unsigned long *sp = (unsigned long *)uc->uc_mcontext.arm_sp;
    for (int i = 0; i < 400 && n < 440; i++)
        if (sp[i] >= (unsigned long)__executable_start && sp[i] < (unsigned long)etext)
            n += snprintf(stk + n, sizeof stk - n, "%lx ", sp[i]);
    CrashFatal("signal %d, fault address %p, pc %08lx lr %08lx\nstack: %s", sig, si->si_addr,
               uc->uc_mcontext.arm_pc, uc->uc_mcontext.arm_lr, stk);
}

void AgbMain(void);
int main(int argc, char **argv)
{
    struct sigaction sa; memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = OnSignal; sa.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &sa, NULL); sigaction(SIGBUS, &sa, NULL); sigaction(SIGILL, &sa, NULL); sigaction(SIGFPE, &sa, NULL);
    PlatInit(argc, argv);
    CrashInit();
    PortConfigLoad();
    TestSettings();
    PortStatsLoad();
    PortSaveInit();
    PortAudioInit();
    AgbMain();
    return 0;
}
