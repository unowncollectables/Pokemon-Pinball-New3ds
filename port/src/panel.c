// The settings panel: X opens it on the bottom screen (from a menu, or on a table once the game is paused), and the game
// stands still behind it. Works with the buttons and by touch.
#include <stdio.h>
#include <string.h>
#include "port.h"
#include "ui.h"

#define BW 320
#define TAB_Y 10
#define TAB_H 18
#define LIST_Y 38
#define ROW_H 21
#define HINT_Y 212

enum { TAB_PLAY, TAB_KEYS, TAB_SCREEN, TAB_STATS, TAB_DEX, TAB_EXTRAS, TAB_SAVES, TAB_N };
static const char *const sTabName[TAB_N] = { "PLAY", "KEYS", "SCREEN", "STATS", "DEX", "EXTRAS", "SAVES" };
static const u8 sTabW[TAB_N] = { 38, 38, 48, 44, 34, 50, 44 };

static int sOpen, sTab, sSel, sDraw, sAsk = -1;    // sAsk: the row that waits for a second A
static int sOnTable;                               // opened on a paused table (or bonus stage)
static int sTitle;                                 // opened on the title screen
static u32 sRepeat;

static int sDexN, sDexTop, sDexFilter, sDexRows;
static u8 sDexList[256];

static struct { int there, ok; struct PortSaveInfo info; } sBak[PORT_BACKUPS];

int PanelActive(void) { return sOpen; }

// ---- the rows of the settings pages ------------------------------------------------------------------------------
typedef struct {
    const char *name;
    int *value, n;                     // a setting with n values, or NULL for something to do
    const char *const *values;
    const char *hint;
    int act;
} Row;
enum { ACT_NONE, ACT_RESUME, ACT_RESTART, ACT_TITLE, ACT_BONUS, ACT_EXTRA0, ACT_EXTRA3 = ACT_EXTRA0 + 3, ACT_GPU, ACT_SEAM, ACT_VIEW, ACT_MENUS,
       ACT_LOAD };

static const char *const sOffOn[] = { "OFF", "ON" };
static const char *const sIntro[] = { "PLAY IT", "SKIP IT" };
static const char *const sControls[] = { "NEW 3DS", "ORIGINAL" };
static const char *const sCircle[] = { "NUDGE", "D-PAD" };
static const char *const sTouch[] = { "OFF", "FLIPPERS" };
static const char *const sView[] = { "WHOLE TABLE", "FOLLOW BALL" };
static const char *const sSharp[] = { "LARGE 1.5X", "SHARP 1:1" };
static const char *const sDepth[] = { "SOFT", "NORMAL", "STRONG" };
static const char *const sBattery[] = { "NEVER", "WHEN LOW", "ALWAYS" };

static Row sRow[8];
static int sRows;

static void Add(const char *name, int *value, int n, const char *const *values, int act, const char *hint)
{
    sRow[sRows++] = (Row){ name, value, n, values, hint, act };
}

