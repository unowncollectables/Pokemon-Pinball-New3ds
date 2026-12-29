// Audio output for the port.
//
// The game's own sound engine (sequencer and PCM mixer) is assembled from the
// user's decomp tree and runs unchanged; it leaves each frame's samples in
// its 8-bit buffer exactly as it did for the GBA's sound FIFOs. This file is
// the part that hardware used to do: pick those samples up, synthesise the
// four Game Boy tone channels from the sound registers, and hand the result
// to the platform.
#include <stdio.h>
#include <string.h>
#include "port.h"

#define OUT_SPF 672                 // 3x the engine's 224 samples per frame
#define OUT_RATE 40137
#define PCM_HALF 0x630              // right buffer, then left buffer

extern u8 *gGbaSoundInfoPtr;
extern const u32 gPortSongFixups[];

static s32 sMix[OUT_SPF * 2];
static s16 sOut[OUT_SPF * 2];
static u32 sPcmOffset;
static s32 sPrevR, sPrevL;

// ---- Game Boy tone channels -------------------------------------------
// The engine drives these through the sound registers once per frame, so
// the synth simply reads the registers back after it has run.
static struct {
    u32 phase;          // 16.16 position within the waveform period
    u32 lfsr;
    s32 length;         // remaining samples when length counting, else -1
    u8 on;
    u32 sweepClock, sweepFreq;
} sPsg[4];

static void PsgFrame(void)
{
    u8 *io = gGbaIo;
    u16 cntX = *(u16 *)(io + 0x84);
    if (!(cntX & 0x80)) return;
    u8 nr50 = io[0x80], nr51 = io[0x81];
    int ratio = *(u16 *)(io + 0x82) & 3;        // 0: 25%, 1: 50%, 2: 100%
    s32 masterR = (nr50 & 7) + 1, masterL = ((nr50 >> 4) & 7) + 1;

    static const u8 duty[4] = { 0x80, 0x81, 0xE1, 0x7E };

    for (int c = 0; c < 4; c++) {
        int base = c == 0 ? 0x60 : c == 1 ? 0x66 : c == 2 ? 0x70 : 0x76;
        u8 r1 = c == 0 ? io[0x62] : c == 1 ? io[0x68] : c == 2 ? io[0x72] : io[0x78];
        u8 r2 = c == 0 ? io[0x63] : c == 1 ? io[0x69] : c == 2 ? io[0x73] : io[0x79];
        u8 r3 = c == 0 ? io[0x64] : c == 1 ? io[0x6C] : c == 2 ? io[0x74] : io[0x7C];
        u8 *r4 = c == 0 ? &io[0x65] : c == 1 ? &io[0x6D] : c == 2 ? &io[0x75] : &io[0x7D];
        (void)base;

        if (*r4 & 0x80) {                        // trigger
            *r4 &= 0x7F;
            sPsg[c].on = 1;
            sPsg[c].phase = 0;
            sPsg[c].lfsr = 0x7FFF;
            sPsg[c].sweepClock = 0;
            sPsg[c].sweepFreq = r3 | ((*r4 & 7) << 8);
            if (*r4 & 0x40) {
                int len = c == 2 ? 256 - r1 : 64 - (r1 & 0x3F);
                sPsg[c].length = len * OUT_RATE / 256;
            } else sPsg[c].length = -1;
        }
        if (!sPsg[c].on) continue;

        s32 vol;                                 // 0..15 scale
        if (c == 2) {
            if (!(io[0x70] & 0x80)) continue;
            static const u8 wv[4] = { 0, 4, 2, 1 };
            vol = (r2 & 0x80) ? 3 : wv[(r2 >> 5) & 3];   // quarters
        } else {
            vol = r2 >> 4;
        }
        if (!vol) continue;

        u32 freq = r3 | ((*r4 & 7) << 8);
        u32 step;                                // waveform steps per sample, 16.16
        if (c < 2) step = (u32)(((unsigned long long)(131072 * 8) << 16) / ((2048 - freq) * OUT_RATE));
        else if (c == 2) step = (u32)(((unsigned long long)2097152 << 16) / ((2048 - freq) * OUT_RATE));
        else {
            int r = r3 & 7, s = r3 >> 4;
            u32 hz = r ? (524288 / r) >> (s + 1) : (524288 * 2) >> (s + 1);
            step = (u32)(((unsigned long long)hz << 16) / OUT_RATE);
        }

        int panR = nr51 & (1 << c), panL = nr51 & (0x10 << c);
        // One channel at full volume spans a quarter of a direct-sound voice.
        s32 gainR = panR ? (masterR * 8192 / 8) >> (2 - ratio) : 0;
        s32 gainL = panL ? (masterL * 8192 / 8) >> (2 - ratio) : 0;
        const u8 *wave = io + 0x90;
        u8 d = duty[r1 >> 6];
        s32 *out = sMix;

        for (int i = 0; i < OUT_SPF; i++) {
            s32 s;
            if (sPsg[c].length >= 0 && sPsg[c].length-- == 0) { sPsg[c].on = 0; break; }
            if (c < 2) {
                s = ((d >> ((sPsg[c].phase >> 16) & 7)) & 1) ? vol : -vol;
                s = s * 16 / 15;
            } else if (c == 2) {
                u32 pos = (sPsg[c].phase >> 16) & 31;
                u8 b = wave[pos >> 1];
                s32 smp = (pos & 1) ? (b & 0xF) : (b >> 4);
                s = ((smp * 2 - 15) * vol * 16) / (15 * 4);
            } else {
                u32 n = sPsg[c].phase >> 16;
                sPsg[c].phase &= 0xFFFF;
                while (n--) {
                    u32 bit = (sPsg[c].lfsr ^ (sPsg[c].lfsr >> 1)) & 1;
                    sPsg[c].lfsr >>= 1;
                    if (r3 & 8) sPsg[c].lfsr = (sPsg[c].lfsr & ~0x40u) | (bit << 6);
                    else sPsg[c].lfsr = (sPsg[c].lfsr & ~0x4000u) | (bit << 14);
                }
                s = (sPsg[c].lfsr & 1) ? -vol : vol;
                s = s * 16 / 15;
            }
            sPsg[c].phase += step;
            out[0] += (s * gainL) >> 4;
            out[1] += (s * gainR) >> 4;
            out += 2;
        }
    }
}


