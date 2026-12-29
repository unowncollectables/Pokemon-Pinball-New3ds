// System events: the HOME Menu, closing the lid (sleep) and closing the software.
//
// Before the system takes over, anything still waiting to be written goes to the SD card, so a
// power-off from the HOME Menu or a flat battery in sleep loses nothing. Coming back, a table that
// was in play is paused the way a player would do it (one press of START), so the ball never rolls
// away while the player is still finding the buttons. Bonus stages are paused the same way.
#include "port.h"

#define RESUME_WINDOW 180              // frames after coming back in which a pause is still made (3 s)
#define PRESS_FRAMES 3                 // START is held this long, then released for as long, until the game shows the pause

static int sPauseFrames;               // > 0: frames left in which to pause the table
static int sPressed;                   // frames of the current press or release

void PortSystemSuspend(void)
{
    PortSaveFlushNow();
    PortConfigFlushNow();
    PortStatsFlushNow();
}

void PortSystemResume(void)
{
    int st = PortGamePauseState();
    if (st == 0 || st == 2) {
        sPauseFrames = RESUME_WINDOW;
        sPressed = 0;
        PlatLog("system: back from the HOME Menu or sleep, pausing the table");
    }
}

u16 PortSystemKeys(u16 keys)
{
    if (sPauseFrames <= 0) return keys;
    int st = PortGamePauseState();
    if (st == 1 || st < 0) {                       // paused now (by us or the player), or no table any more
        if (st == 1) PlatLog("system: table paused");
        sPauseFrames = 0;
        return keys;
    }
    sPauseFrames--;
    if (st == 2) { sPressed = 0; return keys & ~(1 << 3); }   // the game ignores START just now: wait, START released
    int phase = sPressed++ % (2 * PRESS_FRAMES);
    if (phase < PRESS_FRAMES) return keys | (1 << 3);        // START held
    return keys & ~(1 << 3);                                  // START released, so the next press is a new one
}