static void BuildRows(void)
{
    sRows = 0;
    switch (sTab) {
    case TAB_PLAY:
        Add(sOnTable ? "BACK TO THE TABLE" : "BACK TO THE GAME", NULL, 0, NULL, ACT_RESUME, sOnTable ? "THE TABLE STAYS PAUSED. START PLAYS ON" : "B AND X DO THE SAME");
        if (sOnTable) {
            Add("START THIS TABLE AGAIN", NULL, 0, NULL, ACT_RESTART, "A NEW GAME, WITHOUT THE MENUS");
            Add("QUIT TO THE TITLE", NULL, 0, NULL, ACT_TITLE, "TO KEEP THIS GAME, USE THE PAUSE MENU'S SAVE");
        }
        Add("INTRO AT START-UP", &gPortSkipIntro, 2, sIntro, 0, "SKIP IT GOES STRAIGHT TO THE TITLE SCREEN");
        break;
    case TAB_KEYS:
        Add("CONTROLS", &gCfg.controls, 2, sControls, 0, gCfg.controls ? "THE GBA'S BUTTONS, SET IN THE GAME'S OPTIONS" : "L ZL AND R ZR ARE THE FLIPPERS");
        Add("CIRCLE PAD", &gCfg.circle, 2, sCircle, 0, gCfg.controls ? "ONLY FOR THE NEW 3DS CONTROLS" : gCfg.circle ? "THE SAME AS THE D-PAD" : "LEFT, RIGHT AND UP PUSH THE TABLE");
        Add("TOUCH SCREEN", &gCfg.touch, 2, sTouch, 0, "LEFT AND RIGHT SIDE FLIP, HOLD AND LET GO LAUNCHES");
        break;
    case TAB_SCREEN:
        Add("TABLE VIEW", &gPortView, 2, sView, ACT_VIEW, "Y SWITCHES IT AT ANY TIME");
        Add("GAP BETWEEN SCREENS", &gPortSeam, 25, NULL, ACT_SEAM, "FOLLOW VIEW: TABLE ROWS HIDDEN BY THE HINGE");
        Add("MENUS", &gPortMenuSharp, 2, sSharp, ACT_MENUS, "SIZE OF THE GAME'S MENUS");
        Add("3D EFFECT", &gCfg.depth, 3, sDepth, 0, "HOW DEEP THE 3D SLIDER GOES");
        Add("BATTERY SIGN", &gCfg.battery, 3, sBattery, 0, "TOP RIGHT, BLINKS RED WHEN ALMOST EMPTY");
        Add("FRAME RATE", &gCfg.fps, 2, sOffOn, 0, "FRAMES PER SECOND, TOP LEFT");
        Add("DRAWN BY", NULL, 0, NULL, ACT_GPU, gPortGpuMode == gPortGpuStarted ? "THE GPU IS THE BEST CHOICE" : "CHANGES AT THE NEXT START");
        break;
    case TAB_EXTRAS: {
        static const char *const what[4] = { "SPECIAL GUESTS", "MORE ENCOUNTERS", "DX MODE", "RUIN AREA" };
        static const char *const hint[4] = {
            "A RARE VISITOR SHOWS UP IN THE NEXT GAME", "RARE ONES SHOW UP MORE OFTEN",
            "9 BALLS, 99 COINS, MASTER BALL. SCORE NOT KEPT", "START IN THE RUINS. SCORE NOT KEPT",
        };
        for (int i = 0; i < 4; i++) Add(what[i], NULL, 0, NULL, ACT_EXTRA0 + i, hint[i]);
        Add("PLAY A BONUS STAGE", NULL, 0, NULL, ACT_BONUS, sTitle ? "PICK ONE OF THE SIX STAGES" : "FROM THE TITLE SCREEN ONLY");
        break;
    }
    case TAB_SAVES:
        for (int i = 0; i < PORT_BACKUPS; i++) Add("", NULL, 0, NULL, ACT_LOAD, sTitle ? "TODAY'S SAVE THEN BECOMES NUMBER 1" : "LOADING WORKS ON THE TITLE SCREEN ONLY");
        break;
    }
    if (sSel >= sRows) sSel = sRows ? sRows - 1 : 0;
}

static const char *GpuName(int m) { return m == '0' ? "CPU" : m == '3' ? "GPU FULL (TEST)" : m == '2' ? "GPU COMPARE" : "GPU"; }

static void RowValue(const Row *r, char *out)
{
    out[0] = 0;
    if (r->act == ACT_SEAM) sprintf(out, "%d", *r->value);
    else if (r->value) strcpy(out, r->values[*r->value]);
    else if (r->act == ACT_GPU) strcpy(out, GpuName(gPortGpuMode));
    else if (r->act >= ACT_EXTRA0 && r->act <= ACT_EXTRA3) strcpy(out, sOffOn[(gPortExtras >> (r->act - ACT_EXTRA0)) & 1]);
}