// Jump targets inside song data are filled in here (see tools/prepare.py).
void PortAudioInit(void)
{
    for (const u32 *f = gPortSongFixups; f[0]; f += 2) memcpy((void *)f[0], &f[1], 4);
}

// Where in its buffer the engine is about to write this frame's samples.
static u32 sMixStart;

// Safety net: a track whose read pointer is garbage would crash the engine
// on the next fetch. Catch it, log which song and track, and stop the track.
extern u8 gMPlayInfo_BGM[], gMPlayInfo_SE1[], gMPlayInfo_SE2[], gMPlayInfo_SE3[];

// A track whose read pointer leaves ROM/RAM is stopped before the mixer can
// follow it. If it was the music, PortAudioFrame starts the same song again
// (outside the sound interrupt), so a glitch costs a moment of silence rather
// than the rest of the table's music.
static volatile int sBgmBroken;
static int sBadDetailLogged;

static void LogBadTrack(const u8 *tr)
{
    char line[200];
    for (int row = -4; row < 5; row++) {
        int off = row * 16;
        int n = snprintf(line, sizeof line, "audio:  %s %c0x%02x:", row < 0 ? "before" : "track ", off < 0 ? '-' : '+', off < 0 ? -off : off);
        for (int k = 0; k < 16; k++) n += snprintf(line + n, sizeof line - n, " %02x", tr[row * 16 + k]);
        PlatLog("%s", line);
    }
    PlatLog("audio:  frame %u, table state %d", (unsigned)gPortFrame, PortGamePauseState());
}

