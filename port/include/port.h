// Pinball 3DS port layer: GBA hardware model + platform interface.
// Everything in port/ is original port code; nothing here comes from the game.
#ifndef PORT_H
#define PORT_H

#include <stdint.h>
#include <stddef.h>

#if defined(GUARD_GBA_TYPES_H)
// game-side file: the game's own integer types are already in scope
#elif defined(__3DS__)
#include <3ds/types.h>
#else
typedef uint8_t u8;  typedef uint16_t u16; typedef unsigned int u32;
typedef int8_t s8;   typedef int16_t s16;  typedef int s32;
#endif

#include "port_shared.h"

#define GBA_W 240
#define GBA_H 160

// ---- GBA memory ------------------------------------------------------
extern u8 gGbaPltt[0x400];
extern u8 gGbaVram[0x18000];
extern u8 gGbaOam[0x400];
extern u8 gGbaIo[0x400];
extern u8 gGbaSram[0x10000];
void PpuNoteTileWrite(const void *dest, const void *src, u32 bytes, u32 site);
void PpuLightReset(void);
extern u8 gGbaEwram[], gGbaEwramEnd[], gGbaIwram[], gGbaIwramEnd[];

#define IO16(off) (*(volatile u16 *)(gGbaIo + (off)))
#define IO32(off) (*(volatile u32 *)(gGbaIo + (off)))

void *GbaXlat(const void *p);          // raw GBA bus address -> host pointer (identity otherwise)
void GbaRaiseIrq(u16 flag);
void GbaRunFrame(void);                // one full video frame, with interrupts
extern u32 gPortFrame;                 // frames presented so far

// ---- Tall table ----------------------------------------------------------
#define PORT_OAM_N 512                 // sprites the game may use (the GBA has 128)
#define PORT_OAM_BYTES (PORT_OAM_N * 8)
#define PORT_WB 2048                   // Y bias the patched game adds to world sprites
#define TALL_H 480                     // two 240-row screens, one above the other
#define TALL_BAND 280                  // default first row of the fixed-on-screen band (menus, score): centred on the bottom screen
#define APRON_Y 448                    // first tall row under the table art: only the backdrop colour shows there
#define APRON_H (TALL_H - APRON_Y)
extern u8 gPortTall, gSnapTall;
extern u8 gOamSnap[];
extern s16 gOamYWSnap[];
extern u8 gOamYWvSnap[];

// ---- PPU -------------------------------------------------------------
// Renders one scanline of the current register/VRAM state.
void PpuRenderLine(int y, u16 *dst);   // RGB565
void PpuLatchLine(int y);              // remembers this scanline's registers (tall mode renders after the frame)
void PpuRenderTall(u16 *dst, u16 *right, int depth);          // GBA_W x TALL_H RGB565, from the latched registers
extern u8 gPpuForceSlow;               // test switch: use the general renderer only

