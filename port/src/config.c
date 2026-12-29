// The port's settings, kept in settings.cfg on the SD card as "name=value" lines.
// Older builds kept three of them in view.cfg; that file is read once when settings.cfg does not exist yet.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "port.h"

PortConfig gCfg = { .battery = 1, .depth = 1 };
int gPortSkipIntro = 1;
int gPortExtras;

static const struct { const char *name; int *value; int max; } sItem[] = {
    { "view", &gPortView, 1 }, { "seam", &gPortSeam, 24 }, { "menus_sharp", &gPortMenuSharp, 1 },
    { "controls", &gCfg.controls, 1 }, { "circle", &gCfg.circle, 1 }, { "touch", &gCfg.touch, 1 },
    { "depth", &gCfg.depth, 2 }, { "fps", &gCfg.fps, 1 }, { "battery", &gCfg.battery, 2 },
    { "skip_intro", &gPortSkipIntro, 1 }, { "extras", &gPortExtras, 15 },
};
#define N_ITEM (sizeof sItem / sizeof sItem[0])

static int sPending;                   // a change waits to be written
static u32 sSaveAt;

void PortConfigLoad(void)
{
    static char text[1024];
    int n = PlatFileRead("settings.cfg", text, sizeof text - 1);
    if (n <= 0) {
        char v[3] = { 0, 0, 0 };
        n = PlatFileRead("view.cfg", v, 3);
        if (n >= 1) gPortView = v[0] == '1';
        if (n >= 2 && v[1] >= 'A' && v[1] <= 'A' + 24) gPortSeam = v[1] - 'A';
        if (n >= 3) gPortMenuSharp = v[2] == 'S';
        return;
    }
    text[n] = 0;
    for (char *line = strtok(text, "\r\n"); line; line = strtok(NULL, "\r\n")) {
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        for (unsigned i = 0; i < N_ITEM; i++)
            if (!strcmp(line, sItem[i].name)) {
                int v = atoi(eq + 1);
                if (v >= 0 && v <= sItem[i].max) *sItem[i].value = v;
            }
    }
}

static int Write(char *text, size_t cap)
{
    int n = 0;
    for (unsigned i = 0; i < N_ITEM; i++) n += snprintf(text + n, cap - n, "%s=%d\n", sItem[i].name, *sItem[i].value);
    return n;
}

// Written once the buttons have rested for a second and a half.
void PortConfigChanged(void) { sPending = 1; sSaveAt = gPortFrame + 90; }

void PortConfigTick(void)
{
    if (!sPending || (s32)(gPortFrame - sSaveAt) < 0) return;
    static char text[512];
    if (PortFileBg("settings.cfg", text, Write(text, sizeof text), NULL)) sPending = 0;
}

void PortConfigFlushNow(void)
{
    if (!sPending) return;
    char text[512];
    sPending = 0;
    PlatFileWrite("settings.cfg", text, Write(text, sizeof text));
}