// ---- drawing -------------------------------------------------------------------------------------------------------
static u16 *sImg;
static u16 White, Soft, Key, Red, Blue, Dim;

static void Fill(int x0, int y0, int x1, int y1, u16 c)
{
    for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) sImg[y * BW + x] = c;
}

static void T(int x, int y, const char *s, u16 c) { UiText(sImg, BW, x, y, s, 1, c); }
static void TR(int x, int y, const char *s, u16 c) { UiText(sImg, BW, x - UiTextWidth(s, 1), y, s, 1, c); }
static void TC(int y, const char *s, u16 c) { UiText(sImg, BW, (BW - UiTextWidth(s, 1)) / 2, y, s, 1, c); }

static int TabX(int t) { int x = 12; for (int i = 0; i < t; i++) x += sTabW[i]; return x; }

static void DrawTabs(void)
{
    for (int i = 0; i < TAB_N; i++) {
        int x = TabX(i), w = sTabW[i] - 2, on = i == sTab;
        Fill(x, TAB_Y, x + w, TAB_Y + TAB_H, on ? UiRgb(64, 84, 156) : UiRgb(22, 30, 66));
        Fill(x, TAB_Y, x + w, TAB_Y + (on ? 2 : 1), on ? Key : UiRgb(70, 90, 150));
        T(x + (w - UiTextWidth(sTabName[i], 1)) / 2, TAB_Y + 6, sTabName[i], on ? White : Soft);
    }
    Fill(12, TAB_Y + TAB_H, BW - 12, TAB_Y + TAB_H + 1, Red);
    Fill(12, TAB_Y + TAB_H + 2, BW - 12, TAB_Y + TAB_H + 3, Blue);
}

static void RowBox(int y, int h, int on)
{
    Fill(14, y, BW - 14, y + h, on ? UiRgb(48, 66, 128) : UiRgb(20, 28, 62));
    if (on) { Fill(14, y, 17, y + h, Key); Fill(14, y, BW - 14, y + 1, UiRgb(96, 120, 200)); }
}

static void Score(char *out, unsigned hi, unsigned lo) { UiScore(out, hi, lo); }

static void DrawRows(void)
{
    char v[64];
    for (int i = 0; i < sRows; i++) {
        int y = LIST_Y + i * ROW_H, on = i == sSel;
        RowBox(y, ROW_H - 2, on);
        if (sTab == TAB_SAVES) {
            char n[4] = { (char)('1' + i), 0 };
            T(24, y + 6, n, Key);
            if (!sBak[i].there) { T(40, y + 6, "EMPTY", Dim); continue; }
            if (!sBak[i].ok) { T(40, y + 6, "DAMAGED", Red); continue; }
            sprintf(v, "%d CAUGHT", sBak[i].info.caught);
            T(40, y + 6, v, White);
            unsigned hi = sBak[i].info.hi[0], lo = sBak[i].info.lo[0];
            int f = sBak[i].info.hi[1] > hi || (sBak[i].info.hi[1] == hi && sBak[i].info.lo[1] > lo);
            Score(v, sBak[i].info.hi[f], sBak[i].info.lo[f]);
            UiGem(sImg, BW, 124, y + 9, f);
            T(134, y + 6, v, White);
            if (sAsk == i) TR(BW - 22, y + 6, "A AGAIN: LOAD", Key);
            else if (sBak[i].info.game) TR(BW - 22, y + 6, "GAME INSIDE", Soft);
            continue;
        }
        const Row *r = &sRow[i];
        const int off = r->act == ACT_BONUS && !sTitle;
        T(24, y + 6, r->name, off ? Dim : White);
        if (sAsk == i) { TR(BW - 22, y + 6, "SURE? A AGAIN", Key); continue; }
        RowValue(r, v);
        if (!v[0]) continue;
        TR(BW - 34, y + 6, v, on ? Key : Soft);
        if (on) { int x = BW - 34 - UiTextWidth(v, 1); T(x - 10, y + 6, "<", White); T(BW - 28, y + 6, ">", White); }
    }
    if (sTab == TAB_SAVES) TC(150, "THE LAST FIVE SESSIONS THAT CHANGED YOUR SAVE", Soft);
    if (sTab == TAB_EXTRAS) TC(156, "THE GAME'S E-READER CARDS. FOR NEW GAMES", Soft);
    if (sRows) TC(HINT_Y, sRow[sSel].hint, Soft);
}

