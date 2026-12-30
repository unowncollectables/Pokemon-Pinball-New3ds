// Port code that is compiled inside the game tree (tools/prepare.py copies it to src/), because it needs the
// game's own type definitions. It reads the game's state for the port's panels, statistics and Pokedex list,
// and carries out what the settings panel asks for: leaving or restarting a table, the e-Reader extras,
// loading a backup. How a table plays is not touched.
#include "global.h"
#include "functions.h"
#include "m4a.h"
#include "main.h"
#include "variables.h"
#include "constants/global.h"
#include "constants/areas.h"
#include "constants/board/main_board.h"
#include "constants/species.h"
#include "port_shared.h"

extern const u16 gWildMonLocations[AREA_COUNT][2][WILD_MON_LOCATION_COUNT];
extern const u16 gEggLocations[MAIN_FIELD_COUNT][26];
extern const u8 gSaveFileSignature[];
extern s8 gAutoDisplayTitlescreenMenu;
extern int gPortLastMain;

int gPortRequest;                      // PORT_REQ_*, set by the settings panel
static int sLeaving;                   // the request under way while the table fades out
static u8 sForced;                     // e-Reader extras this port switched on (bit per card)

// ---- buttons ---------------------------------------------------------------------------------------------------
// One flipper or nudge action: held when its configured GBA buttons are held, or when the port's own controls say so.
int PortActionHeld(int action, unsigned mask, unsigned held)
{
    if ((gPortPlayActions >> action) & 1)
        return TRUE;
    held &= ~gPortPlayKeysOff;
    return (held & mask) == mask;
}

// ---- start-up ----------------------------------------------------------------------------------------------------
int PortBootState(void)
{
    return gPortSkipIntro ? STATE_TITLE : STATE_INTRO;
}

// ---- leaving, restarting, extras ---------------------------------------------------------------------------------
static void ApplyExtras(void)
{
    int i;
    for (i = 0; i < 4; i++)
    {
        if (gPortExtras & (1 << i))
        {
            gMain.eReaderBonuses[i] = TRUE;
            sForced |= 1 << i;
        }
        else if (sForced & (1 << i))
        {
            gMain.eReaderBonuses[i] = FALSE;
            sForced &= ~(1 << i);
        }
    }
}

// Around the game's own table state machine.
void PortGameBefore(void)
{
    if (gMain.subState == 0)
    {
        sLeaving = PORT_REQ_NONE;
        if (!gMain.continueFromSave && gMain.tempField == gMain.selectedField)
        {
            ApplyExtras();
            PortStatsNewGame(gMain.selectedField);
        }
        return;
    }
    if ((gPortRequest == PORT_REQ_RESTART || gPortRequest == PORT_REQ_TITLE)
        && gMain.subState == 1 && gCurrentPinballGame->fadeSubState == 1 && gMain.gameExitState == 0)
    {
        sLeaving = gPortRequest;
        gPortRequest = PORT_REQ_NONE;
        gMain.gameExitState = 1;       // what the game's own reset buttons do
    }
}

void PortGameAfter(void)
{
    if (sLeaving == PORT_REQ_NONE || gMain.mainState != STATE_INTRO)
        return;                        // still fading out
    if (sLeaving == PORT_REQ_RESTART)
    {
        if (gMain.isBonusField && gMain.tempField != gMain.selectedField)
            gMain.selectedField = gPortLastMain;             // a bonus stage of a table: start that table again
        gMain.tempField = gMain.selectedField;
        gMain.isBonusField = gMain.selectedField >= MAIN_FIELD_COUNT;
        gMain.continueFromSave = FALSE;
        SetMainGameState(STATE_GAME_MAIN);
    }
    else
    {
        gAutoDisplayTitlescreenMenu = TRUE;
        SetMainGameState(STATE_TITLE);
    }
    sLeaving = PORT_REQ_NONE;
}

// Once per main loop, before the game's state runs: requests that leave the title screen.
void PortLoopRequests(void)
{
    if (gPortRequest == PORT_REQ_NONE)
        return;
    if (gPortRequest == PORT_REQ_BONUS_SELECT || gPortRequest == PORT_REQ_RELOAD)
    {
        int req = gPortRequest;
        gPortRequest = PORT_REQ_NONE;
        if (gMain.mainState != STATE_TITLE || gMain.subState == 0)
            return;
        m4aMPlayAllStop();
        DisableVBlankInterrupts();
        if (req == PORT_REQ_RELOAD)
        {
            SaveFile_LoadGameData();
            gAutoDisplayTitlescreenMenu = TRUE;
            SetMainGameState(STATE_TITLE);
        }
        else
        {
            gAutoDisplayTitlescreenMenu = FALSE;
            SetMainGameState(STATE_BONUS_FIELD_SELECT);
        }
    }
    else if (gMain.mainState != STATE_GAME_MAIN)
        gPortRequest = PORT_REQ_NONE;  // no table to leave any more
}

int PortOnTitle(void) { return gMain.mainState == STATE_TITLE && gMain.subState > 0; }