static void AuditTracks(void)
{
    static u8 *const players[4] = { gMPlayInfo_BGM, gMPlayInfo_SE1, gMPlayInfo_SE2, gMPlayInfo_SE3 };
    static const char *const names[4] = { "BGM", "SE1", "SE2", "SE3" };
    for (int p = 0; p < 4; p++) {
        u8 *mp = players[p];
        if (*(u32 *)(mp + 0x34) != 0x68736D53) continue;          // player not initialised
        u32 n = mp[8];
        u8 *tr = *(u8 **)(mp + 0x2C);
        if (!tr || n > 16) continue;
        for (u32 i = 0; i < n; i++, tr += 0x50) {
            if (!(tr[0] & 0x80)) continue;
            u32 cmd = *(u32 *)(tr + 0x40);
            if (cmd >= 0x10000 && cmd < 0x04000000) continue;
            PlatLog("audio: bad track pointer %08x (%s track %u, song header %08x, flags %02x); track stopped",
                    cmd, names[p], (unsigned)i, (unsigned)*(u32 *)mp, tr[0]);
            if (!sBadDetailLogged) { sBadDetailLogged = 1; LogBadTrack(tr); }
            tr[0] = 0;
            if (p == 0) sBgmBroken = 1;
        }
    }
}

static void RecoverBgm(void)
{
    static u32 sLastAt, sWindowAt, sCount;
    static int sGaveUp;
    if (!sBgmBroken) return;
    u32 now = gPortFrame;
    if (sLastAt && now - sLastAt < 120) return;                 // at most one restart every 2 seconds
    sBgmBroken = 0;
    if (sGaveUp) return;
    if (!sWindowAt || now - sWindowAt > 600) { sWindowAt = now; sCount = 0; }
    if (++sCount > 3) {
        sGaveUp = 1;
        PlatLog("audio: music kept breaking (3 restarts in 10 s); leaving it stopped");
        return;
    }
    sLastAt = now;
    int song = PortBgmRestart();
    if (song >= 0) PlatLog("audio: restarted music (song %d)", song);
    else PlatLog("audio: could not find the music to restart it");
}

int PortAudioDump(char *dst, int cap)
{
    static u8 *const players[4] = { gMPlayInfo_BGM, gMPlayInfo_SE1, gMPlayInfo_SE2, gMPlayInfo_SE3 };
    static const char *const names[4] = { "BGM", "SE1", "SE2", "SE3" };
    int n = snprintf(dst, cap, "\nsound engine:\n");
    for (int p = 0; p < 4 && n < cap - 200; p++) {
        u8 *mp = players[p];
        n += snprintf(dst + n, cap - n, "  %s song %08x status %08x tracks %u ident %08x\n", names[p],
                      (unsigned)*(u32 *)mp, (unsigned)*(u32 *)(mp + 4), (unsigned)mp[8], (unsigned)*(u32 *)(mp + 0x34));
        u8 *tr = *(u8 **)(mp + 0x2C);
        u32 cnt = mp[8];
        if (!tr || cnt > 16 || (u32)tr < 0x10000) continue;
        for (u32 i = 0; i < cnt && n < cap - 200; i++, tr += 0x50) {
            u32 cmd = *(u32 *)(tr + 0x40);
            if (!(tr[0] & 0x80)) continue;
            n += snprintf(dst + n, cap - n, "    t%u flags %02x cmd %08x\n", (unsigned)i, tr[0], (unsigned)cmd);
            if (cmd < 0x10000 || cmd >= 0x04000000) {
                n += snprintf(dst + n, cap - n, "    bad track bytes:");
                for (int k = 0; k < 0x50 && n < cap - 8; k++) n += snprintf(dst + n, cap - n, "%s%02x", k % 16 ? " " : "\n     ", tr[k]);
                n += snprintf(dst + n, cap - n, "\n    64 bytes before the track:");
                for (int k = -0x40; k < 0 && n < cap - 8; k++) n += snprintf(dst + n, cap - n, "%s%02x", (k + 0x40) % 16 ? " " : "\n     ", tr[k]);
                n += snprintf(dst + n, cap - n, "\n");
            }
        }
    }
    return n;
}

void PortAudioBeforeMix(void)
{
    AuditTracks();
    sMixStart = PlatTicksUs();
    const u8 *si = gGbaSoundInfoPtr;
    sPcmOffset = 0;
    if (!si) return;
    u32 counter = si[4], period = si[0xB], spv = *(const u32 *)(si + 0x10);
    if (counter > 1) sPcmOffset = (period - (counter - 1)) * spv;
}

