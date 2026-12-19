#ifndef THREEDSRP_UI_SKIN_H
#define THREEDSRP_UI_SKIN_H
#include <stdbool.h>
#include <stdint.h>
typedef enum { UI_SKIN_MENU,UI_SKIN_READY,UI_SKIN_SETTINGS,UI_SKIN_CONNECT,UI_SKIN_HELP,UI_SKIN_DENSE,UI_SKIN_CONSOLES } UiSkinKind;
/* Presentation only. Never handles input or settings. */
void ui_skin_begin(UiSkinKind kind,unsigned wifi,const char *resolution,unsigned fps);
void ui_skin_at(unsigned row,unsigned column);
void ui_skin_write(const char *text);
void ui_skin_item(unsigned row,bool selected);
void ui_skin_end(uint16_t *bottom);
void ui_skin_caption(uint16_t *bottom,unsigned row,const char *line);
int ui_skin_setting(int x,int y);
int ui_skin_action(int x,int y);
bool ui_skin_cancel(int x,int y);
/* Row-major 400x240 RGB565, valid until the next top redraw. */
const uint16_t *ui_skin_top(const char *model,const char *name,const char *status,
                            const char *detail,unsigned stage);
#endif