// ---- GPU composition of the tall table (3DS: platform/gpucomp3ds.c; the CPU compose stays the reference) ----
typedef struct { s16 x, y; u8 w, h, prio, flags, aff, ui; u16 tile, palbase; } Spr;   // one sprite of the tall frame
enum { SF_AFFINE = 1, SF_DOUBLE = 2, SF_H = 4, SF_V = 8, SF_8BPP = 16, SF_SEMI = 32 };
#define LTEXW 512                      // row length of a layer texture: 256 map columns and the 240-pixel wrap-around copy, rounded up
#define GPU_SHEET 512                  // side of the texture that holds the pictures of affine sprites
#define BAND_ROWS 144                  // rows of the fixed band that BG0 covers
typedef struct {
    int ui0;                           // tall row where the fixed band (BG0 and the UI sprites) sits
    u16 back;                          // backdrop colour, RGB565
    u8 bgOn[4], bgPrio[4];             // BG0 (the band) to BG3
    u16 scroll[4];                     // BG1-BG3: first column of the 240-pixel window in the layer texture
    int nSpr; const Spr *spr;          // sprites in OAM order; of the same priority the last one is drawn first
    int map1d;                         // OBJ tiles in 1D mapping
    int stereo;                        // a right-eye picture is wanted
    int dx[2][4];                      // eye shift of BG1-BG3 and the world sprites: [0] left eye rows 0-239, [1] right eye
    const u8 *objChr;                  // the sprite tile memory (0x8000 bytes) as the frame saw it: the game rewrites it in its VBlank handler, before the GPU draws
    s16 affPar[32][4];                 // affine matrices (PA PB PC PD) as the frame saw them
    u16 sheetX[PORT_OAM_N], sheetY[PORT_OAM_N];   // where each affine sprite's picture sits in the sheet texture (its padding starts here)
    int fade, evy;                     // brightness fade over everything: 0 none, 1 towards white, 2 towards black; evy 1-16
    int eva, evb;                      // blend weights (0-16) of semi-transparent sprites
    int bandChanged;                   // the band picture differs from the last frame's
    const u16 *apron;                  // RGB565, GBA_W x APRON_H: the backdrop of the empty rows under the table (NULL: the plain colour)
} PpuGpuFrame;
extern int gPpuGpuCompose;             // set by the platform: 0 off, 1 describe frames for the GPU and skip the CPU compose, 2 also compose on the CPU (to compare)
void PpuGpuSetStage(u16 *layer[3], u16 *band);   // linear-memory RGBA5551 staging: three layers of LTEXW x 512, the band 256 x 256
const PpuGpuFrame *PpuGpuFrameGet(void);         // NULL: this frame is not eligible, the CPU picture is the frame
const u16 *PpuGpuLayerStage(int n, int *rowLo, int *rowHi);   // layer n (1-3): NULL when unchanged, else rows [rowLo,rowHi) (multiples of 8) are new
const u16 *PpuPal565(void);              // 256 background colours, 256 sprite colours, then Spoink's own 16

// ---- Frame timing (perf.c) ---------------------------------------------
enum { PERF_PPU, PERF_BLIT, PERF_VSYNC, PERF_SOUND, PERF_GPU, PERF_GPUC, PERF_N };   // PERF_GPU: building and submitting the presenter's GPU frame; PERF_GPUC: the CPU time of the GPU compose (0 when the CPU composes)
#define PERF_WINDOW 120
void PerfAdd(int section, u32 us);
void PpuStats(unsigned *slowRows, unsigned *rebuilt, unsigned *bld, unsigned *disp, unsigned *mainUs, unsigned *waitUs);   // per-frame averages since the last call
void PpuLampStats(unsigned *exact, unsigned *guess, unsigned *drop);   // lamp tile writes since the last call: placed exactly, placed by guess, dropped
void PerfFrameEnd(void);               // once per presented frame; logs every PERF_WINDOW frames

// ---- Audio -----------------------------------------------------------
void PortAudioInit(void);
void PortAudioFrame(void);             // called once per video frame
enum { UI_SOUND_NONE, UI_SOUND_MOVE, UI_SOUND_SET, UI_SOUND_OPEN, UI_SOUND_CLOSE, UI_SOUND_NO };
void PortUiSound(int which);           // the settings panel's own small sounds
void PortUiAudioFrame(void);           // instead of the game's sound while the panel has stopped the game

// ---- Save ------------------------------------------------------------
void PortSaveInit(void);
void PortSaveMarkDirty(void);
void PortSaveTick(void);               // flushes a dirty save once writes go quiet
void PortSaveFlushNow(void);
#define PORT_SAVE_NAME "pinball.sav"
#define PORT_BACKUPS 5                 // pinball.sav.bak1 (newest) to .bak5
int  PortSaveBackup(int n, unsigned char *image);   // reads backup n (32 KB); 0 if there is none
int  PortSaveRestore(int n);           // 1: backup n is the save now, the game has to read it again (PORT_REQ_RELOAD)

// ---- Files written in the background (files.c) -------------------------
int  PortFileBg(const char *name, const void *buf, size_t size, int *result);
void PortFileTick(void);
void PortFileSync(void);

// ---- Settings (config.c) -----------------------------------------------
typedef struct {
    int controls;                      // 0 the port's (L and R flip), 1 the GBA's buttons
    int circle;                        // circle pad on a table: 0 nudges it, 1 is a second D-pad
    int touch;                         // 1 = touch flippers and plunger
    int depth;                         // 3D effect: 0 soft, 1 normal, 2 strong
    int fps;                           // 1 = show the frame rate
    int battery;                       // battery sign: 0 never, 1 when it runs low, 2 always
} PortConfig;
extern PortConfig gCfg;
void PortConfigLoad(void);
void PortConfigChanged(void);          // something changed: write it soon
void PortConfigTick(void);
void PortConfigFlushNow(void);

