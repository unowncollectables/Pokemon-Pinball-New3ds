// Screen layouts for the tall table. Everything here draws into plain row-major
// RGB565 images of the two panels (top 400x240, bottom 320x240); the front end
// only has to rotate them onto the console. All art is generated in code.
#include <string.h>
#include "port.h"
#include "ui.h"

#define TW 400
#define BW 320
#define PH 240

static u16 sTop[TW * PH], sTopR[TW * PH], sBot[BW * PH];
int gPortSeam = 8;                     // output rows of the table hidden behind the gap between the two screens
int gPortView;                         // 0 = whole table 1:1 with side panels, 1 = zoomed and following the ball
int gPortField;                        // 0 Ruby, 1 Sapphire (set by the game each frame)
int gPortBallY = -1;                   // ball row on the tall board, -1 when unknown

static u16 sTopBg[TW * PH];            // the painted strips without text, so the numbers can be redrawn cheaply
static unsigned sScoreLo, sScoreHi; static int sLives, sCoins;
static unsigned sShown[20] = { 1, 1, 1, 1 };
void LayoutStats(unsigned lo, unsigned hi, int lives, int coins) { sScoreLo = lo; sScoreHi = hi; sLives = lives; sCoins = coins; }
static int sPaintedView = -1, sPaintedField = -1;
static int sMode = 1;                  // 1 = tall table, 0 = a 240x160 screen (menus, bonus stages)
static int sDirty;                     // frames for which the margins still have to be copied to the panels
static int sR0;                        // zoomed view: first board row shown, scaled by 16
static float sCam, sCamVel, sBallVel;  // camera position (board rows), its speed, and the ball's speed
static int sMoving;
static int sLastBall = -1, sSnap = 1;  // sSnap: jump to the target instead of gliding

static int sPanel;                     // the settings panel has the bottom screen (panel.c)
static int sForce;                     // paint everything again, without moving the camera

const u16 *LayoutTop(void) { return sTop; }
const u16 *LayoutBot(void) { return sBot; }
const u16 *LayoutTopR(void) { return sTopR; }
int LayoutMarginsDirty(void) { return sDirty > 0; }
void LayoutRepaint(void) { sDirty = 2; memcpy(sTopR, sTop, sizeof sTop); }
void LayoutMarginsDone(void) { if (sDirty > 0) sDirty--; }

// Column range [x0, x0+w) of each panel that the table covers in the current view.
void LayoutTableCols(int *topX0, int *topW, int *botX0, int *botW)
{
    if (!sMode) { *topX0 = 16; *topW = 368; *botX0 = 0; *botW = 0; }
    else if (gPortView) { *topX0 = 40; *topW = 320; *botX0 = 0; *botW = 320; }
    else           { *topX0 = 80; *topW = 240; *botX0 = 40; *botW = 240; }
}

// ---- tiny 5x7 letters for the wordmark and the panels ------------------
#define HEART '\x03'                   // the heart the game allows in high-score names
static const struct { char c; u8 r[7]; } sFont[] = {
    {'A', {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}}, {'B', {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E}},
    {'C', {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E}}, {'D', {0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E}},
    {'E', {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F}}, {'F', {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10}},
    {'G', {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F}}, {'H', {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}},
    {'I', {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}}, {'J', {0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C}},
    {'K', {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}}, {'L', {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F}},
    {'M', {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11}}, {'N', {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11}},
    {'O', {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}}, {'P', {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10}},
    {'Q', {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D}}, {'R', {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11}},
    {'S', {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E}}, {'T', {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}},
    {'U', {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}}, {'V', {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04}},
    {'W', {0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A}}, {'X', {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11}},
    {'Y', {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04}}, {'Z', {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F}},
    {'0', {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}}, {'1', {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E}},
    {'2', {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F}}, {'3', {0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E}},
    {'4', {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}}, {'5', {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E}},
    {'6', {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}}, {'7', {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}},
    {'8', {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}}, {'9', {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C}},
    {'-', {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00}}, {'/', {0x01, 0x01, 0x02, 0x04, 0x08, 0x10, 0x10}},
    {'+', {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00}}, {'?', {0x0E, 0x11, 0x01, 0x02, 0x04, 0x00, 0x04}},
    {'(', {0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02}}, {')', {0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08}},
    {'&', {0x0C, 0x12, 0x14, 0x08, 0x15, 0x12, 0x0D}}, {HEART, {0x00, 0x0A, 0x1F, 0x1F, 0x0E, 0x04, 0x00}},
    // narrow marks: one column wide; '.' and ',' take 2 columns so long scores fit the strips, the rest 4 (see Advance)
    {'.', {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10}}, {',', {0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x10}},
    {':', {0x00, 0x00, 0x08, 0x00, 0x00, 0x08, 0x00}}, {'!', {0x08, 0x08, 0x08, 0x08, 0x08, 0x00, 0x08}},
    {'<', {0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02}}, {'>', {0x08, 0x04, 0x02, 0x01, 0x02, 0x04, 0x08}},
    {'%', {0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03}},
    {'\'', {0x08, 0x08, 0x10, 0x00, 0x00, 0x00, 0x00}},
};

static inline u16 Rgb(int r, int g, int b) { return (u16)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)); }

static inline int Advance(char c) { return c == '.' || c == ',' ? 2 : c == ':' || c == '!' || c == '\'' ? 4 : 6; }

static int TextWidth(const char *s, int scale)
{
    int w = 0;
    for (; *s; s++) w += Advance(*s) * scale;
    return w > scale ? w - scale : w;      // no trailing gap
}

static const u8 *Glyph(char c)
{
    for (unsigned k = 0; k < sizeof sFont / sizeof sFont[0]; k++)
        if (sFont[k].c == c) return sFont[k].r;
    return NULL;
}

static inline int GlyphBit(const u8 *g, int r, int c) { return r >= 0 && r < 7 && c >= 0 && c < 5 && (g[r] & (0x10 >> c)); }

// Our own lettering, drawn the way a remaster would: at 2x and 3x the inside corners of diagonal strokes are
// filled in (the curves of S, 2, 3, the slopes of V, W, Z...) so letters read as smooth shapes rather than
// stacked blocks, and every letter casts a soft shadow (the panel underneath at half brightness, offset down
// and right) so it stands off the painted panels. The 1x letters keep their exact pixels and get the shadow only.
// The height of the images the text goes into: the top panel and the bottom one are both 240 rows.
static void TextG(u16 *img, int w, int x, int y, const char *s, int scale, u16 col, u16 col2)
{
    u8 m[7 * 3 + 2][6 * 3 + 2];                       // one letter's coverage, scale at most 3
    if (scale > 3) scale = 3;
    const int sh = scale >= 2 ? 2 : 1;                // shadow offset
    for (; *s; x += Advance(*s) * scale, s++) {
        const u8 *g = Glyph(*s);
        if (!g) continue;
        memset(m, 0, sizeof m);
        for (int r = 0; r < 7; r++)
            for (int c = 0; c < 5; c++) {
                if (GlyphBit(g, r, c)) {
                    for (int dy = 0; dy < scale; dy++)
                        for (int dx = 0; dx < scale; dx++) m[r * scale + dy][c * scale + dx] = 1;
                    continue;
                }
                if (scale < 2) continue;
                // an empty cell between two set neighbours that meet at a corner: fill that corner with a small triangle
                int up = GlyphBit(g, r - 1, c), dn = GlyphBit(g, r + 1, c), lf = GlyphBit(g, r, c - 1), rt = GlyphBit(g, r, c + 1);
                for (int dy = 0; dy < scale; dy++)
                    for (int dx = 0; dx < scale; dx++) {
                        int tl = dx + dy, tr = (scale - 1 - dx) + dy, bl = dx + (scale - 1 - dy), br = (scale - 1 - dx) + (scale - 1 - dy);
                        int lim = scale == 2 ? 0 : 1;
                        if ((up && lf && !dn && !rt && tl <= lim) || (up && rt && !dn && !lf && tr <= lim)
                            || (dn && lf && !up && !rt && bl <= lim) || (dn && rt && !up && !lf && br <= lim))
                            m[r * scale + dy][c * scale + dx] = 1;
                    }
            }
        const int gh = 7 * scale, gw = 5 * scale;
        // shadow first: the panel at half brightness where the letter (moved down and right) covers it but the letter does not
        for (int r = 0; r < gh; r++)
            for (int c = 0; c < gw; c++) {
                if (!m[r][c]) continue;
                int sy = y + r + sh, sx = x + c + sh;
                if (sy >= PH || sx >= w) continue;
                int rr = r + sh, cc = c + sh;
                if (rr < gh && cc < gw && m[rr][cc]) continue;
                u16 *p = &img[sy * w + sx];
                *p = (u16)((*p >> 1) & 0x7BEF);
            }
        for (int r = 0; r < gh; r++) {
            u16 rc = col;
            if (col2 != col) {                        // a vertical blend from col at the top to col2 at the bottom
                int t = gh > 1 ? r * 32 / (gh - 1) : 0;
                int r5 = ((col >> 11) * (32 - t) + (col2 >> 11) * t) >> 5;
                int g6 = (((col >> 5) & 63) * (32 - t) + ((col2 >> 5) & 63) * t) >> 5;
                int b5 = ((col & 31) * (32 - t) + (col2 & 31) * t) >> 5;
                rc = (u16)(r5 << 11 | g6 << 5 | b5);
            }
            for (int c = 0; c < gw; c++)
                if (m[r][c] && y + r < PH && x + c < w) img[(y + r) * w + x + c] = rc;
        }
    }
}

static void Text(u16 *img, int w, int x, int y, const char *s, int scale, u16 col) { TextG(img, w, x, y, s, scale, col, col); }

// A score as the game keeps it (high part counts hundreds of millions), with commas.
static void ScoreText(char *out, unsigned hi, unsigned lo)
{
    unsigned long long v = (unsigned long long)hi * 100000000ull + lo;
    char rev[32]; int n = 0, d = 0;
    do {
        if (d && d % 3 == 0) rev[n++] = ',';
        rev[n++] = (char)('0' + v % 10); v /= 10; d++;
    } while (v);
    for (int i = 0; i < n; i++) out[i] = rev[n - 1 - i];
    out[n] = 0;
}