static void Time(char *out, unsigned s)
{
    if (s >= 3600) sprintf(out, "%u H %u MIN", s / 3600, s / 60 % 60);
    else if (s >= 60) sprintf(out, "%u MIN %u S", s / 60, s % 60);
    else sprintf(out, "%u S", s);
}

static void Up(char *s) { for (; *s; s++) if (*s >= 'a' && *s <= 'z') *s -= 32; }

static void DrawStatsPage(void)
{
    char b[64];
    static const char *const left[] = { "GAMES", "TIME IN PLAY" };
    UiGem(sImg, BW, 176, LIST_Y + 7, 0); T(186, LIST_Y + 4, "RUBY", UiRgb(255, 150, 130));
    UiGem(sImg, BW, 246, LIST_Y + 7, 1); T(256, LIST_Y + 4, "SAPPHIRE", UiRgb(130, 190, 255));
    for (int i = 0; i < 2; i++) {
        int y = LIST_Y + 18 + i * 14;
        T(24, y, left[i], White);
        for (int f = 0; f < 2; f++) {
            if (i) { unsigned s = gStats.seconds[f]; sprintf(b, "%u:%02u H", s / 3600, s / 60 % 60); }
            else UiNumber(b, gStats.games[f]);
            T(f ? 246 : 176, y, b, Key);
        }
    }
    Fill(24, LIST_Y + 47, BW - 24, LIST_Y + 48, UiRgb(70, 90, 150));
    const struct { const char *n; unsigned v; int t; } r[] = {
        { "BALLS PLAYED", gStats.balls, 0 }, { "LONGEST BALL", gStats.longestBall, 1 }, { "CAUGHT", gStats.catches, 0 },
        { "HATCHED", gStats.hatches, 0 }, { "EVOLVED", gStats.evolutions, 0 }, { "BONUS STAGES", gStats.bonusStages, 0 },
    };
    for (int i = 0; i < 6; i++) {
        int y = LIST_Y + 54 + i * 13;
        T(24, y, r[i].n, White);
        if (r[i].t) Time(b, r[i].v); else UiNumber(b, r[i].v);
        T(176, y, b, Key);
    }
    Fill(24, LIST_Y + 134, BW - 24, LIST_Y + 135, UiRgb(70, 90, 150));
    T(24, LIST_Y + 140, "LATEST", Soft);
    int n = 0;
    for (int i = 0; i < 6; i++) {
        if (gStats.recent[i] == 255) continue;
        char name[16];
        PortDexName(gStats.recent[i], name);
        Up(name);
        T(76 + n % 3 * 76, LIST_Y + 140 + n / 3 * 12, name, White);
        n++;
    }
    if (!n) T(76, LIST_Y + 140, "NOTHING YET", Dim);
    TC(HINT_Y, "COUNTED BY THIS PORT SINCE BUILD 38", Soft);
}

static const char *const sFilter[3] = { "ALL", "STILL TO CATCH", "CAUGHT" };
#define DEX_ROWS 10
#define DEX_H 12

static void DexBuild(void)
{
    struct PortDex d;
    int total = PortDexCount();
    sDexN = 0;
    for (int i = 0; i < total; i++) {
        PortDexEntry(i, &d);
        if ((sDexFilter == 1 && d.state == 2) || (sDexFilter == 2 && d.state != 2)) continue;
        sDexList[sDexN++] = (u8)i;
    }
    if (sSel >= sDexN) sSel = sDexN ? sDexN - 1 : 0;
    sDexRows = total;
}

