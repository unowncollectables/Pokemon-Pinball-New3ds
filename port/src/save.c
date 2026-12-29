// Cartridge SRAM -> one save file, plus the game's SRAM library entry points.
//
// Files: pinball.sav, pinball.sav.bak (the save before the last write) and pinball.sav.bak1 to .bak5 (the save as each
// of the last five sessions that changed it found it, newest first). At start-up the first of them that passes the
// game's own signature and checksum tests is used, so a damaged card or a half-written file costs as little as possible.
#include <stdio.h>
#include <string.h>
#include "port.h"

#define SAVE_SIZE 0x8000

static int sDirty;
static u32 sDirtyFrame;
static u32 sFlushDelay;
static int sWriting, sResult;          // a background write is under way, and how it went

static void BackupName(char *out, int n) { sprintf(out, PORT_SAVE_NAME ".bak%d", n); }

int PortSaveBackup(int n, unsigned char *image)
{
    char name[32];
    BackupName(name, n);
    return PlatFileRead(name, image, SAVE_SIZE) == SAVE_SIZE;
}

// Moves bak1-bak4 one place on and stores image as bak1. A backup that says the same is not made again.
static void Rotate(const u8 *image)
{
    static u8 old[SAVE_SIZE];
    char a[32], b[32];
    if (PortSaveBackup(1, old) && !memcmp(old, image, SAVE_SIZE)) return;
    for (int i = PORT_BACKUPS; i > 1; i--) {
        BackupName(a, i - 1);
        BackupName(b, i);
        PlatFileRename(a, b);
    }
    BackupName(a, 1);
    if (PlatFileWrite(a, image, SAVE_SIZE) != SAVE_SIZE) PlatLog("save: could not write %s", a);
}

void PortSaveInit(void)
{
    static u8 tmp[SAVE_SIZE];
    int partial = 0;
    for (int i = 0; i < 2 + PORT_BACKUPS; i++) {
        char name[32];
        if (i == 0) strcpy(name, PORT_SAVE_NAME);
        else if (i == 1) strcpy(name, PORT_SAVE_NAME ".bak");
        else BackupName(name, i - 1);
        int n = PlatFileRead(name, tmp, SAVE_SIZE);
        if (n < 0) continue;
        if (n != SAVE_SIZE || !PortSaveCheck(tmp, NULL)) {
            PlatLog("save: %s is damaged or incomplete (%d bytes), trying the next one", name, n);
            partial = 1;
            continue;
        }
        memset(gGbaSram, 0xFF, sizeof gGbaSram);
        memcpy(gGbaSram, tmp, SAVE_SIZE);
        if (i == 0) PlatLog("save: loaded");
        else { PlatLog("save: recovered from backup %s", name); PortSaveMarkDirty(); }
        if (i < 2) Rotate(tmp);
        return;
    }
    memset(gGbaSram, 0xFF, sizeof gGbaSram);
    PlatLog(partial ? "save: no usable save, starting fresh" : "save: no complete save, starting fresh");
}

// Puts a backup in place of the running save. The save it replaces becomes backup 1, so this can be undone.
// The caller then has the game read its save again (PORT_REQ_RELOAD).
int PortSaveRestore(int n)
{
    static u8 image[SAVE_SIZE];
    if (!PortSaveBackup(n, image) || !PortSaveCheck(image, NULL)) return 0;
    PortSaveFlushNow();
    Rotate(gGbaSram);
    memcpy(gGbaSram, image, SAVE_SIZE);
    PortSaveMarkDirty();
    PlatLog("save: backup %d loaded", n);
    return 1;
}

void PortSaveMarkDirty(void)
{
    if (!sDirty) sFlushDelay = 3;
    sDirty = 1;
    sDirtyFrame = gPortFrame;
}

static void Failed(void)
{
    sDirty = 1;
    sDirtyFrame = gPortFrame;
    sFlushDelay = 60;
    PlatLog("save: write failed, will retry");
}

static void CheckWrite(void)
{
    if (!sWriting || !sResult) return;
    sWriting = 0;
    if (sResult < 0) Failed();
}

void PortSaveFlushNow(void)
{
    PortFileSync();
    CheckWrite();
    if (!sDirty) return;
    if (PlatFileWrite(PORT_SAVE_NAME, gGbaSram, SAVE_SIZE) == SAVE_SIZE) sDirty = 0;
    else Failed();
}

// The game writes a save as several small blocks; wait for a quiet moment
// so one save is one file write, made in the background so that play never stutters.
void PortSaveTick(void)
{
    PortFileTick();
    CheckWrite();
    if (sWriting || !sDirty || gPortFrame - sDirtyFrame < sFlushDelay) return;
    if (PortFileBg(PORT_SAVE_NAME, gGbaSram, SAVE_SIZE, &sResult)) { sWriting = 1; sDirty = 0; CheckWrite(); }
}

static void ReadSram(const u8 *src, u8 *dest, u32 size) { memcpy(dest, GbaXlat(src), size); }
static u32 VerifySram(const u8 *src, u8 *dest, u32 size)
{
    const u8 *d = dest;
    while (size--) { if (*d++ != *src++) return (u32)(uintptr_t)(d - 1); }
    return 0;
}

void (*ReadSramFast)(const u8 *src, u8 *dest, u32 size) = ReadSram;
u32 (*VerifySramFast)(const u8 *src, u8 *dest, u32 size) = VerifySram;

void WriteSramFast(const u8 *src, u8 *dest, u32 size)
{
    memcpy(dest, src, size);
    PortSaveMarkDirty();
}

void SetSramFastFunc(void) { ReadSramFast = ReadSram; VerifySramFast = VerifySram; }

u32 WriteAndVerifySramFast(const u8 *src, u8 *dest, u32 size)
{
    WriteSramFast(src, dest, size);
    return 0;
}
