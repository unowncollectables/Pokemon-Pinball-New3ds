// Lifetime statistics, kept by the port in stats.dat. They only watch the game; nothing here changes it.
#include <string.h>
#include "port.h"

#define MAGIC 0x54535850u              // "PXST"
PortStats gStats;
static int sDirty;
static u32 sSavedAt;
static u32 sSubSec, sBallFrames;

static u32 Sum(const PortStats *s)
{
    const u32 *p = (const u32 *)s;
    u32 h = 2166136261u;
    for (unsigned i = 0; i < offsetof(PortStats, check) / 4; i++) h = (h ^ p[i]) * 16777619u;
    return h;
}

void PortStatsLoad(void)
{
    PortStats s;
    memset(&gStats, 0, sizeof gStats);
    memset(gStats.recent, 0xFF, sizeof gStats.recent);
    gStats.magic = MAGIC;
    if (PlatFileRead("stats.dat", &s, sizeof s) == (int)sizeof s && s.magic == MAGIC && s.check == Sum(&s)) gStats = s;
}

static void Write(int now)
{
    if (!sDirty) return;
    gStats.check = Sum(&gStats);
    if (now ? PlatFileWrite("stats.dat", &gStats, sizeof gStats) > 0 : PortFileBg("stats.dat", &gStats, sizeof gStats, NULL)) {
        sDirty = 0;
        sSavedAt = gPortFrame;
    }
}
void PortStatsFlushNow(void) { Write(1); }

void PortStatsNewGame(int field)
{
    if (field < 2) gStats.games[field]++;
    sBallFrames = 0;
    sDirty = 1;
}

static void Recent(int species)
{
    memmove(gStats.recent + 1, gStats.recent, sizeof gStats.recent - 1);
    gStats.recent[0] = (u8)species;
}

static void BallOver(void) { gStats.balls++; sBallFrames = 0; sDirty = 1; }

// Once per frame of the game (not while the settings panel is open).
void PortStatsTick(void)
{
    static int lives, catches, evos, ending, field, known, wasOn;
    int v[PORT_LIVE_N];
    PortGameLive(v);
    if (v[PORT_LIVE_STATE] != 2) {                       // not on a table at all
        if (wasOn && sDirty) sSavedAt = gPortFrame - 100000;
        known = wasOn = 0;
        if (sDirty && gPortFrame - sSavedAt > 3600) Write(0);
        return;
    }
    if (!v[PORT_LIVE_ON]) return;                        // changing over between a table and a bonus stage
    wasOn = 1;
    if (known) {
        if (v[PORT_LIVE_FIELD] >= 2 && field < 2) { gStats.bonusStages++; sDirty = 1; }
        if (v[PORT_LIVE_LIVES] < lives || (v[PORT_LIVE_ENDING] && !ending)) BallOver();
        if (v[PORT_LIVE_CATCHES] > catches) {
            if (v[PORT_LIVE_MODE] == 5) gStats.hatches++; else gStats.catches++;
            Recent(v[PORT_LIVE_SPECIES]);
            sDirty = 1;
        }
        if (v[PORT_LIVE_EVOS] > evos) { gStats.evolutions += (u32)(v[PORT_LIVE_EVOS] - evos); Recent(v[PORT_LIVE_SPECIES]); sDirty = 1; }
    }
    known = 1;
    lives = v[PORT_LIVE_LIVES]; catches = v[PORT_LIVE_CATCHES]; evos = v[PORT_LIVE_EVOS];
    ending = v[PORT_LIVE_ENDING]; field = v[PORT_LIVE_FIELD];
    if (!v[PORT_LIVE_HELD]) {
        if (++sBallFrames / 60 > gStats.longestBall) gStats.longestBall = sBallFrames / 60;
        if (++sSubSec >= 60) { sSubSec = 0; gStats.seconds[gPortLastMain ? 1 : 0]++; sDirty = 1; }
    }
    if (sDirty && gPortFrame - sSavedAt > 7200) Write(0);
}
