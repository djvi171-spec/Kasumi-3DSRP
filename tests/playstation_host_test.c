/* Run with python3 tests/run_playstation_test.py, which isolates all SD files. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "app_settings.h"
#include "console_store.h"
#include "zoom_controls.h"

static void test_pairings(void)
{
    PairRecord ps4 = {
        .address = "192.168.1.4", .identity = "020000000004", .nickname = "PS4",
        .target = CHIAKI_TARGET_PS4_10, .mac = {2, 0, 0, 0, 0, 4}
    };
    PairRecord ps5 = {
        .address = "192.168.1.5", .identity = "020000000005", .nickname = "PS5",
        .target = CHIAKI_TARGET_PS5_1, .mac = {2, 0, 0, 0, 0, 5}, .key_type = 2
    };
    assert(cfg_decode_account("AAECAwQFBgc=", ps4.account));
    assert(cfg_decode_account("0001020304050607", ps5.account));
    assert(!memcmp(ps4.account, ps5.account, sizeof(ps4.account)));
    assert(!cfg_decode_account("AAECAwQFBgc", ps5.account));

    ConsoleStore db = {0};
    assert(console_store_load(RP_CONSOLES_FILE, &db) == STORE_MISSING);
    assert(console_store_add(&db, &ps4));
    assert(console_store_add(&db, &ps5));
    assert(!console_store_add(&db, &ps4));
    assert(console_store_save(RP_CONSOLES_FILE, &db));
    console_store_free(&db);

    /* Reopen after an interrupted save with only the last backup on disk. */
    assert(rename(RP_CONSOLES_FILE, RP_CONSOLES_FILE ".bak") == 0);
    assert(console_store_load(RP_CONSOLES_FILE, &db) == STORE_OK);
    assert(db.count == 2 && db.selected == 1);
    assert(db.records[0].target == ps4.target && db.records[1].target == ps5.target);
    assert(!memcmp(db.records[1].account, ps5.account, sizeof(ps5.account)));
    assert(!strcmp(db.records[0].address, ps4.address));

    /* A failed read must leave the in-memory selection intact. */
    assert(store_atomic_write(RP_CONSOLES_FILE, "short", 5));
    assert(console_store_load(RP_CONSOLES_FILE, &db) == STORE_INVALID);
    assert(db.count == 2 && db.selected == 1);
    console_store_free(&db);
}

static void test_controls(void)
{
    AppSettings settings;
    app_settings_defaults(&settings);
    assert(app_settings_cycle(&settings, APP_SETTING_BOTTOM_VIEW, 1));
    assert(app_settings_save(RP_ROOT "settings.bin", &settings));
    assert(app_settings_load(RP_ROOT "settings.bin", &settings) == STORE_OK);
    assert(settings.bottom_view == APP_BOTTOM_HUD && settings.fps == 30);

    /* Each preset must round-trip without resetting unrelated preferences. */
    for(unsigned r=0;r<2;r++) {
        for(unsigned f=0;f<2;f++) {
            assert(app_settings_save(RP_ROOT "kasumi-settings.bin",&settings));
            AppSettings loaded;
            assert(app_settings_load(RP_ROOT "kasumi-settings.bin",&loaded)==STORE_OK);
            assert(loaded.bottom_view==APP_BOTTOM_HUD && !loaded.migration_pending);
            assert(loaded.resolution==(r ? APP_RESOLUTION_540P : APP_RESOLUTION_360P));
            assert(loaded.fps==(f ? 60 : 30));
            assert(app_settings_cycle(&settings,APP_SETTING_FPS,-1));
        }
        assert(app_settings_cycle(&settings,APP_SETTING_RESOLUTION,1));
    }
    settings.resolution=APP_RESOLUTION_480P;
    assert(!app_settings_valid(&settings));
    settings.resolution=APP_RESOLUTION_360P;
    settings.fps=45;
    assert(!app_settings_valid(&settings));

    Input3dsSnapshot input = {.held = RP_INPUT_START | RP_INPUT_SELECT | RP_INPUT_B};
    Input3dsTouchCapture touch = {0};
    ChiakiControllerState state;
    input_3ds_map(&input, &touch, &state);
    assert(state.buttons == CHIAKI_CONTROLLER_BUTTON_CROSS);

    ZoomControls controls;
    zoom_controls_init(&controls);
    input.held = RP_INPUT_START;
    ZoomControlResult result = zoom_controls_update(&controls, &input, 0, 640, 360);
    assert(result.open_session && result.reset_touch && !result.forward);
    /* Resuming must consume the selection button until the user releases it. */
    zoom_controls_rearm(&controls);
    input.held = RP_INPUT_A;
    assert(!zoom_controls_update(&controls, &input, 16, 640, 360).forward);
    input.held = 0;
    assert(!zoom_controls_update(&controls, &input, 32, 640, 360).forward);
    input.held = RP_INPUT_A;
    assert(zoom_controls_update(&controls, &input, 48, 640, 360).forward);
    input.held = RP_INPUT_SELECT;
    assert(zoom_controls_update(&controls, &input, 64, 640, 360).entered);
    zoom_controls_reset_session(&controls);
    assert(controls.mode == ZOOM_GAMEPLAY && !controls.previous_held);
}

int main(void)
{
    test_pairings();
    test_controls();
    puts("PlayStation pairing storage, settings and controller tests passed.");
    return 0;
}