// The four characters of a high-score name, from the game's own alphabet.
static void NameText(char *out, const unsigned *name)
{
    for (int i = 0; i < 4; i++) {
        unsigned c = name[i];
        out[i] = c < 26 ? (char)('A' + c) : c < 36 ? (char)('0' + c - 26) : c == 36 ? '.' : c == 37 ? ','
               : c == 38 ? HEART : c == 39 ? '!' : c == 40 ? '-' : ' ';
    }
    out[4] = 0;
}

static void Number(char *out, unsigned v)
{
    char rev[12]; int n = 0;
    do { rev[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    for (int i = 0; i < n; i++) out[i] = rev[n - 1 - i];
    out[n] = 0;
}

// One side strip, x0..x0+sw of an image w wide. inner = the column next to the table.
// Drawn like the side of an arcade table: dark cabinet panel, a chrome rail against the playfield,
// a neon tube in the table's colour and a column of lit bulbs.
// narrow: the slim margins of the following view, which keep their room for the readout (no glow, no bulbs).
static void Bulbs(u16 *img, int w, int x0, int sw, int inner, int field, int top);
static void Strip(u16 *img, int w, int x0, int sw, int inner, int field, int narrow, int top)
{
    const int ruby = field == 0;
    const int ar = ruby ? 255 : 90, ag = ruby ? 70 : 170, ab = ruby ? 60 : 255;     // accent
    for (int y = 0; y < PH; y++) {
        int t = y * 255 / (PH - 1);
        int r = ruby ? 46 - t * 22 / 255 : 8 + t * 4 / 255;
        int g = ruby ? 8 + t * 4 / 255   : 22 - t * 10 / 255;
        int b = ruby ? 14 + t * 8 / 255  : 56 - t * 24 / 255;
        for (int x = x0; x < x0 + sw; x++) {
            int d = inner ? (x0 + sw - 1 - x) : (x - x0);       // distance from the table edge
            int fo = inner ? (x - x0) : (x0 + sw - 1 - x);       // distance from the far (screen) edge
            int cr = r, cg = g, cb = b;
            int tex = ((x * 3 + y) % 8 == 0) ? 5 : 0;           // fine diagonal grain
            cr += tex; cg += tex; cb += tex;
            if (d < 2) { cr = 235; cg = 238; cb = 245; }                       // chrome rail: highlight,
            else if (d < 4) { cr = 150; cg = 156; cb = 170; }                  // body,
            else if (d < 6) { cr = 60; cg = 64; cb = 78; }                     // shadow
            else if (narrow ? (d >= 6 && d < 8) : (d >= 7 && d < 10)) {                // neon tube with a hot core
                int core = narrow ? d == 6 : d == 8;
                cr = core ? 255 : ar; cg = core ? 255 : ag; cb = core ? 255 : ab;
                if (core) { cr = (ar + 255 * 3) / 4; cg = (ag + 255 * 3) / 4; cb = (ab + 255 * 3) / 4; }
            } else if (!narrow && d >= 10 && d < 16) {                              // its glow on the panel
                int k = (16 - d) * 5;
                cr += ar * k / 255; cg += ag * k / 255; cb += ab * k / 255;
            }
            if (fo < 2) { cr = cr / 3; cg = cg / 3; cb = cb / 3; }              // dark edge against the bezel
            img[y * w + x] = Rgb(cr > 255 ? 255 : cr, cg > 255 ? 255 : cg, cb > 255 ? 255 : cb);
        }
    }
    if (!narrow) Bulbs(img, w, x0, sw, inner, field, top);
}

// The bulbs. In the whole-table view they chase: two lit bulbs climb each column, one step every BULB_STEP frames,
// and all of them blink together for a second when a ball is lost or won (see AnimateBulbs). The game's big moments
// get shows of their own: a catch sends gold light running down both screens, an evolution runs a rainbow through every
// bulb, and coming back from a bonus stage the two sides blink in turn.
#define BULB_STEP 10
#define BULBS_TOP 13                     // bulbs in a top column (the first ones are left out under the wordmark)
enum { FX_NONE, FX_CATCH, FX_EVO, FX_BONUS };
static int sBulbPhase, sBulbFlash, sFx, sFxStep;
static void BulbLook(int k, int inner, int *lit, int *ar, int *ag, int *ab)
{
    static const u8 rainbow[6][3] = { {255, 60, 60}, {255, 150, 40}, {255, 230, 60}, {80, 230, 90}, {70, 150, 255}, {190, 90, 255} };
    switch (sFx) {
    case FX_CATCH:                       // gold, running down: k counts down both screens
        *lit = ((k - sFxStep) % 6 + 6) % 6 < 2;
        *ar = 255; *ag = 200; *ab = 70;
        return;
    case FX_EVO: {                       // every bulb lit, the colours of the rainbow flowing down
        const u8 *c = rainbow[((k - sFxStep) % 6 + 6) % 6];
        *lit = 1; *ar = c[0]; *ag = c[1]; *ab = c[2];
        return;
    }
    case FX_BONUS:                       // the sides take turns, white
        *lit = (sFxStep & 1) == inner;
        *ar = *ag = *ab = 235;
        return;
    }
    *lit = sBulbFlash ? sBulbFlash & 1 : ((k + sBulbPhase) & 3) < 2;
}

static void Bulbs(u16 *img, int w, int x0, int sw, int inner, int field, int top)
{
    const int ruby = field == 0;
    int bd = sw - 8;                     // against the screen edge, clear of the readout
    int bx = inner ? x0 + sw - 1 - bd : x0 + bd;
    for (int cy = 14, k = 0; cy < PH - 8; cy += 18, k++) {
        if (top && cy < 50) continue;    // the top screen's wordmark sits there
        int lit, ar = ruby ? 255 : 90, ag = ruby ? 70 : 170, ab = ruby ? 60 : 255;
        BulbLook(top ? k : k + BULBS_TOP, inner, &lit, &ar, &ag, &ab);
        for (int dy = -4; dy <= 4; dy++)
            for (int dx = -4; dx <= 4; dx++) {
                int q = dx * dx + dy * dy;
                if (q > 17) continue;
                int x = bx + dx, y = cy + dy;
                if (x < x0 || x >= x0 + sw) continue;
                int cr, cg, cb;
                if (q > 11) { cr = 24; cg = 24; cb = 30; }                      // socket ring
                else {
                    int hl = (dx <= 0 && dy <= 0) ? 70 : 0;                     // glint, top left
                    cr = (lit ? ar : ar / 3) + hl; cg = (lit ? ag : ag / 3) + hl; cb = (lit ? ab : ab / 3) + hl;
                    if (lit && q < 4) { cr = 255; cg = (ag + 255) / 2 + 40; cb = (ab + 255) / 2 + 40; }
                }
                img[y * w + x] = Rgb(cr > 255 ? 255 : cr, cg > 255 ? 255 : cg, cb > 255 ? 255 : cb);
            }
    }
}

// A recessed display window for the following view's readout: a dark glass panel tinted with the table's colour,
// shaded on its top and left edges and lit on the bottom and right ones, as if set into the cabinet side.
static void Window(u16 *img, int w, int x0, int y0, int ww, int wh, int field)
{
    for (int y = y0; y < y0 + wh; y++)
        for (int x = x0; x < x0 + ww; x++) {
            int ex = x - x0, ey = y - y0;
            u16 c;
            if (ey == 0 || ex == 0) c = Rgb(6, 6, 10);                                  // shaded edge
            else if (ey == wh - 1 || ex == ww - 1) c = Rgb(120, 126, 140);              // lit edge
            else {
                int glow = ey < 4 ? (4 - ey) * 3 : 0;                                   // a little reflection at the top
                c = field == 0 ? Rgb(20 + glow, 6 + glow, 10 + glow) : Rgb(6 + glow, 12 + glow, 30 + glow);
            }
            img[y * w + x] = c;
        }
}

#define DMD_X 14                       // the whole-table view's score display (frame included), in the left top strip
#define DMD_Y 67
static void DmdScore(u16 *img, int w, int x0, int y0, int cols, int rows, unsigned hi, unsigned lo, int perGroup);
static void Paint(void)
{
    int tx, tw, bx, bw;
    LayoutTableCols(&tx, &tw, &bx, &bw);
    // left and right strips on both panels
    Strip(sTop, TW, 0, tx, 1, gPortField, gPortView, 1);
    Strip(sTop, TW, tx + tw, TW - tx - tw, 0, gPortField, gPortView, 1);
    if (bx && !sPanel) {               // the whole-table view's bottom strips get the full trim too: glow and bulbs
        Strip(sBot, BW, 0, bx, 1, gPortField, 0, 0);
        Strip(sBot, BW, bx + bw, BW - bx - bw, 0, gPortField, 0, 0);
    }
    if (!gPortView) Window(sTop, TW, DMD_X, DMD_Y, 53, 29, gPortField);   // the whole-table view's score display
    if (gPortView) {                   // the following view's readout sits in display windows: balls and coins left, the score right
        Window(sTop, TW, 2, 59, tx - 10, 28, gPortField);
        Window(sTop, TW, 2, 105, tx - 10, 28, gPortField);
        Window(sTop, TW, TW - tx + 8, 59, tx - 10, 48, gPortField);
    }
    // wordmark on the wide top strips, as large as fits
    const char *name = gPortField == 0 ? "RUBY" : "SAPPHIRE";
    int len = (int)strlen(name), sw = tx;
    int sc = (sw - 12) / (len * 6);
    if (sc < 1) sc = 1;
    if (sc > 3) sc = 3;
    if (sw < len * 6 + 4) goto done;
    int x = (sw - len * 6 * sc + sc) / 2;
    u16 col = gPortField == 0 ? Rgb(255, 214, 190) : Rgb(205, 232, 255);
    Text(sTop, TW, x, 20, name, sc, col);
    Text(sTop, TW, tx + tw + x, 20, name, sc, col);
done:
    memcpy(sTopBg, sTop, sizeof sTop);
    sShown[0] = ~0u;                   // numbers must be drawn again
}

// Number panel on the left top strip (1:1 view only): score, balls and coins, drawn in code.
// label small, value as large as fits in sw - pad (at most 3x)
static void StatTextFit(const char *label, const char *val, int y, int sw, int field, int x0, int pad)
{
    u16 lc = field == 0 ? Rgb(255, 190, 160) : Rgb(170, 215, 255), vc = Rgb(255, 255, 255);
    u16 vc2 = field == 0 ? Rgb(255, 196, 176) : Rgb(176, 220, 255);    // the numbers fade from white into the table's tint
    int vs = 3;
    while (vs > 1 && TextWidth(val, vs) > sw - pad) vs--;
    Text(sTop, TW, x0 + (sw - TextWidth(label, 1)) / 2, y, label, 1, lc);
    TextG(sTop, TW, x0 + (sw - TextWidth(val, vs)) / 2, y + 12, val, vs, vc, vs > 1 ? vc2 : vc);
}

// A progress bar: a dark trough with a chrome edge, filled to `part` of `whole` in col and to `ghost` of it in a dim col.
static void Bar(u16 *img, int w, int x0, int y0, int bw, int bh, unsigned part, unsigned ghost, unsigned whole, u16 col)
{
    if (!whole) whole = 1;
    if (part > whole) part = whole;
    if (ghost > whole) ghost = whole;
    int fill = (int)((unsigned long long)part * (unsigned)(bw - 2) / whole), gfill = (int)((unsigned long long)ghost * (unsigned)(bw - 2) / whole);
    if (part && !fill) fill = 1;
    if (ghost && !gfill) gfill = 1;
    const u16 dim = (u16)((col >> 2) & 0x39E7), edge = Rgb(150, 156, 170), trough = Rgb(14, 14, 22);
    for (int y = y0; y < y0 + bh; y++)
        for (int x = x0; x < x0 + bw; x++) {
            int ix = x - x0 - 1, iy = y - y0;
            u16 c = edge;
            if (iy > 0 && iy < bh - 1 && ix >= 0 && ix < bw - 2) {
                c = ix < fill ? col : ix < gfill ? dim : trough;
                if (iy == 1 && ix < fill) c = (u16)(((c & 0xF7DE) >> 1) + (0xF7DE >> 1));   // a light line along the top of the fill
            }
            img[y * w + x] = c;
        }
}

// A small cut gem in the table's colour (ruby red or sapphire blue): a diamond with lit and shaded facets and a glint.
static void Gem(u16 *img, int w, int cx, int cy, int field)
{
    const int ar = field == 0 ? 235 : 70, ag = field == 0 ? 50 : 130, ab = field == 0 ? 60 : 250;
    for (int dy = -4; dy <= 4; dy++)
        for (int dx = -4; dx <= 4; dx++) {
            int a = (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy);
            if (a > 4) continue;
            int k = a == 4 ? 45 : dy < 0 ? (dx <= 0 ? 150 : 115) : (dx <= 0 ? 85 : 60);    // facet brightness, percent
            int r = ar * k / 100, g = ag * k / 100, b = ab * k / 100;
            if (dx == -1 && dy == -2) r = g = b = 255;
            img[(cy + dy) * w + cx + dx] = Rgb(r > 255 ? 255 : r, g > 255 ? 255 : g, b > 255 ? 255 : b);
        }
}

// ---- the apron: our own art in the empty band under the table --------------------------------------------------------
// The table's art ends at row 447; below it the game shows only its backdrop colour (a flat gray or white band). There
// sits a cabinet apron, as on a real machine: the drain lane runs on into a dark outhole between the two lane rails, and
// the rest is a dark plate in the table's colour, with a chrome lip along the top and an inset plaque on each side with
// the table's name and PINBALL. The picture is the backdrop of those rows: sprites still draw over it, and the game's
// fades darken it with everything else. The table above row 448 is not touched.
static u16 sApron[2][GBA_W * APRON_H];
static int sApronMade[2];

static void Plaque(u16 *a, int x0, int x1, int field)
{
    const int ruby = field == 0;
    for (int y = 7; y < 27; y++)
        for (int x = x0; x < x1; x++) {
            u16 c;
            if (y == 7 || x == x0) c = Rgb(12, 10, 16);                                  // shaded edge (set into the plate)
            else if (y == 26 || x == x1 - 1) c = Rgb(130, 136, 150);                     // lit edge
            else {
                int t = (y - 8) * 255 / 17;
                c = ruby ? Rgb(64 - t * 20 / 255, 14, 24 - t * 6 / 255) : Rgb(12, 30 - t * 8 / 255, 80 - t * 24 / 255);
            }
            a[y * GBA_W + x] = c;
        }
    // a chrome screw in each corner
    const int sx[2] = { x0 + 3, x1 - 4 }, sy[2] = { 10, 23 };
    for (int i = 0; i < 4; i++) {
        int x = sx[i & 1], y = sy[i >> 1];
        a[y * GBA_W + x] = Rgb(235, 238, 245); a[y * GBA_W + x + 1] = Rgb(150, 156, 170);
        a[(y + 1) * GBA_W + x] = Rgb(150, 156, 170); a[(y + 1) * GBA_W + x + 1] = Rgb(60, 64, 78);
    }
}

static void MakeApron(u16 *a, int field)
{
    const int ruby = field == 0;
    // the lane and its rails where they leave the table (row 447): see the table art
    const int m0 = ruby ? 86 : 82, m1 = ruby ? 130 : 126;          // the lane, edges included
    const int r0 = ruby ? 81 : 77, r1 = ruby ? 132 : 128;          // first column of the left and the right rail (3 wide)
    for (int y = 0; y < APRON_H; y++) {
        int t = y * 255 / (APRON_H - 1);
        int pr = ruby ? 56 - t * 24 / 255 : 8 + t * 2 / 255;
        int pg = ruby ? 10 + t * 2 / 255 : 26 - t * 10 / 255;
        int pb = ruby ? 20 - t * 4 / 255 : 70 - t * 26 / 255;
        for (int x = 0; x < GBA_W; x++) {
            int r, g, b;
            if (x >= m0 && x < m1) {                                     // the outhole: the lane drops away into the dark
                int k = y < 8 ? (8 - y) * 32 : 0;                        // the lane's colour, fading over the first rows
                int edge = x < m0 + 2 || x >= m1 - 2;
                r = 10 + (255 - 10) * k / 256; g = 8 + (223 - 8) * k / 256; b = 12 + (173 - 12) * k / 256;
                if (edge) { r = r * 3 / 4; g = g * 3 / 4; b = b * 3 / 4; }
            } else if ((x >= r0 && x < r0 + 3) || (x >= r1 && x < r1 + 3)) {   // the rails run on as chrome posts
                int c = x == r0 || x == r1 ? 235 : x == r0 + 1 || x == r1 + 1 ? 190 : 120;
                if (y > 20) c = c * (APRON_H + 4 - y) / 15;
                r = c; g = c; b = c + 10;
            } else {
                r = pr; g = pg; b = pb;
                if (((x * 3 + y) % 8) == 0) { r += 5; g += 5; b += 5; }  // the same fine grain as the side panels
                if (y == 0) { r = 235; g = 238; b = 245; }               // chrome lip: highlight,
                else if (y == 1) { r = 150; g = 156; b = 170; }          // body,
                else if (y == 2) { r = 60; g = 64; b = 78; }             // shadow
            }
            a[y * GBA_W + x] = Rgb(r > 255 ? 255 : r, g > 255 ? 255 : g, b > 255 ? 255 : b);
        }
    }
    // the plaques: the table's name on the left one, PINBALL on the right one, each with a gem toward the outer side
    const int lx0 = 6, lx1 = r0 - 5, rx0 = r1 + 8, rx1 = GBA_W - 6;
    Plaque(a, lx0, lx1, field);
    Plaque(a, rx0, rx1, field);
    const char *name = ruby ? "RUBY" : "SAPPHIRE";
    const u16 tint = ruby ? Rgb(255, 214, 190) : Rgb(205, 232, 255), gold = Rgb(255, 214, 120);
    int lw = TextWidth(name, 1), rw = TextWidth("PINBALL", 1);
    int lt = lx0 + 14 + (lx1 - lx0 - 14 - lw) / 2, rt = rx0 + (rx1 - rx0 - 14 - rw) / 2;
    Gem(a, GBA_W, lx0 + 9, 16, field);
    Gem(a, GBA_W, rx1 - 10, 16, field);
    TextG(a, GBA_W, lt, 13, name, 1, tint, tint);
    TextG(a, GBA_W, rt, 13, "PINBALL", 1, gold, gold);
}

const u16 *LayoutApron(void)
{
    int f = gPortField ? 1 : 0;
    if (!sApronMade[f]) { MakeApron(sApron[f], f); sApronMade[f] = 1; }
    return sApron[f];
}

// ---- the score as an arcade dot-matrix display ----------------------------------------------------------------------
// Orange dots on a two-pixel grid, the unlit ones faintly visible, lit neighbours joined by a dimmer glow, like the plasma
// displays of real tables. Digits use a 3x5 dot font; a short score uses the 5x7 letters instead.
#define DMD_MAXC 32
#define DMD_MAXR 24
static const u8 sDigit35[10][5] = {
    {7, 5, 5, 5, 7}, {2, 6, 2, 2, 7}, {7, 1, 7, 4, 7}, {7, 1, 3, 1, 7}, {5, 5, 7, 1, 1},
    {7, 4, 7, 1, 7}, {7, 4, 7, 5, 7}, {7, 1, 2, 2, 2}, {7, 5, 7, 5, 7}, {7, 5, 7, 1, 7},
};

static int DmdWidth(const char *s, int big)
{
    int w = 0;
    for (; *s; s++) w += *s == ',' ? 2 : big ? 6 : 4;
    return w ? w - 1 : 0;
}

// Sets the dots of s with its top left dot at (x, y).
static void DmdText(u8 d[DMD_MAXR][DMD_MAXC], int x, int y, const char *s, int big)
{
    for (; *s; x += *s == ',' ? 2 : big ? 6 : 4, s++) {
        for (int r = 0; r < (big ? 7 : 5); r++)
            for (int c = 0; c < (big ? 5 : 3); c++) {
                int on;
                if (*s == ',') on = c == 0 && (big ? r >= 5 : r == 4);
                else if (big) on = GlyphBit(Glyph(*s), r, c);
                else on = *s >= '0' && *s <= '9' && (sDigit35[*s - '0'][r] & (4 >> c));
                int yy = y + r, xx = x + c;
                if (on && yy >= 0 && yy < DMD_MAXR && xx >= 0 && xx < DMD_MAXC) d[yy][xx] = 1;
            }
    }
}

// Draws a cols x rows dot display with its first dot at (x0, y0): each dot one pixel, two pixels apart.
static void DmdDraw(u16 *img, int w, int x0, int y0, int cols, int rows, u8 d[DMD_MAXR][DMD_MAXC])
{
    const u16 lit = Rgb(255, 168, 60), glow = Rgb(196, 96, 24), glow2 = Rgb(120, 56, 14), off = Rgb(66, 26, 10), gap = Rgb(16, 7, 5);
    for (int py = 0; py < rows * 2 - 1; py++)
        for (int px = 0; px < cols * 2 - 1; px++) {
            int r = py >> 1, c = px >> 1;
            u16 col;
            if (!(py & 1) && !(px & 1)) col = d[r][c] ? lit : off;
            else if (!(py & 1)) col = d[r][c] && d[r][c + 1] ? glow : gap;                  // between two dots of a row
            else if (!(px & 1)) col = d[r][c] && d[r + 1][c] ? glow : gap;                  // between two dots of a column
            else col = d[r][c] + d[r][c + 1] + d[r + 1][c] + d[r + 1][c + 1] >= 3 ? glow2 : gap;   // the corner between four
            img[(y0 + py) * w + x0 + px] = col;
        }
}

// The score in a display of cols x rows dots: on one line when it fits, else split after the millions, right-aligned
// like an odometer; in the narrow display of the following view (lines = 1) one group of three digits to a line.
static void DmdScore(u16 *img, int w, int x0, int y0, int cols, int rows, unsigned hi, unsigned lo, int perGroup)
{
    u8 d[DMD_MAXR][DMD_MAXC];
    memset(d, 0, sizeof d);
    char s[32], digits[24];
    ScoreText(s, hi, lo);
    int n = 0;
    for (const char *p = s; *p; p++) if (*p != ',') digits[n++] = *p;
    digits[n] = 0;
    char line[4][16];
    int nl = 0;
    if (perGroup) {                                         // groups of three, the leading group first
        int groups = (n + 2) / 3, first = n - (groups - 1) * 3, pos = 0;
        if (groups > 4) groups = 4;
        for (int g = 0; g < groups; g++) { int k = g ? 3 : first; memcpy(line[nl], digits + pos, k); line[nl++][k] = 0; pos += k; }
    } else if (DmdWidth(s, 0) <= cols) {
        strcpy(line[nl++], s);
    } else {                                                // the last six digits below, the rest above
        int split = (int)strlen(s) - 8;                     // ",ddd,ddd" at the end
        memcpy(line[0], s, split); line[0][split] = 0;      // without its trailing comma
        strcpy(line[1], s + split + 1);
        nl = 2;
    }
    int big = nl == 1 && DmdWidth(line[0], 1) <= cols && rows >= 7;
    int lh = big ? 7 : 5, gapRows = perGroup ? 1 : 2;
    int total = nl * lh + (nl - 1) * gapRows, y = (rows - total) / 2, maxw = 0;
    for (int i = 0; i < nl; i++) if (DmdWidth(line[i], big) > maxw) maxw = DmdWidth(line[i], big);
    for (int i = 0; i < nl; i++, y += lh + gapRows) {
        int lw = DmdWidth(line[i], big);
        int x = perGroup || nl == 1 ? (cols - lw) / 2 : (cols - maxw) / 2 + maxw - lw;
        DmdText(d, x, y, line[i], big);
    }
    DmdDraw(img, w, x0, y0, cols, rows, d);
}

static void StatClock(const char *s, int x0, int w, int y, int hurry);
static void StatText(const char *label, const char *val, int y, int sw, int field, int x0)
{
    StatTextFit(label, val, y, sw, field, x0, 10);
}

// What the game is doing, for the panels: a mode with a countdown, or nothing special.
static const char *ModeName(int mode)
{
    static const char *const names[] = { "", "", "", "", "CATCH", "EGG HATCH", "EVOLUTION", "TRAVEL", "JIRACHI" };
    return mode >= 4 && mode <= 8 ? names[mode] : "";
}

// ---- battery sign and frame rate, along the top of the side panels ----------------------------------------------------
static int sStatus;                    // what they show, as one number: redrawn when it changes
static int sBattLevel, sBattCharging, sFps;
void UiBattery(u16 *img, int w, int x, int y, int level, int charging, int blink)
{
    const u16 body = level <= 1 && !charging ? Rgb(255, 80, 70) : Rgb(225, 230, 240), dark = Rgb(14, 14, 22);
    const u16 fill = charging ? Rgb(255, 214, 120) : level <= 1 ? Rgb(255, 80, 70) : level == 2 ? Rgb(255, 190, 80) : Rgb(110, 220, 120);
    for (int r = 0; r < 9; r++)
        for (int c = 0; c < 18; c++) {
            int edge = c < 16 && (r == 0 || r == 8 || c == 0 || c == 15), knob = c >= 16 && r >= 3 && r <= 5;
            if (c >= 16 && !knob) continue;
            u16 col = edge || knob ? body : dark;
            if (!edge && !knob && r >= 2 && r <= 6 && c >= 2 && c <= 13 && !blink && (c - 2) * 5 < level * 12) col = fill;
            img[(y + r) * w + x + c] = col;
        }
    if (charging) {                    // a small bolt
        static const u8 bolt[7] = { 0x02, 0x06, 0x0C, 0x1E, 0x06, 0x0C, 0x08 };
        for (int r = 0; r < 7; r++) for (int c = 0; c < 5; c++) if (bolt[r] & (0x10 >> c)) img[(y + 1 + r) * w + x + 5 + c] = Rgb(255, 255, 255);
    }
}

// The status that should be on show: 0 for none, else level + 1, charging (8), blinked out (16), frame rate from bit 8 on.
void LayoutStatusTick(void)
{
    static u32 last, frames, asked;
    static int have;
    frames++;
    u32 now = PlatTicksUs();
    if (now - last >= 1000000u) {
        if (last) sFps = (int)((frames * 1000000ull + (now - last) / 2) / (now - last));
        last = now; frames = 0;
    }
    if (!asked || gPortFrame - asked > 300) { asked = gPortFrame ? gPortFrame : 1; have = PlatBattery(&sBattLevel, &sBattCharging); }
    int s = 0;
    const int low = sBattLevel <= 1 && !sBattCharging;
    if (have && (gCfg.battery == 2 || (gCfg.battery == 1 && low)))
        s = (sBattLevel + 1) | (sBattCharging ? 8 : 0) | (low && (gPortFrame / 32) & 1 ? 16 : 0);
    if (gCfg.fps) s |= sFps << 8;
    if (s == sStatus) return;
    sStatus = s;
    if (sMode == 0) LayoutMenuRefresh();
}

static void DrawStatus(u16 *img, int w, int fpsX, int batX, int y)
{
    if (sStatus >> 8) {
        char f[12];
        Number(f, (unsigned)sStatus >> 8);
        Text(img, w, fpsX - TextWidth(f, 1) / 2, y + 1, f, 1, Rgb(140, 235, 150));
    }
    if (sStatus & 7) UiBattery(img, w, batX - 9, y, (sStatus & 7) - 1, (sStatus & 8) != 0, (sStatus & 16) != 0);
}

static void DrawStats(int tx)
{
    unsigned rec[PORT_REC_N];
    PortGameRecords(rec);
    int f = gPortField ? PORT_REC_FIELD : 0;
    int v[PORT_LIVE_N];
    PortGameLive(v);
    const unsigned secs = v[PORT_LIVE_TIMER] > 0 ? (unsigned)(v[PORT_LIVE_TIMER] + 59) / 60 : 0;
    unsigned cur[20] = { sScoreLo, sScoreHi, (unsigned)sLives, (unsigned)sCoins, (unsigned)gPortField,
                         rec[PORT_REC_CAUGHT], rec[PORT_REC_DEXTOTAL], rec[PORT_REC_HI + f], rec[PORT_REC_LO + f],
                         rec[PORT_REC_NAME + f] | rec[PORT_REC_NAME + f + 1] << 8 | rec[PORT_REC_NAME + f + 2] << 16
                             | rec[PORT_REC_NAME + f + 3] << 24, rec[PORT_REC_SEEN],
                         secs, (unsigned)v[PORT_LIVE_MODE], (unsigned)v[PORT_LIVE_MULT], (unsigned)v[PORT_LIVE_PAUSED], (unsigned)sStatus };
    if (!memcmp(cur, sShown, sizeof cur)) return;
    memcpy(sShown, cur, sizeof cur);
    for (int y = 4; y < 238; y++) {
        if (y == 18) y = 50;           // the wordmark
        memcpy(sTop + y * TW, sTopBg + y * TW, tx * 2);
        memcpy(sTop + y * TW + TW - tx, sTopBg + y * TW + TW - tx, tx * 2);
    }
    char bb[4], cc[12], tt[12], mm[8] = "X ";
    Number(bb, sLives < 0 ? 0 : (unsigned)sLives % 10);
    Number(cc, sCoins < 0 ? 0 : (unsigned)sCoins % 1000);
    Number(tt, secs / 60);
    { int n = (int)strlen(tt); tt[n] = ':'; tt[n + 1] = (char)('0' + secs % 60 / 10); tt[n + 2] = (char)('0' + secs % 10); tt[n + 3] = 0; }
    Number(mm + 1, v[PORT_LIVE_MULT] > 0 ? (unsigned)v[PORT_LIVE_MULT] : 1);
    DrawStatus(sTop, TW, tx / 2 - 2, TW - tx / 2 + 2, 6);
    const u16 lab = gPortField == 0 ? Rgb(255, 190, 160) : Rgb(170, 215, 255), gold = Rgb(255, 214, 120);
    if (!gPortView) {
        {   // the score: its label, and the dot-matrix display that Paint set into the panel
            u16 lc = gPortField == 0 ? Rgb(255, 190, 160) : Rgb(170, 215, 255);
            Text(sTop, TW, (tx - TextWidth("SCORE", 1)) / 2, 56, "SCORE", 1, lc);
            DmdScore(sTop, TW, DMD_X + 1, DMD_Y + 1, 26, 14, sScoreHi, sScoreLo, 0);
        }
        StatText("BALLS", bb, 108, tx, gPortField, 0);
        StatText("COINS", cc, 160, tx, gPortField, 0);
        // right strip: this table's best score and who holds it, and the Pokedex
        char best[32], who[8], dex[24], seen[12];
        ScoreText(best, rec[PORT_REC_HI + f], rec[PORT_REC_LO + f]);
        NameText(who, &rec[PORT_REC_NAME + f]);
        Number(dex, rec[PORT_REC_CAUGHT]);
        int n = (int)strlen(dex);
        dex[n++] = '/';
        Number(dex + n, rec[PORT_REC_DEXTOTAL]);
        Number(seen, rec[PORT_REC_SEEN]);
        int rx = TW - tx + 10, rw = tx - 22;                // clear of the neon tube and the bulbs
        StatTextFit("BEST", best, 56, rw, gPortField, rx, 0);
        int vs = 3;                                          // the scale the score was drawn at
        while (vs > 1 && TextWidth(best, vs) > rw) vs--;
        Text(sTop, TW, rx + (rw - TextWidth(who, 1)) / 2, 68 + 7 * vs + 5, who, 1, Rgb(255, 214, 120));
        StatTextFit("CAUGHT", dex, 108, rw, gPortField, rx, 0);
        Bar(sTop, TW, rx, 146, rw, 5, rec[PORT_REC_CAUGHT], rec[PORT_REC_SEEN], rec[PORT_REC_DEXTOTAL],
            gPortField == 0 ? Rgb(255, 110, 90) : Rgb(110, 180, 255));
        StatTextFit("SEEN", seen, 160, rw, gPortField, rx, 0);
        // the feet of both strips: paused and the way to the settings, or the mode in play with its clock and the bonus multiplier
        if (v[PORT_LIVE_PAUSED]) {
            Text(sTop, TW, 12 + (56 - TextWidth("PAUSED", 1)) / 2, 212, "PAUSED", 1, gold);
            Text(sTop, TW, rx + (rw - TextWidth("X:", 1)) / 2, 206, "X:", 1, gold);
            Text(sTop, TW, rx + (rw - TextWidth("SETTINGS", 1)) / 2, 218, "SETTINGS", 1, lab);
        } else {
            const char *m = ModeName(v[PORT_LIVE_MODE]);
            if (m[0]) {
                Text(sTop, TW, 12 + (56 - TextWidth(m, 1)) / 2, secs ? 204 : 212, m, 1, gold);
                if (secs) StatClock(tt, 12, 56, 216, secs <= 10);
            }
            if (v[PORT_LIVE_MULT] > 0) StatTextFit("BONUS", mm, 200, rw, gPortField, rx, 26);
        }
    } else {
        // the zoomed view keeps a slim readout in the 40 px margins: balls and coins left, score right
        // (labels above the display windows that Paint set into the margins, the numbers inside them)
        StatTextFit("BALLS", bb, 50, tx - 8, gPortField, 1, 10);
        StatTextFit("COINS", cc, 96, tx - 8, gPortField, 1, 10);
        u16 lc = lab;
        int rx = TW - tx + 8, rw = tx - 9;
        Text(sTop, TW, rx + (rw - TextWidth("SCORE", 1)) / 2, 50, "SCORE", 1, lc);
        if (v[PORT_LIVE_PAUSED]) {
            Text(sTop, TW, rx + (rw - TextWidth("X:", 1)) / 2, 124, "X:", 1, gold);
            Text(sTop, TW, rx + (rw - TextWidth("SETUP", 1)) / 2, 136, "SETUP", 1, lc);
        } else {
            if (v[PORT_LIVE_MULT] > 0) StatTextFit("BONUS", mm, 142, tx - 8, gPortField, 1, 8);
            if (secs) {
                Text(sTop, TW, rx + (rw - TextWidth("TIME", 1)) / 2, 142, "TIME", 1, lc);
                StatClock(tt, rx, rw, 154, secs <= 10);
            }
        }
        DmdScore(sTop, TW, rx + 1, 60, 14, 23, sScoreHi, sScoreLo, 1);   // in the display window: a group of three digits to a line
    }
    sDirty = 2;
    memcpy(sTopR, sTop, sizeof sTop);
}

// The clock of a mode, in red for its last ten seconds.
static void StatClock(const char *s, int x0, int w, int y, int hurry)
{
    int sc = TextWidth(s, 2) <= w ? 2 : 1;
    u16 a = hurry ? Rgb(255, 120, 100) : Rgb(255, 255, 255), b = hurry ? Rgb(255, 60, 50) : Rgb(255, 230, 170);
    TextG(sTop, TW, x0 + (w - TextWidth(s, sc)) / 2, y, s, sc, a, sc > 1 ? b : a);
}

// ---- smooth scaling ----------------------------------------------------
static inline u16 Avg(u16 a, u16 b) { return (u16)((a & b) + (((a ^ b) & 0xF7DE) >> 1)); }
static inline u32 Avg2(u32 a, u32 b) { return (a & b) + (((a ^ b) & 0xF7DEF7DEu) >> 1); }

static void MixRows(const u16 *a, const u16 *b, u16 *d, int n, int heavyB)
{
    const u32 *pa = (const u32 *)a, *pb = (const u32 *)b;
    u32 *pd = (u32 *)d;
    if (heavyB) for (int i = 0; i < n / 2; i++) pd[i] = Avg2(Avg2(pa[i], pb[i]), pb[i]);
    else        for (int i = 0; i < n / 2; i++) pd[i] = Avg2(pa[i], pb[i]);
}

// 240 source pixels to 320: every 3 become 4, the last one doubled. No blending, so every
// pixel of the table stays a hard-edged pixel.
static void Row4of3(const u16 *s, u16 *d)
{
    for (int i = 0; i < 80; i++, s += 3, d += 4) { u16 a = s[0], b = s[1], c = s[2]; d[0] = a; d[1] = b; d[2] = c; d[3] = c; }
}

// One slice of a panel of the following view: output rows y0..y1 of 320 columns. Output row y
// shows source position s16 + 12 y (1/16 source rows, 4/3 scale). At rest (crisp) each output row
// is one whole source row; while the camera moves they are blended in quarters so the table scrolls
// smoothly instead of jumping a whole source row at a time.
typedef struct { const u16 *src; int s16, maxRow; u16 *dst; int stride, y0, y1, crisp; } ZoomJob;
static inline void MixQ(const u16 *a, const u16 *b, u16 *d, int q)    // q/4 of b
{
    const u32 *pa = (const u32 *)a, *pb = (const u32 *)b;
    u32 *pd = (u32 *)d;
    switch (q) {
    case 0: memcpy(d, a, 640); break;
    case 1: for (int i = 0; i < 160; i++) pd[i] = Avg2(pa[i], Avg2(pa[i], pb[i])); break;
    case 2: for (int i = 0; i < 160; i++) pd[i] = Avg2(pa[i], pb[i]); break;
    default: for (int i = 0; i < 160; i++) pd[i] = Avg2(pb[i], Avg2(pa[i], pb[i])); break;
    }
}
static void ZoomPanel(void *arg)
{
    const ZoomJob *j = arg;
    u16 h[2][320] __attribute__((aligned(4)));
    int have[2] = { -1, -1 };
    for (int y = j->y0; y < j->y1; y++) {
        int p = j->s16 + y * 12;
        if (j->crisp) {
            int i = (p + 8) >> 4;
            if (i > j->maxRow) i = j->maxRow;
            Row4of3(j->src + i * GBA_W, j->dst + y * j->stride);
            continue;
        }
        int i = p >> 4, q = (p >> 2) & 3;
        if (i > j->maxRow) i = j->maxRow;
        int i1 = i + 1 > j->maxRow ? j->maxRow : i + 1;
        if (have[i & 1] != i) { Row4of3(j->src + i * GBA_W, h[i & 1]); have[i & 1] = i; }
        if (have[i1 & 1] != i1) { Row4of3(j->src + i1 * GBA_W, h[i1 & 1]); have[i1 & 1] = i1; }
        MixQ(h[i & 1], h[i1 & 1], j->dst + y * j->stride, i1 == i ? 0 : q);
    }
}

// ---- camera of the following view -------------------------------------
int LayoutCamera(void)
{
    if (!gPortView || sMode != 1 || sPaintedView != gPortView) {
        if (gPortView) sSnap = 1;
        return TALL_BAND;
    }
    // The window only moves when the ball leaves the middle band (shifted toward where the ball is
    // heading); then a critically damped spring carries it there, so the picture rests most of the
    // time and never jerks.
    const float maxr0 = (float)(TALL_H - 361 - (gPortSeam * 3 + 3) / 4 - 1);
    float by = (float)gPortBallY;
    if (gPortBallY >= 0 && sLastBall >= 0) sBallVel += ((float)(gPortBallY - sLastBall) - sBallVel) * 0.25f;
    else sBallVel = 0;
    sLastBall = gPortBallY;
    float want = sCam;
    if (gPortBallY < 0) want = maxr0;
    else {
        by += sBallVel * 10.0f;                    // look ahead
        if (by < sCam + 110) want = by - 110;
        else if (by > sCam + 250) want = by - 250;
    }
    if (want < 0) want = 0;
    if (want > maxr0) want = maxr0;
    float d = want - sCam;
    if (sSnap || d > 220 || d < -220) { sCam = want; sCamVel = 0; sSnap = 0; }   // view switch or a teleport: no glide
    else {
        float w = 0.14f;
        sCamVel += w * w * d - 2 * w * sCamVel;
        if (sCamVel > 7) sCamVel = 7;
        if (sCamVel < -7) sCamVel = -7;
        sCam += sCamVel;
        if (sCam < 0) { sCam = 0; sCamVel = 0; }
        if (sCam > maxr0) { sCam = maxr0; sCamVel = 0; }
        if (sCamVel < 0.04f && sCamVel > -0.04f && d < 0.5f && d > -0.5f) { sCam = want; sCamVel = 0; }   // come to rest on a whole row
    }
    sMoving = sCamVel != 0 || sCam != (float)(int)sCam;
    sR0 = sMoving ? (int)(sCam * 16.0f) : (int)sCam * 16;
    // The fixed-on-screen band (banners, shop, menus) is drawn centred on the bottom screen.
    int ui = (sR0 >> 4) + 186 + 10;
    return ui > TALL_H - GBA_H ? TALL_H - GBA_H : ui;
}

typedef struct { ZoomJob b, r; int hasR; } SideArg;
static void SideJob(void *arg)
{
    SideArg *a = arg;
    ZoomPanel(&a->b);
    if (a->hasR) ZoomPanel(&a->r);
}

// Whole-table view: steps the bulbs' chase, and blinks them all when the ball count changes. Only the bulbs are repainted
// (into the panels and the clean copy the numbers are drawn over); the number panels are drawn again on top of them.
static int sCatches = -1, sEvos = -1, sFromBonus;
static unsigned sWasBonus;              // frame of the last bonus-stage picture (0: none lately)
void LayoutEvents(int catches, int evolutions) { sCatches = catches; sEvos = evolutions; }

static void StartFx(int fx, int *tick) { sFx = fx; sFxStep = 0; sBulbFlash = 0; *tick = 99; }
static void AnimateBulbs(void)
{
    static int sTick, sLastLives = -1, sLastField = -1, sLastCatches = -1, sLastEvos = -1;
    if (gPortView || sMode != 1) { sLastLives = sLastCatches = sLastEvos = -1; sFx = FX_NONE; sFromBonus = 0; return; }
    if (gPortField != sLastField) { sLastField = gPortField; sLastLives = sLastCatches = sLastEvos = -1; }
    if (sLives != sLastLives) {
        if (sLastLives >= 0 && sLives >= 0 && sLives < 10) { sBulbFlash = 12; sFx = FX_NONE; sTick = BULB_STEP; }
        sLastLives = sLives;
    }
    // a new catch or evolution this ball (the counts start again at 0 with each ball)
    if (sCatches != sLastCatches) { if (sLastCatches >= 0 && sCatches > sLastCatches) StartFx(FX_CATCH, &sTick); sLastCatches = sCatches; }
    if (sEvos != sLastEvos) { if (sLastEvos >= 0 && sEvos > sLastEvos) StartFx(FX_EVO, &sTick); sLastEvos = sEvos; }
    if (sFromBonus) { sFromBonus = 0; StartFx(FX_BONUS, &sTick); }
    if (++sTick < (sFx ? (sFx == FX_BONUS ? 6 : 3) : sBulbFlash ? 5 : BULB_STEP)) return;
    sTick = 0;
    if (sFx) { if (++sFxStep >= (sFx == FX_BONUS ? 16 : 40)) sFx = FX_NONE; }
    else if (sBulbFlash) sBulbFlash--;
    else sBulbPhase = (sBulbPhase + 1) & 3;
    int tx, tw, bx, bw;
    LayoutTableCols(&tx, &tw, &bx, &bw);
    Bulbs(sTop, TW, 0, tx, 1, gPortField, 1);
    Bulbs(sTop, TW, tx + tw, TW - tx - tw, 0, gPortField, 1);
    Bulbs(sTopBg, TW, 0, tx, 1, gPortField, 1);
    Bulbs(sTopBg, TW, tx + tw, TW - tx - tw, 0, gPortField, 1);
    if (bx && !sPanel) {
        Bulbs(sBot, BW, 0, bx, 1, gPortField, 0);
        Bulbs(sBot, BW, bx + bw, BW - bx - bw, 0, gPortField, 0);
    }
    sShown[0] = ~0u;                   // the numbers go back on top, and the panels are copied to the screens
}

// ---- switching views on a table: a short fade through black ------------------------------------------------------------
// Y on a table no longer cuts straight from one view to the other: the picture dims to black over FADE_N frames, the view
// flips on the black frame, and the new view comes up over FADE_N more (a fifth of a second in all). Both presenters
// draw the dimmed frames (ctr.c on the CPU, gpu3ds.c with a dark rectangle over everything).
#define FADE_N 6
static int sFadeT;                     // 0 = no switch under way, else 1..2*FADE_N
int LayoutViewSwitch(void)
{
    if (sMode != 1) return 0;          // menus switch at once (only the button's text changes)
    if (!sFadeT) sFadeT = 1;           // a press during a switch is taken as part of it
    return 1;
}
int LayoutFade(void)
{
    if (!sFadeT) return 0;
    return sFadeT <= FADE_N ? sFadeT * 16 / FADE_N : (2 * FADE_N - sFadeT) * 16 / FADE_N;
}
static void StepFade(void)
{
    if (!sFadeT) return;
    if (sMode != 1) { sFadeT = 0; return; }
    if (++sFadeT == FADE_N) gPortView ^= 1;          // the black frame: the new view is painted under it
    if (sFadeT > 2 * FADE_N) { sFadeT = 0; LayoutRepaint(); }   // the margins go to the screens again at full brightness
}
void LayoutDimRow(u16 *dst, const u16 *src, int n, int level)
{
    if (level >= 16) { memset(dst, 0, (size_t)n * 2); return; }
    const int k = 16 - level;
    for (int i = 0; i < n; i++) {
        u16 c = src[i];
        dst[i] = (u16)((((c >> 11) * k >> 4) << 11) | ((((c >> 5) & 63) * k >> 4) << 5) | ((c & 31) * k >> 4));
    }
}

// Margin art and number panels: repainted only when the view or the table changes, or the numbers do.
// Both presenters need this; only the CPU one then copies the table into the panel images.
void LayoutPrepare(void)
{
    StepFade();
    if (sForce || sMode != 1 || sPaintedView != gPortView || sPaintedField != gPortField) {
        sForce = 0;
        if (sMode == 0 && sWasBonus && gPortFrame - sWasBonus < 180) sFromBonus = 1;   // straight back from a bonus stage: the bulbs celebrate
        sWasBonus = 0;
        sMode = 1;
        if (sPaintedView != gPortView) sSnap = 1;
        sPaintedView = gPortView;
        sPaintedField = gPortField;
        Paint();
        sDirty = 2;                    // the top screen is double buffered
        memcpy(sTopR, sTop, sizeof sTop);
    }
    {
        int tx, tw, bx, bw;
        LayoutTableCols(&tx, &tw, &bx, &bw);
        AnimateBulbs();
        DrawStats(tx);
    }
}

// Where the GPU presenter puts the table in the following view: first board row shown, in 1/16 rows
// (output row y shows board row (r0x16 + 12 y) / 16), and whether the camera is moving (smooth) or at
// rest (hard-edged pixels).
void LayoutFollowInfo(int *r0x16, int *moving) { *r0x16 = sR0; *moving = sMoving; }

// Draws the table into the panel images and returns nothing; the margins are
// repainted only when the view or the table changes.
void LayoutFrame(const u16 *tall, const u16 *right)
{
    LayoutPrepare();
    if (!gPortView) {
        for (int y = 0; y < PH; y++) {
            memcpy(sTop + y * TW + 80, tall + y * GBA_W, GBA_W * 2);
            if (right) memcpy(sTopR + y * TW + 80, right + y * GBA_W, GBA_W * 2);
            if (!sPanel) memcpy(sBot + y * BW + 40, tall + (PH + y) * GBA_W, GBA_W * 2);
        }
        return;
    }
    // Following view: 4/3 scale, the camera was stepped by LayoutCamera before the picture was drawn.
    // A few output rows (gPortSeam) are skipped between the screens, so a ball crossing the gap behind the
    // hinge does not appear to jump.
    int r0 = sR0 >> 4, fr = sR0 & 15, last = TALL_H - 1 - r0, crisp = !sMoving;
    ZoomJob top = { tall + r0 * GBA_W, fr, last, sTop + 40, TW, 0, PH, crisp };
    ZoomJob bot = { tall + r0 * GBA_W, fr + (PH + gPortSeam) * 12, last, sBot, BW, 0, sPanel ? 0 : PH, crisp };
    static u16 mix[GBA_W * 184];
    ZoomJob tr1 = { mix, fr, 0, sTopR + 40, TW, 0, 120, crisp }, tr2 = { mix, fr, 0, sTopR + 40, TW, 120, PH, crisp };
    if (right) {
        // The right eye exists for rows 0-239 only; lower rows are on the flat part of the picture.
        int rows = last + 1 < 184 ? last + 1 : 184;
        for (int y = 0; y < rows; y++)
            memcpy(mix + y * GBA_W, (r0 + y < 240 ? right : tall) + (r0 + y) * GBA_W, GBA_W * 2);
        tr1.maxRow = tr2.maxRow = rows - 1;
    }
    // Work is split evenly over both cores: top picture and half the right eye here, bottom picture and the rest there.
    static SideArg side;
    side.b = bot; side.r = tr2; side.hasR = right != NULL;
    int async = PlatJobStart(SideJob, &side);
    ZoomPanel(&top);
    if (right) ZoomPanel(&tr1);
    if (async) PlatJobWait(); else SideJob(&side);
}

// ---- menus and bonus stages: a 240x160 picture -------------------------
#ifndef PORT_BUILD_ID
#define PORT_BUILD_ID "dev"
#endif

#define MENU_X 80
#define MENU_Y 40
static void PaintMenuButton(int left, int right, int top, int height)
{
    const u16 face = Rgb(40, 56, 110), edge = Rgb(255, 214, 120);
    for (int y = top; y < top + height; y++)
        for (int x = left; x < right; x++)
            sBot[y * BW + x] = (y == top || y == top + height - 1 || x == left || x == right - 1) ? edge : face;
}

// The game state, kept by the patched main loop: during a bonus stage the bottom screen shows that stage, not the settings.
extern int gPortGameState, gPortFieldRaw;
#define GAME_STATE_MAIN 2
static int BonusField(void)
{
    return gPortGameState == GAME_STATE_MAIN && gPortFieldRaw >= 2 && gPortFieldRaw <= 7 ? gPortFieldRaw : 0;
}

static void PaintBotBackdrop(void)
{
    for (int y = 0; y < PH; y++) {
        int t = y * 255 / (PH - 1);
        for (int x = 0; x < BW; x++) {
            int k = (((x + y) / 8) & 1) ? 6 : 0;
            sBot[y * BW + x] = Rgb(16 + k, 22 + k + t / 16, 52 + k + t / 6);
        }
    }
}

// arcade trim: a neon frame just inside the edge, and the build number in the corner
static void PaintBotFrame(void)
{
    for (int x = 4; x < BW - 4; x++) { sBot[4 * BW + x] = sBot[(PH - 5) * BW + x] = Rgb(70, 130, 240); sBot[5 * BW + x] = sBot[(PH - 6) * BW + x] = Rgb(230, 70, 60); }
    for (int y = 4; y < PH - 4; y++) { sBot[y * BW + 4] = sBot[y * BW + BW - 5] = Rgb(70, 130, 240); sBot[y * BW + 5] = sBot[y * BW + BW - 6] = Rgb(230, 70, 60); }
    char b[40] = "BUILD ";
    int n = 6;
    for (const char *p = PORT_BUILD_ID; *p && *p != '-' && n < 38; p++) b[n++] = *p >= 'a' && *p <= 'z' ? (char)(*p - 32) : *p;
    b[n] = 0;
    Text(sBot, BW, BW - 8 - n * 6, PH - 14, b, 1, Rgb(170, 190, 230));
}

// Bonus stages: the stage's name, the running score, balls and coins, the table's best, and the controls that matter.
static unsigned sBonusShown[5];
static void PaintBonusBottom(int bf)
{
    static const char *const names[8] = { "", "", "DUSCLOPS", "KECLEON", "KYOGRE", "GROUDON", "RAYQUAZA", "SPHEAL" };
    int main = gPortLastMain ? 1 : 0;
    const u16 white = Rgb(255, 255, 255), key = Rgb(255, 214, 120);
    const u16 tint = main ? Rgb(130, 190, 255) : Rgb(255, 150, 130);
    PaintBotBackdrop();
    Text(sBot, BW, (BW - TextWidth("BONUS STAGE", 2)) / 2, 14, "BONUS STAGE", 2, tint);
    Text(sBot, BW, (BW - TextWidth(names[bf], 3)) / 2, 32, names[bf], 3, white);
    for (int x = 6; x < BW - 6; x++) {
        sBot[58 * BW + x] = sBot[59 * BW + x] = Rgb(230, 70, 60);
        sBot[61 * BW + x] = sBot[62 * BW + x] = Rgb(70, 130, 240);
    }
    char sc[32], bb[4], cc[12];
    ScoreText(sc, sScoreHi, sScoreLo);
    Number(bb, sLives < 0 ? 0 : (unsigned)sLives % 10);
    Number(cc, sCoins < 0 ? 0 : (unsigned)sCoins % 1000);
    Text(sBot, BW, (BW - TextWidth("SCORE", 1)) / 2, 72, "SCORE", 1, tint);
    int vs = 3;
    while (vs > 1 && TextWidth(sc, vs) > BW - 32) vs--;
    Text(sBot, BW, (BW - TextWidth(sc, vs)) / 2, 84, sc, vs, white);
    Text(sBot, BW, 80 - TextWidth("BALLS", 1) / 2, 116, "BALLS", 1, tint);
    Text(sBot, BW, 80 - TextWidth(bb, 2) / 2, 128, bb, 2, white);
    Text(sBot, BW, 240 - TextWidth("COINS", 1) / 2, 116, "COINS", 1, tint);
    Text(sBot, BW, 240 - TextWidth(cc, 2) / 2, 128, cc, 2, white);
    for (int x = 24; x < BW - 24; x++) sBot[150 * BW + x] = Rgb(70, 90, 150);
    // the best score on the table this stage belongs to
    unsigned rec[PORT_REC_N];
    PortGameRecords(rec);
    {
        char best[32], who[8];
        const unsigned *r = rec + main * PORT_REC_FIELD;
        ScoreText(best, r[PORT_REC_HI], r[PORT_REC_LO]);
        NameText(who, &r[PORT_REC_NAME]);
        Gem(sBot, BW, 15, 161, main);
        Text(sBot, BW, 24, 158, main ? "SAPPHIRE BEST" : "RUBY BEST", 1, tint);
        Text(sBot, BW, 232 - TextWidth(best, 1), 158, best, 1, white);
        Text(sBot, BW, 248, 158, who, 1, key);
    }
    const char *const rows[][2] = {
        { gCfg.controls ? "LEFT A" : "L / R", "FLIPPERS" }, { "START", "PAUSE" }, { "HOME", "SAVES, PAUSES" },
    };
    for (int i = 0; i < 3; i++) {
        int x = i & 1 ? 162 : 24, y = 176 + (i >> 1) * 11;
        Text(sBot, BW, x, y, rows[i][0], 1, key);
        Text(sBot, BW, x + (i & 1 ? 36 : 40), y, rows[i][1], 1, white);
    }
    PaintBotFrame();
    DrawStatus(sBot, BW, 24, BW - 24, 12);
    sBonusShown[0] = sScoreLo; sBonusShown[1] = sScoreHi; sBonusShown[2] = (unsigned)sLives; sBonusShown[3] = (unsigned)sCoins;
    sBonusShown[4] = (unsigned)bf;
}

static int sMenuFill = -1;             // the layout the top panel was last painted with (1 = 1.5x, 0 = 1:1 in a frame)
static void PaintMenuPanels(int fill)
{
    sMenuFill = fill;
    // top: the 240x160 picture sits at 1:1 in the middle (pixel for pixel, no scaling);
    // everything around it is our own backdrop in the same style as the bottom panel
    for (int y = 0; y < PH; y++) {
        int t = y * 255 / (PH - 1);
        for (int x = 0; x < TW; x++) {
            int k = (((x + y) / 8) & 1) ? 6 : 0;
            sTop[y * TW + x] = Rgb(16 + k, 22 + k + t / 16, 52 + k + t / 6);
        }
    }
    if (fill) {                        // 1.5x: the picture covers 360 of the 400 columns, a rule closes each side
        const u16 red = Rgb(230, 70, 60), blue = Rgb(70, 130, 240);
        for (int y = 0; y < PH; y++) { sTop[y * TW + 19] = sTop[y * TW + 380] = red; sTop[y * TW + 18] = sTop[y * TW + 381] = blue; }
    } else {
        const u16 red = Rgb(230, 70, 60), blue = Rgb(70, 130, 240);
        for (int x = MENU_X - 2; x < MENU_X + GBA_W + 2; x++) {
            sTop[(MENU_Y - 2) * TW + x] = sTop[(MENU_Y + GBA_H + 1) * TW + x] = blue;
            sTop[(MENU_Y - 1) * TW + x] = sTop[(MENU_Y + GBA_H) * TW + x] = red;
        }
        for (int y = MENU_Y - 2; y < MENU_Y + GBA_H + 2; y++) {
            sTop[y * TW + MENU_X - 2] = sTop[y * TW + MENU_X + GBA_W + 1] = blue;
            sTop[y * TW + MENU_X - 1] = sTop[y * TW + MENU_X + GBA_W] = red;
        }
        Text(sTop, TW, (TW - 15 * 12) / 2, 14, "POKEMON PINBALL", 2, Rgb(255, 255, 255));
        Text(sTop, TW, (TW - 17 * 6) / 2, 216, "RUBY AND SAPPHIRE", 1, Rgb(170, 190, 230));
    }
    if (sPanel) return;
    if (BonusField()) { PaintBonusBottom(BonusField()); return; }
    // bottom: our own information panel
    PaintBotBackdrop();
    for (int x = 6; x < BW - 6; x++) { // one red and one blue rule under the title, inside the neon frame
        sBot[58 * BW + x] = sBot[59 * BW + x] = Rgb(230, 70, 60);
        sBot[61 * BW + x] = sBot[62 * BW + x] = Rgb(70, 130, 240);
    }
    const u16 white = Rgb(255, 255, 255), soft = Rgb(170, 190, 230), key = Rgb(255, 214, 120);
    Text(sBot, BW, (BW - 7 * 18) / 2, 14, "PINBALL", 3, white);
    Text(sBot, BW, (BW - 17 * 6) / 2, 42, "RUBY AND SAPPHIRE", 1, soft);
    // records, from the save data: each table's best score and its name, and the Pokedex
    unsigned rec[PORT_REC_N];
    PortGameRecords(rec);
    static const char *const tables[2] = { "RUBY BEST", "SAPPHIRE BEST" };
    const u16 tcol[2] = { Rgb(255, 150, 130), Rgb(130, 190, 255) };
    for (int f = 0; f < 2; f++) {
        char sc[32], nm[8];
        const unsigned *r = rec + f * PORT_REC_FIELD;
        ScoreText(sc, r[PORT_REC_HI], r[PORT_REC_LO]);
        NameText(nm, &r[PORT_REC_NAME]);
        int y = 70 + f * 13;
        Gem(sBot, BW, 15, y + 3, f);
        Text(sBot, BW, 24, y, tables[f], 1, tcol[f]);
        Text(sBot, BW, 232 - TextWidth(sc, 1), y, sc, 1, white);
        Text(sBot, BW, 248, y, nm, 1, key);
    }
    {
        char line[48], num[12];
        strcpy(line, "CAUGHT ");
        Number(num, rec[PORT_REC_CAUGHT]); strcat(line, num);
        strcat(line, " OF ");
        Number(num, rec[PORT_REC_DEXTOTAL]); strcat(line, num);
        strcat(line, ", SEEN ");
        Number(num, rec[PORT_REC_SEEN]); strcat(line, num);
        Text(sBot, BW, 24, 95, "POKEDEX", 1, soft);
        Text(sBot, BW, 96, 95, line, 1, white);
        Bar(sBot, BW, 96, 104, BW - 24 - 96, 5, rec[PORT_REC_CAUGHT], rec[PORT_REC_SEEN], rec[PORT_REC_DEXTOTAL], Rgb(255, 214, 120));
    }
    for (int x = 24; x < BW - 24; x++) sBot[110 * BW + x] = Rgb(70, 90, 150);
    // controls, two columns
    const int own = !gCfg.controls;
    const char *const rows[][2] = {
        { own ? "L / R" : "LEFT / A", "FLIPPERS" }, { "START", "PAUSE" },
        { own ? "R" : "A", "LAUNCH" }, { "Y", "SWITCH VIEW" },
        { own && !gCfg.circle ? "CIRCLE" : own ? "" : "L / R", own && gCfg.circle ? "" : "PUSH TABLE" }, { "HOME", "SAVES, PAUSES" },
    };
    for (int i = 0; i < 6; i++) {
        int x = i & 1 ? 162 : 24, y = 114 + (i >> 1) * 11;
        Text(sBot, BW, x, y, rows[i][0], 1, key);
        Text(sBot, BW, x + (i & 1 ? 36 : 62), y, rows[i][1], 1, white);
    }
    PaintMenuButton(MENU_BUTTON_LEFT, MENU_VIEW_RIGHT, MENU_VIEW_TOP, MENU_VIEW_HEIGHT);
    Text(sBot, BW, 24, MENU_VIEW_TOP + 6, gPortView ? "VIEW: FOLLOW BALL" : "VIEW: WHOLE TABLE", 1, white);
    PaintMenuButton(MENU_SIZE_LEFT, MENU_BUTTON_RIGHT, MENU_VIEW_TOP, MENU_VIEW_HEIGHT);
    Text(sBot, BW, MENU_SIZE_LEFT + 8, MENU_VIEW_TOP + 6, gPortMenuSharp ? "MENUS: SHARP 1:1" : "MENUS: LARGE 1.5X", 1, white);

    PaintMenuButton(MENU_BUTTON_LEFT, MENU_BUTTON_RIGHT, MENU_SET_TOP, MENU_SET_HEIGHT);
    Text(sBot, BW, 28, MENU_SET_TOP + 7, "X", 2, key);
    Text(sBot, BW, 52, MENU_SET_TOP + 5, "SETTINGS", 1, white);
    Text(sBot, BW, 52, MENU_SET_TOP + 16, "CONTROLS, SCREEN, STATS, POKEDEX, EXTRAS", 1, soft);
    Text(sBot, BW, (BW - TextWidth("DURING PLAY: START, THEN X", 1)) / 2, 210, "DURING PLAY: START, THEN X", 1, soft);
    PaintBotFrame();
    DrawStatus(sBot, BW, 24, BW - 24, 12);
}

int gPortGpuMode = '1', gPortGpuStarted = '1';
int gPortGpuActiveMode = '?';
int LayoutMenuActive(void) { return sMode == 0 && !sPanel && !BonusField(); }
int gPortMenuSharp;
static int MenuFill(void) { return BonusField() || !gPortMenuSharp; }   // bonus stages are always shown large
void LayoutMenuRefresh(void) { if (sMode == 0) { PaintMenuPanels(MenuFill()); sDirty = 2; } }

// Where the 240x160 picture sits on the top screen: [x0, x1) x [y0, y1).
static void MenuRect(int fill, int *x0, int *x1, int *y0, int *y1)
{
    if (fill) { *x0 = 20; *x1 = 380; *y0 = 0; *y1 = PH; }
    else { *x0 = MENU_X; *x1 = MENU_X + GBA_W; *y0 = MENU_Y; *y1 = MENU_Y + GBA_H; }
}

// Stereo for menus and bonus stages: the right eye sees the frame (everything around the picture) moved left by up to
// four pixels and the picture where it is, so the frame stands out of the screen and the picture sits back behind it, as
// through a window. Where the frame moves off the picture's edge, the right eye looks into the recess: a dark shadow.
// The picture itself is the same in both eyes, pixel for pixel.
void LayoutMenuStereo(int depth)
{
    int s = (depth * 4 + 128) >> 8;
    if (s < 1) s = 1;
    int x0, x1, y0, y1;
    MenuRect(sMenuFill, &x0, &x1, &y0, &y1);
    for (int y = 0; y < PH; y++) {
        const u16 *l = sTop + y * TW;
        u16 *r = sTopR + y * TW;
        int rowIn = y >= y0 && y < y1;
        for (int x = 0; x < TW; x++) {
            int fx = x + s;
            if (!rowIn || fx < x0 || fx >= x1)                 // the frame covers this pixel: the frame's pixel s to the right
                r[x] = fx < TW ? l[fx] : l[fx - 16];           // past the edge: the backdrop's stripes repeat every 16 columns
            else if (x >= x0) r[x] = l[x];                     // the picture
            else r[x] = (u16)((l[x] >> 2) & 0x39E7);           // the recess between the frame and the picture
        }
    }
}

// 240 source pixels to 360: every 2 become 3, the middle one blended.
static void Row3of2(const u16 *s, u16 *d)
{
    for (int i = 0; i < 120; i++, s += 2, d += 3) { d[0] = s[0]; d[1] = Avg(s[0], s[1]); d[2] = s[1]; }
}

// A 240x160 picture on the top screen at 1.5x, filling the height; our own backdrop fills the sides.
void LayoutMenuFrame(const u16 *src)
{
    static unsigned sRecSeen[PORT_REC_N], sTick;
    int repaint = 0;
    if (sMode != 0) {
        sMode = 0;
        sPaintedView = -1;             // the table panels are painted again when play resumes
        repaint = 1;
    }
    static int sKind = -1;
    int bf = BonusField();
    if (bf) sWasBonus = gPortFrame ? gPortFrame : 1;
    if (bf != sKind) { sKind = bf; repaint = 1; }
    if (sForce) { sForce = 0; repaint = 1; }
    if (bf && !sPanel && !repaint && (sTick & 3) == 0 && (sBonusShown[0] != sScoreLo || sBonusShown[1] != sScoreHi
               || sBonusShown[2] != (unsigned)sLives || sBonusShown[3] != (unsigned)sCoins)) {
        PaintBonusBottom(bf);          // the running numbers: the bottom screen only, checked every fourth frame
        sDirty = 2;
    }
    if (repaint || ++sTick % 30 == 0) {    // the records arrive with the save, and change after a game
        unsigned rec[PORT_REC_N];
        PortGameRecords(rec);
        if (memcmp(rec, sRecSeen, sizeof rec)) { memcpy(sRecSeen, rec, sizeof rec); repaint = 1; }
    }
    int fill = MenuFill();
    if (fill != sMenuFill) repaint = 1;
    if (repaint) {
        PaintMenuPanels(fill);
        sDirty = 2;
    }
    if (!fill) {                       // sharp: pixel for pixel in the middle, inside the frame PaintMenuPanels drew
        for (int y = 0; y < GBA_H; y++) memcpy(sTop + (MENU_Y + y) * TW + MENU_X, src + y * GBA_W, GBA_W * 2);
        return;
    }
    u16 r[2][360] __attribute__((aligned(4)));
    u16 *d = sTop + 20;
    for (int g = 0; g < 80; g++, src += 2 * GBA_W, d += 3 * TW) {
        Row3of2(src, r[0]); Row3of2(src + GBA_W, r[1]);
        memcpy(d, r[0], 720);
        MixRows(r[0], r[1], d + TW, 360, 0);
        memcpy(d + 2 * TW, r[1], 720);
    }
}

// ---- the settings panel (panel.c) ----------------------------------------------------------------------------------------
// While it is open the bottom screen's image belongs to it: neither the table nor the menu panels draw there.
void LayoutPanel(int open) { sPanel = open; sForce = 1; LayoutRepaint(); }
int LayoutPanelOpen(void) { return sPanel; }
void LayoutPanelDirty(void) { sDirty = 2; }

u16 UiRgb(int r, int g, int b) { return Rgb(r, g, b); }
int UiTextWidth(const char *s, int scale) { return TextWidth(s, scale); }
void UiText(u16 *img, int w, int x, int y, const char *s, int scale, u16 col) { Text(img, w, x, y, s, scale, col); }
void UiBar(u16 *img, int w, int x0, int y0, int bw, int bh, unsigned part, unsigned ghost, unsigned whole, u16 col) { Bar(img, w, x0, y0, bw, bh, part, ghost, whole, col); }
void UiGem(u16 *img, int w, int cx, int cy, int field) { Gem(img, w, cx, cy, field); }
void UiNumber(char *out, unsigned v) { Number(out, v); }
void UiScore(char *out, unsigned hi, unsigned lo) { ScoreText(out, hi, lo); }
void UiPanelBackdrop(void) { PaintBotBackdrop(); PaintBotFrame(); }
u16 *UiBottom(void) { return sBot; }