// ---- Input (input.c) ---------------------------------------------------
enum { PAD_A = 1, PAD_B = 2, PAD_SELECT = 4, PAD_START = 8, PAD_RIGHT = 16, PAD_LEFT = 32, PAD_UP = 64, PAD_DOWN = 128,
       PAD_R = 256, PAD_L = 512, PAD_X = 1024, PAD_Y = 2048, PAD_ZL = 1 << 12, PAD_ZR = 1 << 13,
       PAD_CRIGHT = 1 << 14, PAD_CLEFT = 1 << 15, PAD_CUP = 1 << 16, PAD_CDOWN = 1 << 17, PAD_TOUCH = 1 << 18 };
typedef struct { u32 held, down; int touch, tx, ty; } PortPad;     // down: pressed since the last frame
u16  PortInputFrame(const PortPad *p);
void PortInputHold(void);              // what is held now stays hidden from the game until it is let go

// ---- Settings panel (panel.c): the bottom screen, with the game stopped ------
void PanelOpen(void);
int  PanelActive(void);
void PanelStep(const PortPad *p);      // one frame of it: input and drawing

// ---- Statistics (stats.c) ----------------------------------------------
typedef struct {
    u32 magic, seconds[2], games[2], balls, catches, hatches, evolutions, bonusStages, longestBall, spare[5];
    u8 recent[8];                      // the last species caught, newest first; 255 = none
    u32 check;
} PortStats;
extern PortStats gStats;
void PortStatsLoad(void);
void PortStatsTick(void);
void PortStatsFlushNow(void);

extern int gPortField, gPortLastMain;
// ---- Game state the port reads (generated into the game tree by tools/prepare.py: port_game.c) ----
int  PortGamePauseState(void);         // -1 not on a table, 0 playing, 1 paused, 2 playing but START is ignored right now
enum { PORT_REC_CAUGHT, PORT_REC_SEEN, PORT_REC_DEXTOTAL,
       PORT_REC_HI, PORT_REC_LO, PORT_REC_NAME,                 // Ruby; Sapphire follows at +PORT_REC_FIELD
       PORT_REC_FIELD = 6, PORT_REC_N = 15 };
void PortGameRecords(unsigned int *rec);   // PORT_REC_N values from the save data in memory
int  PortBgmRestart(void);             // start the current music again from its beginning; song number or -1

// ---- System events (system.c) ----------------------------------------------
void PortSystemSuspend(void);          // HOME Menu, sleep or exit is coming: write what is pending
void PortSystemResume(void);           // back from the HOME Menu or sleep: pause a table that was in play
u16  PortSystemKeys(u16 keys);         // once per frame: the player's keys plus any press the port makes for them

// ---- Crash logger ----------------------------------------------------
void CrashInit(void);
void CrashNote(const char *fmt, ...);  // breadcrumb ring, written out on a crash
int PortAudioTestBreak(void);            // headless test only: breaks the music's tracks
int PortAudioDump(char *dst, int cap);   // sound-engine state for the crash report
void CrashFatal(const char *fmt, ...) __attribute__((noreturn));

// ---- Platform --------------------------------------------------------
void PlatInit(int argc, char **argv);
int  PlatPump(void);                   // 0 = quit requested
void PlatPad(PortPad *p);              // the buttons and the touch screen as of the last PlatPump
int  PlatBattery(int *level, int *charging);   // level 0 (empty) to 5 (full); returns 0 when unknown
// A helper thread for slow file work: one job at a time.
int  PlatBgStart(void (*fn)(void *), void *arg);   // 0 = no such thread, the caller runs it itself
int  PlatBgDone(void);
void PlatBgWait(void);
int  PlatFileRename(const char *from, const char *to);   // replaces `to`; 0 on success
void PlatPresent(const u16 *fb);       // GBA_W x GBA_H RGB565
void PlatPresentTall(const u16 *fb, const u16 *right);   // GBA_W x TALL_H RGB565; right = the right eye's rows 0-239, or NULL
int  PlatDepth(void);
// A second thread for splitting the picture work (the New 3DS has a spare core).
// PlatJobStart returns 1 if fn(arg) now runs on that thread (call PlatJobWait before touching the result),
// or 0 if there is no such thread and the caller should run it itself.
int  PlatJobStart(void (*fn)(void *), void *arg);
void PlatJobWait(void);                 // 3D slider, 0 (off) to 256