static void Where(char *out, const struct PortDex *d, int f)
{
    static const char *const area[14] = { "FOREST", "FOREST", "PLAINS", "PLAINS", "OCEAN", "OCEAN", "CAVE", "CAVE",
                                          "SAFARI ZONE", "VOLCANO", "LAKE", "WILDERNESS", "RUINS", "RUINS" };
    static const u16 on[2] = { 0x1355, 0x2CAA };         // the areas of each table
    out[0] = 0;
    for (int a = 0; a < 14; a++)
        if ((d->areas & on[f]) >> a & 1) { if (out[0]) strcat(out, ", "); strcat(out, area[a]); }
    if (d->eggs >> f & 1) { if (out[0]) strcat(out, ", "); strcat(out, "EGG"); }
    if (!out[0]) strcpy(out, "-");
}

static void DrawDexPage(void)
{
    struct PortDex d;
    char b[96], name[16];
    unsigned rec[PORT_REC_N];
    PortGameRecords(rec);
    T(16, LIST_Y - 1, "SHOWING:", Soft);
    T(70, LIST_Y - 1, sFilter[sDexFilter], Key);
    sprintf(b, "%u OF %u CAUGHT", rec[PORT_REC_CAUGHT], rec[PORT_REC_DEXTOTAL]);
    TR(BW - 16, LIST_Y - 1, b, White);
    if (sSel < sDexTop) sDexTop = sSel;
    if (sSel >= sDexTop + DEX_ROWS) sDexTop = sSel - DEX_ROWS + 1;
    if (sDexTop > sDexN - DEX_ROWS) sDexTop = sDexN > DEX_ROWS ? sDexN - DEX_ROWS : 0;
    const int y0 = LIST_Y + 10;
    for (int i = 0; i < DEX_ROWS; i++) {
        int k = sDexTop + i, y = y0 + i * DEX_H, on = k == sSel;
        Fill(14, y, BW - 22, y + DEX_H - 1, on ? UiRgb(48, 66, 128) : UiRgb(20, 28, 62));
        if (k >= sDexN) continue;
        if (on) Fill(14, y, 17, y + DEX_H - 1, Key);
        PortDexEntry(sDexList[k], &d);
        sprintf(b, "%03d", sDexList[k] + 1);
        T(24, y + 2, b, Soft);
        strcpy(name, d.name); Up(name);
        T(54, y + 2, d.state ? name : "- - - - -", d.state == 2 ? White : d.state ? Soft : Dim);
        T(140, y + 2, d.state == 2 ? "CAUGHT" : d.state ? "SEEN" : "NOT SEEN", d.state == 2 ? Key : Dim);
    }
    // the scroll bar
    int h = DEX_ROWS * DEX_H - 1;
    Fill(BW - 20, y0, BW - 16, y0 + h, UiRgb(20, 28, 62));
    if (sDexN > DEX_ROWS) {
        int bh = h * DEX_ROWS / sDexN, by = (h - bh) * sDexTop / (sDexN - DEX_ROWS);
        if (bh < 6) bh = 6;
        if (by > h - bh) by = h - bh;
        Fill(BW - 20, y0 + by, BW - 16, y0 + by + bh, Soft);
    }
    const int y1 = y0 + DEX_ROWS * DEX_H + 3;
    if (!sDexN) { TC(y0 + 50, sDexFilter == 1 ? "YOU HAVE THEM ALL" : "NOTHING YET", White); }
    else {
        PortDexEntry(sDexList[sSel], &d);
        for (int f = 0; f < 2; f++) {
            Where(b, &d, f);
            UiGem(sImg, BW, 20, y1 + 4 + f * 11, f);
            T(30, y1 + 1 + f * 11, b, White);
        }
        if (d.from >= 0) { PortDexName(d.from, name); Up(name); sprintf(b, "EVOLVES FROM %s", name); T(30, y1 + 23, b, White); }
        else if (!d.areas && !d.eggs) T(30, y1 + 23, "BONUS STAGE OR SPECIAL VISITOR", White);
    }
    TC(HINT_Y, "A: SHOW ALL, MISSING OR CAUGHT", Soft);
}