void PortAudioAfterMix(void)
{
    const u8 *si = gGbaSoundInfoPtr;
    u32 spv = si ? *(const u32 *)(si + 0x10) : 0;
    memset(sMix, 0, sizeof sMix);
    if (si && spv && spv <= OUT_SPF && sPcmOffset + spv <= PCM_HALF) {
        const s8 *r = (const s8 *)si + 0x350 + sPcmOffset, *l = r + PCM_HALF;
        // Linear upsample to the output rate.
        u32 pos = 0, step = (spv << 16) / OUT_SPF;
        for (int i = 0; i < OUT_SPF; i++, pos += step) {
            u32 k = pos >> 16; s32 fr = pos & 0xFFFF;
            s32 r0 = k ? r[k - 1] << 8 : sPrevR, r1 = r[k] << 8;
            s32 l0 = k ? l[k - 1] << 8 : sPrevL, l1 = l[k] << 8;
            sMix[i * 2] = l0 + (((l1 - l0) * fr) >> 16);
            sMix[i * 2 + 1] = r0 + (((r1 - r0) * fr) >> 16);
        }
        sPrevR = r[spv - 1] << 8; sPrevL = l[spv - 1] << 8;
    }
    PsgFrame();
    for (int i = 0; i < OUT_SPF * 2; i++) {
        s32 v = sMix[i];
        sOut[i] = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
    }
    PlatAudioQueue(sOut, OUT_SPF, OUT_RATE);
    PerfAdd(PERF_SOUND, PlatTicksUs() - sMixStart);
}

void PortAudioFrame(void) { RecoverBgm(); }

// ---- the settings panel ------------------------------------------------------------------------------------------------
// The panel stops the game, and with it the game's sound. Its own small sounds are made here: two soft notes at most.
// The last sample of the game's sound is let down gently, so stopping it does not click.
static int sUiNote[2], sUiLeft, sUiLen;
static u32 sUiPhase;
void PortUiSound(int which)
{
    static const short note[6][3] = { { 0, 0, 0 }, { 880, 880, 1 }, { 988, 1319, 3 }, { 659, 988, 4 }, { 988, 659, 4 }, { 220, 196, 5 } };
    sUiNote[0] = note[which][0]; sUiNote[1] = note[which][1];
    sUiLeft = sUiLen = note[which][2] * OUT_SPF;
}

void PortUiAudioFrame(void)
{
    static s32 tailL, tailR;
    if (sOut[OUT_SPF * 2 - 2] || sOut[OUT_SPF * 2 - 1]) { tailL = sOut[OUT_SPF * 2 - 2]; tailR = sOut[OUT_SPF * 2 - 1]; }
    for (int i = 0; i < OUT_SPF; i++) {
        s32 v = 0;
        if (sUiLeft > 0) {
            int f = sUiNote[sUiLeft * 2 > sUiLen ? 0 : 1];
            sUiPhase += (u32)(((unsigned long long)f << 32) / OUT_RATE);
            s32 t = (s32)(sUiPhase >> 16) - 32768;                    // a triangle wave, fading out
            if (t < 0) t = -t;
            v = (t - 16384) / 5;
            v = (s32)((long long)v * sUiLeft / sUiLen);
            sUiLeft--;
        }
        tailL -= tailL / 64; tailR -= tailR / 64;
        if (tailL > -64 && tailL < 64) tailL = 0;
        if (tailR > -64 && tailR < 64) tailR = 0;
        sOut[i * 2] = (s16)(v + tailL * 7 / 8);
        sOut[i * 2 + 1] = (s16)(v + tailR * 7 / 8);
    }
    PlatAudioQueue(sOut, OUT_SPF, OUT_RATE);
    sOut[OUT_SPF * 2 - 2] = sOut[OUT_SPF * 2 - 1] = 0;                // the tail carries on by itself from here
}

// For the headless test: point every playing music track at nothing. Returns how many it broke.
int PortAudioTestBreak(void)
{
    u8 *mp = gMPlayInfo_BGM;
    u8 *tr = *(u8 **)(mp + 0x2C);
    int n = 0;
    if (*(u32 *)(mp + 0x34) != 0x68736D53 || !tr || mp[8] > 16) return 0;
    for (u32 i = 0; i < mp[8]; i++, tr += 0x50)
        if (tr[0] & 0x80) { *(u32 *)(tr + 0x40) = 0; n++; }
    return n;
}