// Screen layouts (layout.c): the tall picture is arranged into the two panel images.
extern int gPortSeam;                 // following view: table rows hidden behind the gap between the screens (SELECT + up/down), 0-24
extern int gPortGpuMode;              // saved selection for the next launch
extern int gPortGpuStarted;           // selection captured at launch
extern int gPortGpuActiveMode;        // initialized table renderer, or '?' before the first table
#define MENU_BUTTON_LEFT 16
#define MENU_BUTTON_RIGHT 304
#define MENU_VIEW_RIGHT 156                // the view button and the menu size button share a row
#define MENU_SIZE_LEFT 164
#define MENU_VIEW_TOP 150
#define MENU_SET_TOP 176                    // the settings button
#define MENU_VIEW_HEIGHT 20
#define MENU_SET_HEIGHT 28
void LayoutPanel(int open);           // the settings panel takes the bottom screen, or gives it back
int  LayoutPanelOpen(void);
void LayoutPanelDirty(void);          // the panel was drawn again
void LayoutStatusTick(void);          // once per frame: battery sign, frame rate and the "paused" hint
int  LayoutMenuActive(void);          // a menu or bonus screen is showing (the bottom screen is the settings panel)
void LayoutMenuRefresh(void);         // repaint the menu panels after a setting changed
extern int gPortView;                 // 0 = 1:1 with side panels, 1 = zoomed and following the ball
const u16 *LayoutTop(void);           // 400x240, row-major
const u16 *LayoutBot(void);           // 320x240, row-major
void LayoutStats(unsigned scoreLo, unsigned scoreHi, int lives, int coins);
void LayoutEvents(int catches, int evolutions);   // the game's running counts this ball (the bulbs celebrate a new one)
const u16 *LayoutApron(void);         // our apron art for the band under the table, GBA_W x APRON_H, for the table in play
extern int gPortMenuSharp;            // 1 = menus at 1:1 in a frame, 0 = 1.5x filling the top screen (saved in view.cfg)
int  LayoutViewSwitch(void);          // Y on a table: 1 = a short fade carries the switch (the view flips at its darkest frame)
int  LayoutFade(void);                // darkness of this frame's picture, 0 (none) to 16 (black)
void LayoutDimRow(u16 *dst, const u16 *src, int n, int level);   // n pixels at (16 - level) / 16 brightness
void LayoutMenuStereo(int depth);     // the right-eye top panel for a menu or bonus stage: the frame stands out, the picture sits back
int  LayoutCamera(void);              // once per frame before drawing: moves the camera, returns the tall row where the fixed-on-screen band is drawn
void LayoutFrame(const u16 *tall, const u16 *right);
void LayoutPrepare(void);              // margin art and number panels only (what the GPU presenter needs; the table itself is drawn by the GPU)
void LayoutFollowInfo(int *r0x16, int *moving);   // following view: first board row shown, in 1/16 rows, and whether the camera is moving
void LayoutMenuFrame(const u16 *pic);   // a 240x160 picture (menus, bonus stages), scaled to fill the top screen
const u16 *LayoutTopR(void);          // right-eye top panel, valid after LayoutFrame with a right image
void LayoutTableCols(int *topX0, int *topW, int *botX0, int *botW);
int  LayoutMarginsDirty(void);
void LayoutRepaint(void);             // copy the margins to the panels again (a screen mode changed)
void LayoutMarginsDone(void);
void PlatAudioQueue(const s16 *stereo, int frames, int rate);
u32  PlatTicksMs(void);
u32  PlatTicksUs(void);                // wrapping microsecond clock
int  PlatFileRead(const char *name, void *buf, size_t size);    // bytes read or -1
int  PlatFileWrite(const char *name, const void *buf, size_t size);
void PlatLog(const char *fmt, ...);
void PlatFatalScreen(const char *text) __attribute__((noreturn));
void PlatShutdown(void);

#endif