static void Draw(void)
{
    sImg = UiBottom();
    White = UiRgb(255, 255, 255); Soft = UiRgb(170, 190, 230); Key = UiRgb(255, 214, 120);
    Red = UiRgb(230, 70, 60); Blue = UiRgb(70, 130, 240); Dim = UiRgb(110, 122, 160);
    UiPanelBackdrop();
    DrawTabs();
    if (sTab == TAB_STATS) DrawStatsPage();
    else if (sTab == TAB_DEX) DrawDexPage();
    else DrawRows();
    T(12, 226, "L R: PAGE", Soft);
    T(78, 226, "B: CLOSE", Soft);
    LayoutPanelDirty();
}

// ---- doing things ----------------------------------------------------------------------------------------------------
static void Close(void)
{
    sOpen = 0;
    LayoutPanel(0);
    PortInputHold();
    PortUiSound(UI_SOUND_CLOSE);
}

static void LoadBackupList(void)
{
    static u8 img[0x8000];
    for (int i = 0; i < PORT_BACKUPS; i++) {
        sBak[i].there = PortSaveBackup(i + 1, img);
        sBak[i].ok = sBak[i].there && PortSaveCheck(img, &sBak[i].info);
    }
}

static void SetTab(int t)
{
    sTab = (t + TAB_N) % TAB_N;
    sSel = 0;
    sAsk = -1;
    sDexTop = 0;
    if (sTab == TAB_DEX) DexBuild();
    if (sTab == TAB_SAVES) LoadBackupList();
    PortUiSound(UI_SOUND_MOVE);
    sDraw = 1;
}

static void CycleGpu(int dir)
{
    static const char order[3] = { '0', '1', '3' };
    int i = gPortGpuMode == '0' ? 0 : gPortGpuMode == '3' ? 2 : 1;
    char next = order[(i + dir + 3) % 3];
    if (PlatFileWrite("gpu.cfg", &next, 1) != 1) { PlatLog("gpu: could not save renderer setting"); return; }
    gPortGpuMode = next;
}

static void Change(const Row *r, int dir)
{
    if (r->value) {
        int v = *r->value + dir;
        if (r->act == ACT_SEAM) { if (v < 0 || v >= r->n) return; }
        else v = (v + r->n) % r->n;
        *r->value = v;
    } else if (r->act == ACT_GPU) CycleGpu(dir);
    else if (r->act >= ACT_EXTRA0 && r->act <= ACT_EXTRA3) gPortExtras ^= 1 << (r->act - ACT_EXTRA0);
    else return;
    PortUiSound(UI_SOUND_SET);
    PortConfigChanged();
}

static int Sure(void)
{
    if (sAsk == sSel) return 1;
    sAsk = sSel;
    PortUiSound(UI_SOUND_MOVE);
    return 0;
}

static void Activate(void)
{
    if (!sRows) return;
    const Row *r = &sRow[sSel];
    switch (r->act) {
    case ACT_RESUME: Close(); return;
    case ACT_RESTART: if (Sure()) { gPortRequest = PORT_REQ_RESTART; Close(); } return;
    case ACT_TITLE: if (Sure()) { gPortRequest = PORT_REQ_TITLE; Close(); } return;
    case ACT_BONUS:
        if (!sTitle) { PortUiSound(UI_SOUND_NO); return; }
        gPortRequest = PORT_REQ_BONUS_SELECT;
        Close();
        return;
    case ACT_LOAD:
        if (!sTitle || !sBak[sSel].ok) { PortUiSound(UI_SOUND_NO); return; }
        if (!Sure()) return;
        if (PortSaveRestore(sSel + 1)) { gPortRequest = PORT_REQ_RELOAD; Close(); }
        else PortUiSound(UI_SOUND_NO);
        return;
    }
    Change(r, 1);
}

static void DexFilter(void)
{
    sDexFilter = (sDexFilter + 1) % 3;
    sSel = sDexTop = 0;
    DexBuild();
    PortUiSound(UI_SOUND_SET);
}

