// Drawing helpers of layout.c for the settings panel. Images are row-major RGB565, w pixels wide, 240 rows.
#ifndef UI_H
#define UI_H
#include "port.h"

u16  UiRgb(int r, int g, int b);
int  UiTextWidth(const char *s, int scale);
void UiText(u16 *img, int w, int x, int y, const char *s, int scale, u16 col);
void UiBar(u16 *img, int w, int x0, int y0, int bw, int bh, unsigned part, unsigned ghost, unsigned whole, u16 col);
void UiGem(u16 *img, int w, int cx, int cy, int field);
void UiNumber(char *out, unsigned v);
void UiScore(char *out, unsigned hi, unsigned lo);
void UiBattery(u16 *img, int w, int x, int y, int level, int charging, int blink);   // 18 x 9
void UiPanelBackdrop(void);            // the menu backdrop with its neon frame and the build number, on the bottom screen
u16 *UiBottom(void);                   // the bottom screen's image, 320 wide
#endif
