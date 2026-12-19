#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <assert.h>
typedef struct { int dx,dy; } circlePosition;
typedef struct { int px,py; } touchPosition;
typedef struct { int x; } SwkbdState;
typedef int SwkbdButton;
typedef int Result;
#define SWKBD_BUTTON_CONFIRM 1
#define SWKBD_TYPE_NORMAL 0
#define GSP_SCREEN_WIDTH 240
#define GSP_SCREEN_HEIGHT_TOP 400
#define GSP_SCREEN_HEIGHT_BOTTOM 320
#define GFX_LEFT 0
#define GFX_TOP 0
#define GFX_BOTTOM 1
#define R_FAILED(x) ((x)<0)
#define R_SUCCEEDED(x) ((x)>=0)
enum { KEY_A=1, KEY_B=2, KEY_X=4, KEY_Y=8, KEY_DUP=16,KEY_UP=16, KEY_DDOWN=32, KEY_DOWN=32,KEY_DLEFT=64,KEY_LEFT=64,KEY_DRIGHT=128,KEY_RIGHT=128,KEY_L=256,KEY_R=512,KEY_ZL=1024,KEY_ZR=2048,KEY_TOUCH=4096,KEY_START=8192,KEY_SELECT=16384 };
void hidCircleRead(circlePosition *c);
void hidCstickRead(circlePosition *c);
void hidTouchRead(touchPosition *t);
void swkbdInit(SwkbdState *k,int a,int b,int len);
void swkbdSetHintText(SwkbdState *k,const char *s);
void swkbdSetInitialText(SwkbdState *k,const char *s);
SwkbdButton swkbdInputText(SwkbdState *k,char *out,int len);
uint8_t *gfxGetFramebuffer(int a,int b,void *c,void *d);
int GSPGPU_FlushDataCache(void *data,size_t bytes);
void gfxScreenSwapBuffers(int a,bool b);
void gspWaitForVBlank(void);
void svcSleepThread(long ns);
bool aptMainLoop(void);
uint32_t hidKeysDown(void);
uint32_t hidKeysHeld(void);
void hidScanInput(void);

#define SWKBD_TYPE_NUMPAD 1
#define SWKBD_FIXEDLEN 2
#define SWKBD_PASSWORD_HIDE_DELAY 2
static inline void swkbdSetValidation(SwkbdState *s,int mode,int flags,int digits) {
    assert(mode == SWKBD_FIXEDLEN);
}
static inline void swkbdSetPasswordMode(SwkbdState *s,int mode) {
    assert(mode == SWKBD_PASSWORD_HIDE_DELAY);
}
static inline unsigned osGetWifiStrength(void) { return 3; }
