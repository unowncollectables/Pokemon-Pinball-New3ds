// What the port and the port code inside the game tree (port/game/) share. Plain types only: both sides include it.
#ifndef PORT_SHARED_H
#define PORT_SHARED_H

// Requests from the settings panel, carried out by the game side at a safe moment.
enum { PORT_REQ_NONE, PORT_REQ_RESTART, PORT_REQ_TITLE, PORT_REQ_BONUS_SELECT, PORT_REQ_RELOAD };
extern int gPortRequest;
int PortOnTitle(void);                 // 1 on the title screen, where PORT_REQ_BONUS_SELECT and PORT_REQ_RELOAD work

// Controls on a table (input.c)
extern int gPortPlayActions;           // actions the port's own controls hold: bit 0 left flipper, 1 right flipper, 2 nudge left, 3 right, 4 up
extern int gPortPlayKeysOff;           // GBA buttons that only move menus right now (they come from the circle pad)
int PortActionHeld(int action, unsigned mask, unsigned held);

// Settings the game side reads (config.c)
extern int gPortSkipIntro;
extern int gPortExtras;                // e-Reader extras for new games: bit 0 special guests, 1 encounter rate up, 2 DX mode, 3 ruin area

// The state of the game this frame
enum { PORT_LIVE_STATE, PORT_LIVE_ON, PORT_LIVE_FIELD, PORT_LIVE_PAUSED, PORT_LIVE_HELD, PORT_LIVE_CHUTE, PORT_LIVE_MODE, PORT_LIVE_TIMER,
       PORT_LIVE_MULT, PORT_LIVE_LIVES, PORT_LIVE_CATCHES, PORT_LIVE_EVOS, PORT_LIVE_SPECIES, PORT_LIVE_ENDING, PORT_LIVE_N };
void PortGameLive(int *v);
void PortGameTrace(int *v);            // 8 values: ball position (1/256), speed, random state, score, board state, field
void PortStatsNewGame(int field);      // stats.c: a new game starts on this table

struct PortDex {
    char name[12];                     // from the game's own list
    int state;                         // 0 not seen, 1 seen, 2 caught
    int areas;                         // bit per area it appears in (constants/areas.h order)
    int eggs;                          // bit 0: hatches on Ruby, bit 1: on Sapphire
    int from;                          // the one it evolves from, or -1
};
int  PortDexCount(void);
void PortDexEntry(int species, struct PortDex *d);
void PortDexName(int species, char *name);        // at least 12 bytes

struct PortSaveInfo { int caught; unsigned hi[2], lo[2]; unsigned changes; int game; };
int  PortSaveCheck(const unsigned char *image, struct PortSaveInfo *info);   // 1 if a 32 KB save image passes the game's own checks

#endif