static void Move(int by)
{
    int n = sTab == TAB_DEX ? sDexN : sRows;
    if (!n) return;
    int s = sSel + by;
    if (sTab == TAB_DEX) { if (s < 0) s = 0; if (s >= n) s = n - 1; }
    else s = (s + n) % n;
    if (s != sSel) PortUiSound(UI_SOUND_MOVE);
    sSel = s;
    sAsk = -1;
}

static void Touch(int x, int y)
{
    if (y < LIST_Y - 6) {
        for (int i = 0; i < TAB_N; i++) if (x >= TabX(i) && x < TabX(i) + sTabW[i]) { if (i != sTab) SetTab(i); return; }
        return;
    }
    if (y >= 222 && x < 140) { if (x >= 72) Close(); return; }
    if (sTab == TAB_DEX) {
        int i = (y - LIST_Y - 10) / DEX_H;
        if (y < LIST_Y + 10) { DexFilter(); return; }
        if (i >= DEX_ROWS || sDexTop + i >= sDexN) return;
        if (x >= BW - 40) { Move(i < DEX_ROWS / 2 ? -DEX_ROWS : DEX_ROWS); return; }
        sSel = sDexTop + i;
        PortUiSound(UI_SOUND_MOVE);
        return;
    }
    int i = (y - LIST_Y) / ROW_H;
    if (i < 0 || i >= sRows) return;
    if (i != sSel) sAsk = -1;
    sSel = i;
    if (x < BW / 2 + 20 && sRow[i].act == ACT_SEAM) Change(&sRow[i], -1);     // the one setting with many values: left half down, right half up
    else Activate();
}

void PanelOpen(void)
{
    if (sOpen) return;
    sOnTable = PortGamePauseState() == 1;
    sTitle = PortOnTitle();
    sOpen = 1;
    sTab = TAB_PLAY;
    sSel = 0;
    sAsk = -1;
    LayoutPanel(1);
    PortUiSound(UI_SOUND_OPEN);
    PortStatsFlushNow();
    sDraw = 1;
    sRepeat = 0;
}

void PanelStep(const PortPad *p)
{
    if (!sOpen) return;
    const u32 dirs = PAD_UP | PAD_DOWN | PAD_LEFT | PAD_RIGHT | PAD_CUP | PAD_CDOWN | PAD_CLEFT | PAD_CRIGHT;
    u32 d = p->down;
    // held directions repeat, slowly at first
    if (p->held & dirs) { if (++sRepeat > 20 && sRepeat % 4 == 0) d |= p->held & dirs; }
    else sRepeat = 0;
    if (d) sDraw = 1;
    if (sTab != TAB_STATS && sTab != TAB_DEX) BuildRows();
    if (d & (PAD_B | PAD_X | PAD_START)) { Close(); return; }
    if (d & (PAD_L | PAD_ZL)) SetTab(sTab - 1);
    else if (d & (PAD_R | PAD_ZR)) SetTab(sTab + 1);
    else if (d & PAD_TOUCH) Touch(p->tx, p->ty);
    else if (d & (PAD_UP | PAD_CUP)) Move(-1);
    else if (d & (PAD_DOWN | PAD_CDOWN)) Move(1);
    else if (d & (PAD_LEFT | PAD_CLEFT | PAD_RIGHT | PAD_CRIGHT)) {
        int dir = d & (PAD_RIGHT | PAD_CRIGHT) ? 1 : -1;
        if (sTab == TAB_DEX) Move(dir * DEX_ROWS);
        else if (sRows) Change(&sRow[sSel], dir);
    } else if (d & PAD_A) {
        if (sTab == TAB_DEX) DexFilter();
        else Activate();
    }
    if (!sOpen || !sDraw) return;
    if (sTab == TAB_STATS || sTab == TAB_DEX) sRows = 0; else BuildRows();
    Draw();
    sDraw = 0;
}
