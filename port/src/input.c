// From the console's buttons, circle pad and touch screen to the game's.
//
// NEW 3DS controls (the default): L / ZL and R / ZR are the flippers and the circle pad nudges the table. The game's own
// button settings (Options in the game) stay in force beside them, so the D-pad and A flip as well.
// ORIGINAL controls: every button is the GBA button of the same name, as the game's Options screen shows them.
#include "port.h"

int gPortPlayActions, gPortPlayKeysOff;
static u32 sWaitUp;                    // buttons that must be let go before the game sees them (they closed the panel)

void PortInputHold(void) { sWaitUp = ~0u; }

static void ToggleView(void)
{
    if (!LayoutViewSwitch()) gPortView ^= 1;      // on a table a short fade carries the switch and flips the view
    PortConfigChanged();
    LayoutMenuRefresh();
}

static void MenuTouch(int x, int y)
{
    if (y >= MENU_VIEW_TOP && y < MENU_VIEW_TOP + MENU_VIEW_HEIGHT) {
        if (x >= MENU_BUTTON_LEFT && x < MENU_VIEW_RIGHT) ToggleView();
        if (x >= MENU_SIZE_LEFT && x < MENU_BUTTON_RIGHT) { gPortMenuSharp ^= 1; PortConfigChanged(); LayoutMenuRefresh(); }
    }
    if (y >= MENU_SET_TOP && y < MENU_SET_TOP + MENU_SET_HEIGHT && x >= MENU_BUTTON_LEFT && x < MENU_BUTTON_RIGHT) PanelOpen();
}

// Touch flippers: the left part of the screen is the left flipper, the right part the right one and the strip between
// them both. While a ball waits on the plunger the whole screen is the plunger: hold to pull, let go to launch.
static int TouchActions(const PortPad *p, int chute)
{
    static int sPlunger;
    if (!p->touch) { sPlunger = 0; return 0; }
    if (p->down & PAD_TOUCH) sPlunger = chute;
    if (sPlunger) return 2;
    return p->tx < 130 ? 1 : p->tx >= 190 ? 2 : 3;
}

// Once per frame: the GBA buttons the game sees (KEYINPUT layout, 1 = pressed), and the port's own actions.
u16 PortInputFrame(const PortPad *p)
{
    int v[PORT_LIVE_N];
    PortGameLive(v);
    const int playing = v[PORT_LIVE_ON] && !v[PORT_LIVE_PAUSED];
    gPortPlayActions = gPortPlayKeysOff = 0;

    if (p->down & PAD_Y) ToggleView();
    // the settings panel: anywhere but in the middle of play, where a slip of the thumb must not stop the ball
    if ((p->down & PAD_X) && !playing) PanelOpen();
    if (LayoutMenuActive() && (p->down & PAD_TOUCH)) MenuTouch(p->tx, p->ty);
    if ((p->held & PAD_SELECT) && gPortView && v[PORT_LIVE_ON]) {   // table rows that hide behind the gap between the screens
        if ((p->down & PAD_UP) && gPortSeam < 24) { gPortSeam++; PortConfigChanged(); }
        if ((p->down & PAD_DOWN) && gPortSeam > 0) { gPortSeam--; PortConfigChanged(); }
    }

    sWaitUp &= p->held;
    const u32 k = p->held & ~sWaitUp;
    const int own = gCfg.controls == 0;
    u16 g = 0;
    if (k & PAD_A) g |= 1 << 0;
    if (k & PAD_B) g |= 1 << 1;
    if (k & PAD_SELECT) g |= 1 << 2;
    if (k & PAD_START) g |= 1 << 3;
    if (k & PAD_RIGHT) g |= 1 << 4;
    if (k & PAD_LEFT) g |= 1 << 5;
    if (k & PAD_UP) g |= 1 << 6;
    if (k & PAD_DOWN) g |= 1 << 7;
    u16 circle = 0;
    if (k & PAD_CRIGHT) circle |= 1 << 4;
    if (k & PAD_CLEFT) circle |= 1 << 5;
    if (k & PAD_CUP) circle |= 1 << 6;
    if (k & PAD_CDOWN) circle |= 1 << 7;
    if (own && playing) {
        if (k & (PAD_L | PAD_ZL)) gPortPlayActions |= 1;
        if (k & (PAD_R | PAD_ZR)) gPortPlayActions |= 2;
    } else {
        if (k & (PAD_R | PAD_ZR)) g |= 1 << 8;
        if (k & (PAD_L | PAD_ZL)) g |= 1 << 9;
    }
    if (own && playing && gCfg.circle == 0) {
        // it still moves the shop's and the roulette's cursors (D-pad), but not the flippers that share the D-pad
        gPortPlayKeysOff = circle & ~g;
        if (k & PAD_CLEFT) gPortPlayActions |= 1 << 2;
        else if (k & PAD_CRIGHT) gPortPlayActions |= 1 << 3;
        else if (k & PAD_CUP) gPortPlayActions |= 1 << 4;
    }
    if (playing && gCfg.touch) gPortPlayActions |= TouchActions(p, v[PORT_LIVE_CHUTE]);
    return g | circle;
}