// ---- the state of the game, for the panels and the statistics ------------------------------------------------------
void PortGameLive(int *v)
{
    int i;
    for (i = 0; i < PORT_LIVE_N; i++)
        v[i] = 0;
    v[PORT_LIVE_STATE] = gMain.mainState;
    if (gMain.mainState != STATE_GAME_MAIN || gCurrentPinballGame == NULL || gMain.subState != 1)
        return;
    v[PORT_LIVE_ON] = 1;
    v[PORT_LIVE_FIELD] = gMain.selectedField;
    v[PORT_LIVE_PAUSED] = (gMain.modeChangeFlags & MODE_CHANGE_PAUSE) != 0;
    v[PORT_LIVE_HELD] = gMain.modeChangeFlags != MODE_CHANGE_NONE || gCurrentPinballGame->ballInLaunchChute
        || gCurrentPinballGame->boardState == MAIN_BOARD_STATE_BOARD_INTRO;
    v[PORT_LIVE_CHUTE] = gCurrentPinballGame->ballInLaunchChute != 0;
    v[PORT_LIVE_MODE] = gCurrentPinballGame->boardState;
    v[PORT_LIVE_TIMER] = gCurrentPinballGame->eventTimerType == EVENT_TIMER_MODE_NONE ? 0 : gCurrentPinballGame->eventTimer;
    v[PORT_LIVE_MULT] = gCurrentPinballGame->bonusMultTracker;
    v[PORT_LIVE_LIVES] = gCurrentPinballGame->numLives;
    v[PORT_LIVE_CATCHES] = gCurrentPinballGame->bonusCatchCount;
    v[PORT_LIVE_EVOS] = gCurrentPinballGame->bonusMonEvoCount;
    v[PORT_LIVE_SPECIES] = gCurrentPinballGame->currentSpecies;
    v[PORT_LIVE_ENDING] = (gMain.modeChangeFlags & MODE_CHANGE_END_OF_GAME) != 0;
}

// Ball position, speed and the random-number state: the headless build prints them to compare runs.
void PortGameTrace(int *v)
{
    int i;
    for (i = 0; i < 8; i++)
        v[i] = 0;
    if (gMain.mainState != STATE_GAME_MAIN || gCurrentPinballGame == NULL || gCurrentPinballGame->ball == NULL)
        return;
    v[0] = gCurrentPinballGame->ball->positionQ8.x;
    v[1] = gCurrentPinballGame->ball->positionQ8.y;
    v[2] = gCurrentPinballGame->ball->velocity.x;
    v[3] = gCurrentPinballGame->ball->velocity.y;
    v[4] = gMain.rngValue;
    v[5] = gCurrentPinballGame->scoreLo;
    v[6] = gCurrentPinballGame->boardState;
    v[7] = gMain.selectedField;
}

// ---- the Pokedex, for the catch tracker ----------------------------------------------------------------------------
int PortDexCount(void)
{
    unsigned int r[15];
    PortGameRecords(r);
    return r[2];
}

static int EvolvesFrom(int species)
{
    int i;
    if (species == SPECIES_CASCOON)
        return SPECIES_WURMPLE;
    if (species == SPECIES_BELLOSSOM)
        return SPECIES_GLOOM;
    if (species == SPECIES_GOREBYSS)
        return SPECIES_CLAMPERL;
    if (species == SPECIES_SHEDINJA)
        return SPECIES_NINCADA;
    for (i = 0; i < NUM_SPECIES; i++)
        if (gSpeciesInfo[i].evolutionMethod != 0 && gSpeciesInfo[i].evolutionTarget == species)
            return i;
    return -1;
}

void PortDexName(int species, char *name)
{
    int i, n = 0;
    for (i = 0; i < 10; i++)
    {
        name[i] = gSpeciesInfo[species].name[i];
        if (name[i] != ' ')
            n = i + 1;
    }
    name[n] = 0;
}

void PortDexEntry(int species, struct PortDex *d)
{
    int a, r, i;
    u8 f = gMain_saveData.pokedexFlags[species];
    PortDexName(species, d->name);
    d->state = f >= SPECIES_DEX_CAUGHT ? 2 : f == SPECIES_DEX_UNSEEN || f == SPECIES_DEX_SHARED ? 0 : 1;
    d->areas = 0;
    d->eggs = 0;
    for (a = 0; a < AREA_COUNT; a++)
        for (r = 0; r < 2; r++)
            for (i = 0; i < WILD_MON_LOCATION_COUNT; i++)
                if (gWildMonLocations[a][r][i] == species)
                    d->areas |= 1 << a;
    for (r = 0; r < MAIN_FIELD_COUNT; r++)
        for (i = 0; i < 26; i++)
            if (gEggLocations[r][i] == species)
                d->eggs |= 1 << r;
    d->from = EvolvesFrom(species);
}

// ---- save files ------------------------------------------------------------------------------------------------------
// Is there a copy of the game's save data in this 32 KB image that passes the game's own signature and checksum tests?
static const struct SaveData *FindSave(const u8 *image, struct SaveData *tmp)
{
    int copy, i;
    for (copy = 0; copy < 2; copy++)
    {
        const u16 *p = (const u16 *)tmp;
        u32 sum = 0;
        memcpy(tmp, image + 4 + copy * 672, sizeof(*tmp));
        for (i = 0; i < 10; i++)
            if (tmp->signature[i] != gSaveFileSignature[i])
                break;
        if (i != 10)
            continue;
        for (i = 0; i < (int)sizeof(*tmp) / 2; i++)
            sum += p[i];
        sum = (sum & 0xFFFF) + (sum >> 16);
        if (sum == 0xFFFF)
            return tmp;
    }
    return NULL;
}

int PortSaveCheck(const unsigned char *image, struct PortSaveInfo *info)
{
    static struct SaveData tmp;
    const struct SaveData *s = FindSave(image, &tmp);
    int i;
    if (!s)
        return 0;
    if (info)
    {
        info->caught = 0;
        for (i = 0; i < NUM_SPECIES; i++)
            if (s->pokedexFlags[i] == SPECIES_DEX_CAUGHT)
                info->caught++;
        for (i = 0; i < 2; i++)
        {
            info->hi[i] = s->highScores[i][0].data.parts.scoreHi;
            info->lo[i] = s->highScores[i][0].data.parts.scoreLo;
        }
        info->changes = s->saveChangeCounter;
        info->game = image[0x544] == 1;
    }
    return 1;
}
