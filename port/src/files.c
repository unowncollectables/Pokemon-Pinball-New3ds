// File writes that must not hold up a frame: one at a time, handed to a helper thread of the platform.
#include <string.h>
#include "port.h"

static u8 sBuf[0x8000];
static char sName[32];
static size_t sSize;
static int *sResult;
static volatile int sOk;
static int sBusy;

static void Job(void *arg)
{
    (void)arg;
    sOk = PlatFileWrite(sName, sBuf, sSize) == (int)sSize;
}

static void Finish(void)
{
    sBusy = 0;
    if (sResult) *sResult = sOk ? 1 : -1;
    sResult = NULL;
}

// Starts writing a copy of buf. Returns 0 (and does nothing) while another write is under way. *result, when given,
// becomes 1 or -1 once the write has worked or failed (seen at the next PortFileTick or PortFileSync).
int PortFileBg(const char *name, const void *buf, size_t size, int *result)
{
    if (sBusy || size > sizeof sBuf) return 0;
    strncpy(sName, name, sizeof sName - 1);
    memcpy(sBuf, buf, size);
    sSize = size;
    sResult = result;
    if (result) *result = 0;
    sBusy = 1;
    if (!PlatBgStart(Job, NULL)) { Job(NULL); Finish(); }
    return 1;
}

void PortFileTick(void) { if (sBusy && PlatBgDone()) Finish(); }

void PortFileSync(void)
{
    if (!sBusy) return;
    PlatBgWait();
    Finish();
}
