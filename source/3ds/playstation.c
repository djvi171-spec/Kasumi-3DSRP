#include "playstation.h"

#include <3ds.h>
#include <citro3d.h>

#include "audio_output.h"
#include "gallery.h"
#include "game_art.h"
#include "menu_audio.h"
#include "queue_alert.h"
#include "sfx.h"
#include "ui_3ds.h"

int playstation_open(void)
{
    /* Wait for the last hub frame before releasing textures or switching
     * the lower LCD to the CPU-drawn RGB565 menus. Keep the existing top
     * render target, Citro2D, APT, and socket service alive throughout. */
    if (!C3D_FrameBegin(0)) return PLAYSTATION_ERROR;
    ui_begin_top();
    C3D_FrameEnd(0);
    game_art_pause(true);
    game_art_release();
    game_art_collect();
    game_art_collect();
    gallery_release();

    /* 3DSRP needs exclusive ownership of NDSP and its frame callback. */
    queue_alert_exit();
    audio_output_close();
    menu_audio_exit();
    sfx_exit();
    audio_system_exit();

    const GSPGPU_FramebufferFormat bottom = gfxGetScreenFormat(GFX_BOTTOM);
    gfxSetScreenFormat(GFX_BOTTOM, GSP_RGB565_OES);
    const int result = playstation_run();
    gfxSetScreenFormat(GFX_BOTTOM, bottom);
    if (result != PLAYSTATION_EXIT) {
        audio_system_init();
        menu_audio_start();
        sfx_init();
        game_art_pause(false);
    }
    return result;
}
