/* Adapted from 3DSRP's New 3DS front end (AuroraStudios84). See COPYING.
 * Kasumi keeps its socket and graphics services running. Remote Play draws
 * into the existing RGB565 framebuffers while the hub is suspended. */
#include "playstation.h"
#include <3ds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <chiaki/time.h>
#include "app.h"
#include "rp_client.h"
#include "video_pipeline.h"
#include "mvd_sink.h"
#include "input_3ds.h"
#include "motion_3ds.h"
#include "zoom_controls.h"
#include "app_settings.h"
#include "settings_writer.h"
#include "help_content.h"
#include "console_store.h"
#include "ui_skin.h"
#include "touch_trail.h"
#include "text_wrap.h"
#include <stdarg.h>
#include <arpa/inet.h>

/* Leave the process-wide stdout/stderr devices alone. The 3DSRP skin
 * renders its own rows into the bottom screen's RGB565 back buffer. */
static void skin_printf(const char *format,...)
{
    char text[160];
    va_list args;
    va_start(args,format);
    vsnprintf(text,sizeof(text),format,args);
    va_end(args);
    ui_skin_write(text);
}

#define RP_SETTINGS_FILE RP_ROOT "kasumi-settings.bin"

typedef enum { UI_READY, UI_DISCOVERY, UI_CONNECTING, UI_STREAM, UI_STOPPING, UI_DONE, UI_FLUSHING } Phase;
typedef enum { MENU_NONE, MENU_SETTINGS, MENU_HUD_HOLD, MENU_CONSOLES, MENU_HELP, MENU_SESSION, MENU_CONFIRM, MENU_CONSOLE_REMOVE_CONFIRM } LocalMenu;
enum { SESSION_ITEM_COUNT=5 };
enum { SETTINGS_SIXAXIS=APP_SETTING_BACK, SETTINGS_BACK=APP_SETTING_COUNT, SETTINGS_COUNT=APP_SETTING_COUNT+1 };
static const char *const hud_hold_labels[]={"L","ZL","R","ZR","D-pad Up","D-pad Down","D-pad Left","D-pad Right","A","B","X","Y"};
static const uint16_t hud_hold_bits[]={RP_INPUT_L,RP_INPUT_ZL,RP_INPUT_R,RP_INPUT_ZR,
    RP_INPUT_DPAD_UP,RP_INPUT_DPAD_DOWN,RP_INPUT_DPAD_LEFT,RP_INPUT_DPAD_RIGHT,
    RP_INPUT_A,RP_INPUT_B,RP_INPUT_X,RP_INPUT_Y};

/* One invocation at a time on Kasumi's main thread. No controller,
 * settings-writer or shutdown state survives a return to the hub. */
static struct {
    RpClient *client;
    VideoPipeline *video;
    Phase phase;
    uint32_t attempt, attempt_since, phase_since;
    bool exit_requested, cleanup_started, exit_after_disconnect;
    bool top_flush_pending,bottom_flush_pending;
    char status[160];
    char attempt_failure[96];
    Input3dsTouchCapture touch_capture;
    TouchTrail touch_trail;
    ChiakiControllerState last_controller;
    bool controller_valid;
    bool options_pulse_active;
    uint32_t options_pulse_started;
    ZoomControls zoom_controls;
    AppSettings app_settings;
    ConsoleStore consoles;
    char console_notice[120];
    unsigned console_scroll, console_remove_index;
    char pairing_ip[64], pairing_pin[9];
    uint8_t pairing_account[8];
    bool pairing_flow, pairing_wait_pin;
    LocalMenu local_menu, help_parent, confirm_parent;
    bool sixaxis_enabled;
    bool confirm_exit, controller_view;
    LocalMenu settings_parent;
    bool rest_mode_requested, rest_mode_queue_failed;
    bool rest_mode_action_pending, rest_mode_exit_after_action;
    unsigned menu_row, ready_row, help_page;
    AppSettings settings_draft;
    char recovery_notice[80];
    unsigned settings_row;
    unsigned hud_hold_row;
    char settings_notice[80];
    bool live_active;
    bool zoom_settings_pending;
    uint32_t zoom_settings_changed_at;
    SettingsWriter *settings_writer;
    uint32_t zoom_save_revision, menu_save_revision;
    bool menu_save_has_crops;
} rp;

#define TOP_FRAMEBUFFER_BYTES (GSP_SCREEN_WIDTH * GSP_SCREEN_HEIGHT_TOP * 2u)
#define BOTTOM_FRAMEBUFFER_BYTES (GSP_SCREEN_WIDTH * GSP_SCREEN_HEIGHT_BOTTOM * 2u)

static Input3dsSnapshot sample_input(uint32_t held)
{
    Input3dsSnapshot snapshot={0};
    circlePosition circle={0},cstick={0};
    touchPosition touch={0};
    snapshot.motion=true;
    snapshot.held=((held&KEY_A)?RP_INPUT_A:0)|((held&KEY_B)?RP_INPUT_B:0)|
        ((held&KEY_X)?RP_INPUT_X:0)|((held&KEY_Y)?RP_INPUT_Y:0)|
        ((held&KEY_DUP)?RP_INPUT_DPAD_UP:0)|((held&KEY_DDOWN)?RP_INPUT_DPAD_DOWN:0)|
        ((held&KEY_DLEFT)?RP_INPUT_DPAD_LEFT:0)|((held&KEY_DRIGHT)?RP_INPUT_DPAD_RIGHT:0)|
        ((held&KEY_L)?RP_INPUT_L:0)|((held&KEY_R)?RP_INPUT_R:0)|
        ((held&KEY_ZL)?RP_INPUT_ZL:0)|((held&KEY_ZR)?RP_INPUT_ZR:0)|
        ((held&KEY_START)?RP_INPUT_START:0)|((held&KEY_SELECT)?RP_INPUT_SELECT:0);
    hidCircleRead(&circle); hidCstickRead(&cstick);
    snapshot.circle_x=circle.dx; snapshot.circle_y=circle.dy;
    snapshot.cstick_x=cstick.dx; snapshot.cstick_y=cstick.dy;
    snapshot.touch_down=(held&KEY_TOUCH)!=0;
    if(snapshot.touch_down) { hidTouchRead(&touch); snapshot.touch_x=touch.px; snapshot.touch_y=touch.py; }
    return snapshot;
}

static void submit_controller(const Input3dsSnapshot *snapshot)
{
    ChiakiControllerState current;
    input_3ds_map(snapshot,&rp.touch_capture,&current);
    if(snapshot->motion) motion_3ds_apply_current(&current);
    if(rp.controller_valid && chiaki_controller_state_equals(&current,&rp.last_controller)) return;
    if(rp_set_controller(rp.client,&current)) {
        rp.last_controller=current; rp.controller_valid=true;
    }
}

static void release_options_pulse(void)
{
    if(!rp.options_pulse_active) return;
    rp.options_pulse_active=false;
    Input3dsSnapshot neutral={0};
    submit_controller(&neutral);
}

static void push_options_button(void)
{
    ChiakiControllerState state;
    chiaki_controller_state_set_idle(&state);
    state.buttons=CHIAKI_CONTROLLER_BUTTON_OPTIONS;
    if(rp_set_controller(rp.client,&state)) {
        rp.last_controller=state;
        rp.controller_valid=true;
        rp.options_pulse_active=true;
        rp.options_pulse_started=(uint32_t)chiaki_time_now_monotonic_ms();
    }
}

/* Subtle touch affordances composited over the HUD crop. The framebuffer is
 * column-major and vertically reversed, matching zoom_render_frame(). */
static uint16_t blend_white(uint16_t pixel,unsigned opacity)
{
    unsigned r=(pixel>>11)&31u,g=(pixel>>5)&63u,b=pixel&31u;
    r+=(31u-r)*opacity/255u; g+=(63u-g)*opacity/255u; b+=(31u-b)*opacity/255u;
    return (uint16_t)((r<<11)|(g<<5)|b);
}
static void hud_touch_pixel(uint16_t *fb,unsigned x,unsigned y,unsigned opacity)
{
    if(x<320 && y<240) { unsigned i=x*240u+239u-y; fb[i]=blend_white(fb[i],opacity); }
}
static void hud_touch_line(uint16_t *fb,unsigned x0,unsigned y0,unsigned x1,unsigned y1)
{
    if(x0==x1) for(unsigned y=y0;y<=y1;y++) hud_touch_pixel(fb,x0,y,72);
    else for(unsigned x=x0;x<=x1;x++) hud_touch_pixel(fb,x,y0,72);
}
static const uint8_t *hud_glyph(char c)
{
    static const char letters[]="SHAREPTIONL3CUDBK";
    static const uint8_t rows[][7]={
        {14,17,16,14,1,17,14},       /* S */
        {17,17,17,31,17,17,17},      /* H */
        {14,17,17,31,17,17,17},      /* A */
        {30,17,17,30,20,18,17},      /* R */
        {31,16,16,30,16,16,31},      /* E */
        {30,17,17,30,16,16,16},      /* P */
        {31,4,4,4,4,4,4},            /* T */
        {14,4,4,4,4,4,14},           /* I */
        {14,17,17,17,17,17,14},      /* O */
        {17,25,25,21,19,19,17},      /* N */
        {16,16,16,16,16,16,31},      /* L */
        {30,1,1,14,1,1,30},          /* 3 */
        {14,17,16,16,16,17,14},      /* C */
        {17,17,17,17,17,17,14},      /* U */
        {30,17,17,17,17,17,30},      /* D */
        {30,17,17,30,17,17,30},      /* B */
        {17,18,20,24,20,18,17}       /* K */
    };
    for(unsigned i=0;i<sizeof(letters)-1;i++) if(letters[i]==c) return rows[i];
    return NULL;
}
static void hud_touch_text(uint16_t *fb,const char *text,unsigned center,unsigned y,unsigned scale)
{
    unsigned n=(unsigned)strlen(text),step=6u*scale;
    unsigned left=center-(n*step-scale)/2u;
    for(unsigned i=0;i<n;i++) {
        const uint8_t *glyph=hud_glyph(text[i]); if(!glyph) continue;
        for(unsigned gy=0;gy<7;gy++) for(unsigned gx=0;gx<5;gx++)
            if(glyph[gy]&(1u<<(4u-gx)))
                for(unsigned sy=0;sy<scale;sy++) for(unsigned sx=0;sx<scale;sx++)
                    hud_touch_pixel(fb,left+i*step+gx*scale+sx,y+gy*scale+sy,176);
    }
}
static void draw_hud_touch_overlay(uint16_t *fb)
{
    hud_touch_line(fb,0,0,319,0); hud_touch_line(fb,0,79,319,79);
    hud_touch_line(fb,0,0,0,239); hud_touch_line(fb,106,0,106,239);
    hud_touch_line(fb,212,0,212,239); hud_touch_line(fb,319,0,319,239);
    hud_touch_line(fb,0,239,319,239);
    hud_touch_text(fb,"SHARE",53,38,1); hud_touch_text(fb,"PS",159,38,1);
    hud_touch_text(fb,"OPTION",266,38,1);
    hud_touch_line(fb,107,159,212,159);
    hud_touch_text(fb,"L3",53,157,1);
    hud_touch_text(fb,"PAD",159,116,1);
    hud_touch_text(fb,"CLICK",159,196,1);
    hud_touch_text(fb,"R3",266,157,1);
}
static void draw_touchpad_view(uint16_t *fb)
{
    hud_touch_line(fb,0,0,319,0); hud_touch_line(fb,0,0,0,239);
    hud_touch_line(fb,319,0,319,239); hud_touch_line(fb,0,239,319,239);
    hud_touch_line(fb,0,INPUT_3DS_TOUCHPAD_HEIGHT-1,319,INPUT_3DS_TOUCHPAD_HEIGHT-1);
    hud_touch_line(fb,INPUT_3DS_TOUCHPAD_BACK_X,INPUT_3DS_TOUCHPAD_HEIGHT,
        INPUT_3DS_TOUCHPAD_BACK_X,239);
    hud_touch_line(fb,INPUT_3DS_TOUCHPAD_EDGE_WIDTH,0,INPUT_3DS_TOUCHPAD_EDGE_WIDTH,199);
    hud_touch_line(fb,320-INPUT_3DS_TOUCHPAD_EDGE_WIDTH,0,320-INPUT_3DS_TOUCHPAD_EDGE_WIDTH,199);
    hud_touch_text(fb,"LEFT",20,88,1);
    hud_touch_text(fb,"CLICK",20,104,1);
    hud_touch_text(fb,"RIGHT",300,88,1);
    hud_touch_text(fb,"CLICK",300,104,1);
    hud_touch_text(fb,"TOUCHPAD",159,96,1);
    hud_touch_text(fb,"CLICK",119,216,1);
    hud_touch_text(fb,"BACK",279,216,1);
    touch_trail_draw(&rp.touch_trail,fb,(uint32_t)chiaki_time_now_monotonic_ms());
}
static void draw_controller_view(void)
{
    uint16_t *fb=(uint16_t *)gfxGetFramebuffer(GFX_BOTTOM,GFX_LEFT,NULL,NULL);
    memset(fb,0,ZOOM_BOTTOM_PIXELS*sizeof(uint16_t));
    if(rp.touch_capture.touchpad_mode) draw_touchpad_view(fb);
    else if(rp.app_settings.touch_grid) draw_hud_touch_overlay(fb);
}
static void draw_wrapped(unsigned row,unsigned last_row,const char *text)
{
    char line[40];
    while(row<=last_row && text_wrap_line(&text,line,39)) {
        ui_skin_at(row++,0);
        ui_skin_write(line);
    }
}

static bool save_zoom_settings(void)
{
    if(!rp.zoom_settings_pending) return true;
    rp.app_settings.reading_view=rp.zoom_controls.reading;
    rp.app_settings.hud_view=rp.zoom_controls.saved;
    uint32_t revision=settings_writer_submit(rp.settings_writer,&rp.app_settings);
    if(!revision) {
        rp.zoom_settings_changed_at=(uint32_t)chiaki_time_now_monotonic_ms();
        snprintf(rp.recovery_notice,sizeof(rp.recovery_notice),"Magnifier positions could not be saved.");
        return false;
    }
    rp.zoom_save_revision=revision;
    rp.zoom_settings_pending=false;
    return true;
}

static void poll_settings_saves(void)
{
    /* Normal gameplay has no settings work: avoid taking the writer mutex
     * on every UI iteration when no save completion is outstanding. */
    if(!rp.menu_save_revision && !rp.zoom_save_revision) return;
    SettingsWriteStatus saved=settings_writer_status(rp.settings_writer);
    if(rp.menu_save_revision && saved.completed>=rp.menu_save_revision) {
        if(saved.persisted>=rp.menu_save_revision) {
            rp.app_settings.migration_pending=rp.settings_draft.migration_pending=false;
            rp.recovery_notice[0]='\0';
            rp.settings_notice[0]='\0';
        } else {
            snprintf(rp.settings_notice,sizeof(rp.settings_notice),"Save failed. Change it again to retry.");
            if(rp.menu_save_has_crops) {
                rp.zoom_settings_pending=true;
                rp.zoom_settings_changed_at=(uint32_t)chiaki_time_now_monotonic_ms();
            }
        }
        rp.menu_save_revision=0;
    }
    if(rp.zoom_save_revision && saved.completed>=rp.zoom_save_revision) {
        if(saved.persisted>=rp.zoom_save_revision) {
            rp.app_settings.migration_pending=false;
            if(!strncmp(rp.recovery_notice,"Magnifier positions",19)) rp.recovery_notice[0]='\0';
        } else if(saved.requested==rp.zoom_save_revision) {
            if(!rp.zoom_settings_pending) rp.zoom_settings_changed_at=(uint32_t)chiaki_time_now_monotonic_ms();
            rp.zoom_settings_pending=true;
            snprintf(rp.recovery_notice,sizeof(rp.recovery_notice),"Magnifier positions could not be saved.");
        }
        rp.zoom_save_revision=0;
    }
}

static void set_phase(Phase next)
{
    if(rp.phase==UI_STREAM && next!=UI_STREAM) {
        (void)save_zoom_settings();
        zoom_controls_reset_session(&rp.zoom_controls);
        input_3ds_reset_capture(&rp.touch_capture);
    }
    if(next==UI_FLUSHING) {
        if(rp.zoom_settings_pending && !rp.menu_save_revision) (void)save_zoom_settings();
        settings_writer_stop(rp.settings_writer);
    }

    rp.phase=next;
    rp.phase_since=(uint32_t)chiaki_time_now_monotonic_ms();
}

static void remember_failure(const char *message)
{
    if(!rp.attempt_failure[0]) snprintf(rp.attempt_failure,sizeof(rp.attempt_failure),"%s",message);
}

static void remember_client_failure(RpState state)
{
    RpError error=rp_error(rp.client);
    bool direct=!rp.pairing_flow && rp.consoles.count && console_address_is_public(rp.consoles.records[rp.consoles.selected].address);
    if(direct && (error==RP_ERROR_TIMEOUT || error==RP_ERROR_NETWORK))
        remember_failure("Internet session failed. Check address, forwarding and that console is awake.");
    else if(error==RP_ERROR_WAKE_TIMEOUT) remember_failure("Console did not wake. Check Rest Mode network settings.");
    else if(error==RP_ERROR_WAKE) remember_failure("Could not send the console wake request. Check Wi-Fi.");
    else if(error==RP_ERROR_WAKE_CREDENTIAL) remember_failure("Saved pairing cannot wake console. Turn it on manually.");
    else if(state==RP_STANDBY) remember_failure("Console is in standby.");
    else if(state==RP_WRONG_CONSOLE || error==RP_ERROR_IDENTITY)
        remember_failure("Console identity did not match.");
    else if(error==RP_ERROR_TIMEOUT && rp.phase==UI_DISCOVERY)
        remember_failure("Discovery timed out.");
    else if(error==RP_ERROR_TIMEOUT) remember_failure("Session connection timed out.");
    else if(error==RP_ERROR_BUSY) remember_failure("Remote Play is already in use.");
    else if(error==RP_ERROR_NETWORK && rp.phase==UI_DISCOVERY)
        remember_failure(rp.pairing_flow ? "Discovery network error." : "Console connection failed. Check address and network.");
    else if(error==RP_ERROR_NETWORK) remember_failure("Console session connection failed.");
    else if(error==RP_ERROR_UNSUPPORTED) remember_failure("This build supports PS4 system software 8.0 or newer.");
    else if(rp.pairing_flow && error==RP_ERROR_ACCOUNT)
        remember_failure("Console rejected the Account ID. Check it and use the ID for the console user you want.");
    else if(rp.pairing_flow && error==RP_ERROR_CODE)
        remember_failure("Console rejected the code. Reopen Remote Play and enter a fresh 8-digit code.");
    else if(rp.pairing_flow)
        remember_failure("Pairing failed. Check IP and Account ID, then reopen Remote Play for a fresh code.");
    else if(error==RP_ERROR_PROTOCOL && rp.phase==UI_DISCOVERY)
        remember_failure("Discovery failed.");
    else if(error==RP_ERROR_PROTOCOL) remember_failure("Console session protocol failed.");
    else if(error==RP_ERROR_LOGIN) remember_failure("Console rejected the login passcode.");
    else remember_failure("Console session failed.");
}

static bool video_sample(uint8_t *buffer,size_t size,unsigned width,unsigned height,int32_t lost,void *user)
{
    return video_pipeline_push(user,buffer,size,width,height,lost);
}

static void request_stop(bool exiting,uint32_t reason)
{
    (void)reason;
    release_options_pulse();
    if(rp.pairing_flow) { secret_clear(rp.pairing_pin,sizeof(rp.pairing_pin)); secret_clear(rp.pairing_account,sizeof(rp.pairing_account)); rp.pairing_flow=false; rp.pairing_wait_pin=false; }

    rp.local_menu=MENU_NONE;

    rp.exit_requested |= exiting;
    if(rp.phase==UI_STOPPING || rp.phase==UI_FLUSHING) {
        return;
    }

    if(!rp.live_active && (rp.phase==UI_READY || rp.phase==UI_DONE)) {
        set_phase(UI_FLUSHING);

        return;
    }
    rp.cleanup_started=false;

    /* Atomic admission close and decoder cancellation only: no network mutex
     * or wait is permitted on the UI stop path. */
    video_pipeline_stop(rp.video);
    if(rp.live_active) rp.cleanup_started=rp_request_stop(rp.client);
    set_phase(UI_STOPPING);
}

/* Leave a live session through the same completed-disconnect state used by
 * the in-app Disconnect action. Only after that returns to UI_DONE do we
 * start the separate return to the Kasumi hub. */
static void request_app_exit(uint32_t reason)
{
    if(rp.exit_after_disconnect) return;
    if(rp.live_active) {
        rp.exit_after_disconnect=true;
        if(rp.phase!=UI_STOPPING && rp.phase!=UI_FLUSHING) request_stop(false,2);
    } else request_stop(true,reason);
}

static bool media_join(void *user)
{
    return video_pipeline_join(user);
}

static void start_attempt(void)
{
    /* An unsuccessful Add console may have changed the discovery target.
     * Always restore the selected address and identity before connecting. */
    if(rp.consoles.count && !rp_load_record(rp.client,&rp.consoles.records[rp.consoles.selected])) {
        snprintf(rp.status,sizeof(rp.status),"Could not load the selected pairing.");
        return;
    }
    if(!rp_has_pair(rp.client)) {
        rp.local_menu=MENU_CONSOLES;
        rp.menu_row=0;
        snprintf(rp.status,sizeof(rp.status),"No saved console. Choose Add console to register one.");
        return;
    }
    if(!rp_set_stream_settings(rp.client,&rp.app_settings)) {
        snprintf(rp.status,sizeof(rp.status),"Stream settings unavailable; try after stopping.");
        return;
    }
    rp.attempt_failure[0]='\0';
    rp.rest_mode_requested=false;
    rp.rest_mode_queue_failed=false;
    rp.rest_mode_action_pending=false;
    rp.rest_mode_exit_after_action=false;
    ++rp.attempt;
    input_3ds_reset_capture(&rp.touch_capture);
    rp.controller_valid=false;

    rp.attempt_since=(uint32_t)chiaki_time_now_monotonic_ms();
    rp.attempt_failure[0]='\0';
    rp.live_active=true;
    if(!video_pipeline_start(rp.video)) {
        remember_failure("Video worker could not start.");
        snprintf(rp.status,sizeof(rp.status),"Video worker unavailable. START returns to Kasumi.");
        request_stop(false,4);
        return;
    }
    set_phase(UI_DISCOVERY);
    if(RP_ATTEMPT_MS)
        snprintf(rp.status,sizeof(rp.status),"Discovering selected console.\nSession limit: %u seconds.",RP_ATTEMPT_MS/1000);
    else
        snprintf(rp.status,sizeof(rp.status),"Discovering selected console.\nDiscovery waits up to 5 seconds.");
    if(!rp_start_attempt(rp.client)) {
        remember_client_failure(rp_state(rp.client));
        request_stop(false,4);
    }
}

static void menu_item(unsigned row,unsigned index,const char *label,unsigned selected)
{
    ui_skin_item(row,index==selected);
    ui_skin_at(row,0); skin_printf("%c %.37s",index==selected ? '>' : ' ',label);
}
static void open_settings(LocalMenu parent)
{
    rp.settings_parent=parent; rp.settings_draft=rp.app_settings; rp.settings_row=0; rp.settings_notice[0]='\0';
    rp.local_menu=MENU_SETTINGS;
}
static void save_settings_change(void)
{
    rp.settings_draft.reading_view=rp.app_settings.reading_view;
    rp.settings_draft.hud_view=rp.app_settings.hud_view;
    rp.app_settings=rp.settings_draft;
    rp.controller_view=rp.app_settings.bottom_view!=APP_BOTTOM_HUD;
    rp.menu_save_has_crops=rp.zoom_settings_pending || rp.zoom_save_revision;
    rp.menu_save_revision=settings_writer_submit(rp.settings_writer,&rp.app_settings);
    if(rp.menu_save_revision) {
        rp.zoom_settings_pending=false;
        rp.settings_notice[0]='\0';
    } else snprintf(rp.settings_notice,sizeof(rp.settings_notice),"Temporary change. Save unavailable.");
}
static void open_help(LocalMenu parent)
{
    rp.help_parent=parent; rp.help_page=0; rp.local_menu=MENU_HELP;
}
static void open_confirmation(bool exiting,LocalMenu parent)
{
    rp.confirm_exit=exiting; rp.confirm_parent=parent;
    rp.local_menu=MENU_CONFIRM; rp.menu_row=0; /* Cancel always starts focused. */
}
static bool text_entry(const char *hint,char *out,size_t size)
{
    SwkbdState keyboard; swkbdInit(&keyboard,SWKBD_TYPE_NORMAL,2,(int)size-1);
    swkbdSetHintText(&keyboard,hint);
    if(out[0]) swkbdSetInitialText(&keyboard,out);
    SwkbdButton button=swkbdInputText(&keyboard,out,(int)size);
    return button==SWKBD_BUTTON_CONFIRM && out[0];
}
/* The temporary link code and optional console login passcode never
 * become keyboard suggestions or prefilled values on a later attempt. */
static bool read_code(const char *hint, char *out, size_t size)
{
    SwkbdState keyboard;
    swkbdInit(&keyboard, SWKBD_TYPE_NUMPAD, 2, (int)size - 1);
    swkbdSetHintText(&keyboard, hint);
    swkbdSetValidation(&keyboard, SWKBD_FIXEDLEN, 0, 0);
    swkbdSetPasswordMode(&keyboard, SWKBD_PASSWORD_HIDE_DELAY);
    return swkbdInputText(&keyboard, out, size) == SWKBD_BUTTON_CONFIRM &&
           strlen(out) == size - 1 && strspn(out, "0123456789") == size - 1;
}

static bool begin_add_console(void)
{
    char account_text[32]={0};
    struct in_addr parsed;
    if(!text_entry("Console IPv4 address",rp.pairing_ip,sizeof(rp.pairing_ip)) ||
       inet_pton(AF_INET,rp.pairing_ip,&parsed)!=1) {
        snprintf(rp.status,sizeof(rp.status),"Canceled or invalid IPv4 address.");
        return false;
    }
    bool valid=text_entry("PSN account ID (Base64)",account_text,sizeof(account_text)) &&
               cfg_decode_account(account_text,rp.pairing_account);
    secret_clear(account_text,sizeof(account_text));
    if(!valid) {
        snprintf(rp.status,sizeof(rp.status),"Account ID was not accepted.");
        return false;
    }
    if(!read_code("8-digit Remote Play code",rp.pairing_pin,sizeof(rp.pairing_pin))) {
        secret_clear(rp.pairing_pin,sizeof(rp.pairing_pin));
        secret_clear(rp.pairing_account,sizeof(rp.pairing_account));
        snprintf(rp.status,sizeof(rp.status),"Pairing canceled. Use a fresh 8-digit code to retry.");
        return false;
    }
    rp.attempt_failure[0]=0;
    rp.attempt_since=(uint32_t)chiaki_time_now_monotonic_ms();
    rp.live_active=true;
    rp.pairing_flow=true;
    rp.pairing_wait_pin=false;
    set_phase(UI_DISCOVERY);
    rp.local_menu=MENU_NONE;
    if(!rp_set_pair_target(rp.client,rp.pairing_ip,NULL) || !rp_discover(rp.client)) {
        /* A failed first probe can already have a running discovery thread. */
        remember_failure("Could not start console discovery.");
        request_stop(false,4);
        return true;
    }
    snprintf(rp.status,sizeof(rp.status),"Finding console to pair...");
    return true;
}
static bool backup_consoles(ConsoleStore *backup)
{
    if(console_store_clone(backup,&rp.consoles)) return true;
    snprintf(rp.console_notice,sizeof(rp.console_notice),"Not enough memory to change addresses.");
    return false;
}
static void change_console_address(unsigned index,bool edit)
{
    char address[64]={0};
    rp.console_notice[0]=0;
    if(edit) snprintf(address,sizeof(address),"%s",rp.consoles.records[index].address);
    if(!text_entry(edit?"Edit console IPv4 address":"Additional console IPv4 address",address,sizeof(address))) return;
    ConsoleStore before={0};
    if(!backup_consoles(&before)) return;
    bool changed=edit?console_store_edit_address(&rp.consoles,index,address):console_store_add_address(&rp.consoles,index,address);
    if(changed && console_store_save(RP_CONSOLES_FILE,&rp.consoles)) {
        if(!edit || index==rp.consoles.selected) rp_load_record(rp.client,&rp.consoles.records[rp.consoles.selected]);
        if(!edit) rp.menu_row=rp.consoles.selected;
        rp.status[0]=0;
    } else {
        console_store_rollback(&rp.consoles,&before);
        snprintf(rp.console_notice,sizeof(rp.console_notice),"Address not saved: invalid, duplicate, memory or SD error.");
        snprintf(rp.status,sizeof(rp.status),"%s",rp.console_notice);
    }
    console_store_free(&before);
}
static void resume_game(void)
{
    if(rp.app_settings.push_options_on_menu) {
        release_options_pulse();
        push_options_button();
    }
    rp.local_menu=MENU_NONE;
    zoom_controls_rearm(&rp.zoom_controls);
    input_3ds_reset_capture(&rp.touch_capture);
}
static void update_local_menu(uint32_t pressed,const Input3dsSnapshot *snapshot)
{
    bool ready=rp.phase==UI_READY || rp.phase==UI_DONE;
    if(rp.local_menu==MENU_HUD_HOLD) {
        if(pressed & (KEY_B|KEY_START)) { rp.local_menu=MENU_SETTINGS; return; }
        if(pressed & KEY_UP) rp.hud_hold_row=(rp.hud_hold_row+12)%13;
        else if(pressed & KEY_DOWN) rp.hud_hold_row=(rp.hud_hold_row+1)%13;
        else if(pressed & (KEY_A|KEY_LEFT|KEY_RIGHT)) {
            if(rp.hud_hold_row==12) { if(pressed & KEY_A) rp.local_menu=MENU_SETTINGS; }
            else {
                if(rp.settings_draft.hud_hold_buttons==hud_hold_bits[rp.hud_hold_row]) {
                    snprintf(rp.settings_notice,sizeof(rp.settings_notice),"Keep one button ON; use Blank instead.");
                } else {
                    rp.settings_draft.hud_hold_buttons^=hud_hold_bits[rp.hud_hold_row];
                    save_settings_change();
                }
            }
        }
        return;
    }
    if(rp.local_menu==MENU_SETTINGS) {
        unsigned count=SETTINGS_COUNT;
        if(pressed==KEY_TOUCH) {
            touchPosition touch;
            hidTouchRead(&touch);
            int row=ui_skin_setting(touch.px,touch.py);
            if(row<0 || row>=SETTINGS_COUNT) return;
            rp.settings_row=(unsigned)row;
            pressed=KEY_A;
        }
        if(pressed & (KEY_B|KEY_START)) {
            rp.local_menu=rp.settings_parent;
            rp.menu_row=0; return;
        }
        if(pressed & KEY_UP) rp.settings_row=(rp.settings_row+count-1)%count;
        else if(pressed & KEY_DOWN) rp.settings_row=(rp.settings_row+1)%count;
        else if(rp.settings_row==SETTINGS_SIXAXIS && (pressed & (KEY_A|KEY_LEFT|KEY_RIGHT))) {
            rp.sixaxis_enabled=!rp.sixaxis_enabled;
            motion_3ds_poll(rp.sixaxis_enabled && rp.phase==UI_STREAM && rp_state(rp.client)==RP_CONNECTED);
        }
        else if((pressed & (KEY_LEFT|KEY_RIGHT)) ||
                ((pressed & KEY_A) && rp.settings_row!=SETTINGS_BACK &&
                 !(rp.settings_row==APP_SETTING_BOTTOM_VIEW && rp.settings_draft.bottom_view==APP_BOTTOM_HOLD_HUD))) {
            if(app_settings_cycle(&rp.settings_draft,rp.settings_row,(pressed & KEY_LEFT) ? -1 : 1)) {
                rp.settings_notice[0]='\0';
                save_settings_change();
                if(rp.settings_row==APP_SETTING_BOTTOM_VIEW && rp.settings_draft.bottom_view==APP_BOTTOM_HOLD_HUD) {
                    rp.hud_hold_row=0; rp.local_menu=MENU_HUD_HOLD;
                }
            }
        } else if(pressed & KEY_A) {
            if(rp.settings_row==SETTINGS_BACK) { rp.local_menu=rp.settings_parent; rp.menu_row=0; }
            else if(rp.settings_row==APP_SETTING_BOTTOM_VIEW && rp.settings_draft.bottom_view==APP_BOTTOM_HOLD_HUD) {
                rp.hud_hold_row=0; rp.local_menu=MENU_HUD_HOLD;
            }
        }
        return;
    }
    if(rp.local_menu==MENU_HELP) {
        if(pressed & (KEY_B|KEY_START)) {
            rp.local_menu=rp.help_parent;
            /* Returning to a magnifier must not treat Back as a fresh close. */
            rp.zoom_controls.previous_held=snapshot->held;
            rp.zoom_controls.previous_touch=snapshot->touch_down;
            rp.zoom_controls.revision++;
        } else if(pressed & (KEY_LEFT|KEY_L)) rp.help_page=(rp.help_page+HELP_PAGE_COUNT-1)%HELP_PAGE_COUNT;
        else if(pressed & (KEY_RIGHT|KEY_R|KEY_A)) rp.help_page=(rp.help_page+1)%HELP_PAGE_COUNT;
        return;
    }
    if(rp.local_menu==MENU_CONFIRM) {
        unsigned option_count=rp.live_active && rp.phase==UI_STREAM ? 3u : 2u;
        if(pressed & (KEY_B|KEY_START)) { rp.local_menu=rp.confirm_parent; rp.menu_row=0; }
        else if(pressed & (KEY_UP|KEY_LEFT)) rp.menu_row=(rp.menu_row+option_count-1)%option_count;
        else if(pressed & (KEY_DOWN|KEY_RIGHT)) rp.menu_row=(rp.menu_row+1)%option_count;
        else if(pressed & KEY_A) {
            if(!rp.menu_row) { rp.local_menu=rp.confirm_parent; rp.menu_row=0; }
            else {
                bool has_sleep_choice=option_count==3;
                bool sleep_console=has_sleep_choice && rp.menu_row==2;
                if(sleep_console) {
                    rp.rest_mode_requested=true;
                    rp.rest_mode_queue_failed=!rp_goto_bed(rp.client);

                    if(!rp.rest_mode_queue_failed) {
                        /* Do not start session teardown until the control
                         * worker reports the actual transport send result. */
                        rp.rest_mode_action_pending=true;
                        rp.rest_mode_exit_after_action=rp.confirm_exit;
                        rp.local_menu=MENU_NONE;
                        return;
                    }
                }
                if(rp.confirm_exit) request_app_exit(1);
                else request_stop(false,2);
            }
        }
        return;
    }
    if(rp.local_menu==MENU_CONSOLES) {
        if((pressed & (KEY_X|KEY_Y)) && rp.menu_row<rp.consoles.count) {
            change_console_address(rp.menu_row,(pressed & KEY_Y)!=0); return;
        }
        if((pressed & (KEY_X|KEY_Y)) && rp.menu_row>=rp.consoles.count) {
            snprintf(rp.console_notice,sizeof(rp.console_notice),"Highlight an address first."); return;
        }
        if(pressed & (KEY_B|KEY_START)) rp.local_menu=MENU_NONE;
        else {
            unsigned count=rp.consoles.count+3;
            if(pressed & KEY_UP) rp.menu_row=(rp.menu_row+count-1)%count;
            else if(pressed & KEY_DOWN) rp.menu_row=(rp.menu_row+1)%count;
            else if(pressed & KEY_A) {
                if(rp.menu_row<rp.consoles.count) {
                    ConsoleStore before={0};
                    if(!backup_consoles(&before)) return;
                    rp.consoles.selected=rp.menu_row;
                    if(console_store_save(RP_CONSOLES_FILE,&rp.consoles) && rp_load_record(rp.client,&rp.consoles.records[rp.menu_row]))
                        rp.status[0]='\0';
                    else { console_store_rollback(&rp.consoles,&before); snprintf(rp.console_notice,sizeof(rp.console_notice),"Could not select or save this address."); }
                    console_store_free(&before);
                } else if(rp.menu_row==rp.consoles.count) {
                    if(!begin_add_console()) snprintf(rp.console_notice,sizeof(rp.console_notice),"%.119s",rp.status);
                }
                else if(rp.menu_row==rp.consoles.count+1 && rp.consoles.count) { rp.console_remove_index=rp.consoles.selected; rp.local_menu=MENU_CONSOLE_REMOVE_CONFIRM; rp.menu_row=0; }
                else rp.local_menu=MENU_NONE;
            }
        }
        return;
    }
    if(rp.local_menu==MENU_CONSOLE_REMOVE_CONFIRM) {
        if(pressed & (KEY_B|KEY_START)) { rp.local_menu=MENU_CONSOLES; rp.menu_row=0; }
        else if(pressed & (KEY_UP|KEY_DOWN)) rp.menu_row=(rp.menu_row+1)%2;
        else if(pressed & KEY_A) {
            if(rp.menu_row==0) { rp.local_menu=MENU_CONSOLES; rp.menu_row=0; return; }
            unsigned removed=rp.console_remove_index; ConsoleStore before={0};
            if(!backup_consoles(&before)) return;
            if(console_store_remove(&rp.consoles,removed) && console_store_save(RP_CONSOLES_FILE,&rp.consoles)) {
                if(rp.consoles.count) rp_load_record(rp.client,&rp.consoles.records[rp.consoles.selected]);
                else rp_clear_active_record(rp.client);
                rp.status[0]=0; rp.console_notice[0]=0;
            } else { console_store_rollback(&rp.consoles,&before); snprintf(rp.console_notice,sizeof(rp.console_notice),"Could not remove saved address."); }
            console_store_free(&before); rp.local_menu=MENU_CONSOLES; rp.menu_row=0;
        }
        return;
    }
    if(rp.local_menu==MENU_SESSION) {
        if(pressed & (KEY_B|KEY_START)) { resume_game(); return; }
        if(pressed & KEY_UP) rp.menu_row=(rp.menu_row+SESSION_ITEM_COUNT-1)%SESSION_ITEM_COUNT;
        else if(pressed & KEY_DOWN) rp.menu_row=(rp.menu_row+1)%SESSION_ITEM_COUNT;
        else if(pressed & KEY_A) {
            switch(rp.menu_row) {
            case 0: resume_game(); break;
            case 1: open_settings(MENU_SESSION); break;
            case 2: open_help(MENU_SESSION); break;
            case 3: open_confirmation(false,MENU_SESSION); break;
            case 4: open_confirmation(true,MENU_SESSION); break;
            }
        }
        return;
    }
    if(ready) {
        if(pressed==KEY_TOUCH) {
            touchPosition touch;
            hidTouchRead(&touch);
            int action=ui_skin_action(touch.px,touch.py);
            if(action<0) return;
            rp.ready_row=(unsigned)action;
            pressed=KEY_A;
        }
        if(pressed & KEY_B) request_app_exit(1);
        else if(pressed & KEY_START) open_confirmation(true,MENU_NONE);
        else if(pressed & KEY_Y) open_settings(MENU_NONE);
        else if(pressed & KEY_UP) rp.ready_row=(rp.ready_row+4)%5;
        else if(pressed & KEY_DOWN) rp.ready_row=(rp.ready_row+1)%5;
        else if(pressed & KEY_A) {
            switch(rp.ready_row) {
            case 0: start_attempt(); break;
            case 1: open_settings(MENU_NONE); break;
            case 2: rp.local_menu=MENU_CONSOLES; rp.menu_row=0; rp.console_notice[0]=0; break;
            case 3: open_help(MENU_NONE); break;
            case 4: open_confirmation(true,MENU_NONE); break;
            }
        }
    }
}
static bool draw_local_menu(void)
{
    static const char *const ready_items[]={"CONNECT","Settings","Consoles","Help","Back to Kasumi"};
    static const char *const session_items[SESSION_ITEM_COUNT]={"Resume","Settings","Help / Controls","Disconnect","Back to Kasumi"};
    if(rp.local_menu==MENU_HUD_HOLD) {
        ui_skin_at(0,0); skin_printf("Hold for HUD");
        ui_skin_at(2,0); skin_printf("Show the magnified HUD while held.");
        char line[64];
        for(unsigned i=0;i<12;i++) {
            snprintf(line,sizeof(line),"%s: %s",hud_hold_labels[i],
                rp.settings_draft.hud_hold_buttons & hud_hold_bits[i] ? "ON" : "OFF");
            menu_item(4+i,i,line,rp.hud_hold_row);
        }
        menu_item(17,12,"Back",rp.hud_hold_row);
        ui_skin_at(19,0); skin_printf("Adjust crop: SELECT twice during play.");
        ui_skin_at(20,0); skin_printf("Circle Pad moves; L/R resizes the crop.");
        ui_skin_at(23,0); skin_printf("Buttons still work in-game.");
        ui_skin_at(25,0); skin_printf("Up/Down select; A/Left/Right edit");
        ui_skin_at(27,0); skin_printf("B Back");
        ui_skin_at(29,0); skin_printf("%.39s",rp.settings_notice);
        return true;
    }
    if(rp.local_menu==MENU_SETTINGS) {
        const AppSettings *draft=&rp.settings_draft;
        char line[64];
        snprintf(line,sizeof(line),"Resolution: %s",app_settings_resolution_label(draft));
        menu_item(3,APP_SETTING_RESOLUTION,line,rp.settings_row);
        snprintf(line,sizeof(line),"Frame rate: %u FPS",draft->fps);
        menu_item(5,APP_SETTING_FPS,line,rp.settings_row);
        snprintf(line,sizeof(line),"Touch grid: %s",draft->touch_grid ? "ON" : "OFF");
        menu_item(7,APP_SETTING_TOUCH_GRID,line,rp.settings_row);
        snprintf(line,sizeof(line),"Bottom view: %s",app_settings_bottom_view_label(draft));
        menu_item(9,APP_SETTING_BOTTOM_VIEW,line,rp.settings_row);
        snprintf(line,sizeof(line),"Send Options on menu: %s",draft->push_options_on_menu ? "ON" : "OFF");
        menu_item(11,APP_SETTING_PUSH_OPTIONS,line,rp.settings_row);
        snprintf(line,sizeof(line),"Invert yaw: %s",draft->sixaxis_invert_yaw ? "ON" : "OFF");
        menu_item(13,APP_SETTING_SIXAXIS_INVERT_YAW,line,rp.settings_row);
        snprintf(line,sizeof(line),"Invert pitch: %s",draft->sixaxis_invert_pitch ? "ON" : "OFF");
        menu_item(15,APP_SETTING_SIXAXIS_INVERT_PITCH,line,rp.settings_row);
        snprintf(line,sizeof(line),"Invert roll: %s",draft->sixaxis_invert_roll ? "ON" : "OFF");
        menu_item(17,APP_SETTING_SIXAXIS_INVERT_ROLL,line,rp.settings_row);
        snprintf(line,sizeof(line),"Sixaxis: %s",rp.sixaxis_enabled ? "ON" : "OFF");
        menu_item(19,SETTINGS_SIXAXIS,line,rp.settings_row);
        menu_item(21,SETTINGS_BACK,"Back",rp.settings_row);
        ui_skin_at(23,0);
        skin_printf("%s",rp.settings_row==APP_SETTING_BOTTOM_VIEW ? "Hold for HUD opens button settings." :
            "Video changes apply on next connect.");
        ui_skin_at(29,0); skin_printf("%.39s",rp.settings_notice);
        return true;
    }
    if(rp.local_menu==MENU_HELP) {
        ui_skin_at(0,0); skin_printf("%.39s",help_page_titles[rp.help_page]);
        ui_skin_at(1,0); skin_printf("Help %u / %u",rp.help_page+1,HELP_PAGE_COUNT);
        for(unsigned i=0;i<HELP_PAGE_LINES;i++) if(help_pages[rp.help_page][i]) {
            ui_skin_at(HELP_LINE_ROW(i),0); skin_printf("%.39s",help_pages[rp.help_page][i]);
        }
        ui_skin_at(27,0); skin_printf("Left/Right or L/R: page   A: next");
        ui_skin_at(28,0); skin_printf("B: Back"); return true;
    }
    if(rp.local_menu==MENU_CONFIRM) {
        bool has_sleep_choice=rp.live_active && rp.phase==UI_STREAM;
        ui_skin_at(0,0); skin_printf("%s?",rp.confirm_exit ? "Return to Kasumi" : "Disconnect from console");
        if(has_sleep_choice) {
            ui_skin_at(3,0); skin_printf("Choose what to do with the console.");
            ui_skin_at(5,0); skin_printf("Rest Mode is not a full power off.");
        } else {
            ui_skin_at(3,0); skin_printf("%s",rp.confirm_exit ? "Close Remote Play and open the hub." : "End this session and return to Ready.");
        }
        menu_item(9,0,"Cancel",rp.menu_row);
        if(has_sleep_choice) {
            menu_item(11,1,rp.confirm_exit ? "Keep console awake + Return" : "Keep console awake + Disconnect",rp.menu_row);
            menu_item(13,2,rp.confirm_exit ? "Rest Mode + Return" : "Rest Mode + Disconnect",rp.menu_row);
        } else menu_item(11,1,rp.confirm_exit ? "Back to Kasumi" : "Disconnect",rp.menu_row);
        ui_skin_at(27,0); skin_printf("Up/Down select  A confirm  B Back"); return true;
    }
    if(rp.local_menu==MENU_CONSOLE_REMOVE_CONFIRM) {
        ui_skin_at(0,0); skin_printf("Remove address?");
        ui_skin_at(3,0); skin_printf("%-.39s",rp.consoles.records[rp.console_remove_index].nickname);
        ui_skin_at(5,0); skin_printf("%.15s",rp.consoles.records[rp.console_remove_index].address);
        ui_skin_at(7,0); skin_printf("Other addresses are kept.");
        menu_item(9,0,"Cancel",rp.menu_row); menu_item(11,1,"Remove address",rp.menu_row);
        ui_skin_at(27,0); skin_printf("Up/Down select  A confirm  B Back"); return true;
    }
    if(rp.local_menu==MENU_CONSOLES) {
        ui_skin_at(0,0); skin_printf("Consoles");
        if(rp.consoles.count<=8) rp.console_scroll=0;
        else if(rp.console_scroll>rp.consoles.count-8) rp.console_scroll=rp.consoles.count-8;
        if(rp.menu_row<rp.consoles.count) {
            if(rp.menu_row<rp.console_scroll) rp.console_scroll=rp.menu_row;
            else if(rp.menu_row-rp.console_scroll>=8) rp.console_scroll=rp.menu_row-7;
        }
        for(unsigned row=0;row<8 && row+rp.console_scroll<rp.consoles.count;row++) {
            unsigned i=row+rp.console_scroll;
            char line[64]; snprintf(line,sizeof(line),"%s%.10s %s %.15s",i==rp.consoles.selected?"* ":"  ",rp.consoles.records[i].nickname,console_address_is_public(rp.consoles.records[i].address)?"Internet":"Home",rp.consoles.records[i].address);
            menu_item(3+row,i,line,rp.menu_row);
        }
        if(rp.consoles.count>8) { ui_skin_at(11,0); skin_printf("Up/Down scrolls addresses"); }
        menu_item(13,rp.consoles.count,"Add console",rp.menu_row);
        menu_item(15,rp.consoles.count+1,"Remove address",rp.menu_row);
        menu_item(17,rp.consoles.count+2,"Back",rp.menu_row);
        ui_skin_at(19,0); skin_printf("* = Primary address used by Connect");
        if(rp.menu_row<rp.consoles.count) {
            ui_skin_at(22,0); skin_printf("%s: %.31s",rp.consoles.records[rp.menu_row].target==CHIAKI_TARGET_PS4_10?"PS4":"PS5",rp.consoles.records[rp.menu_row].nickname);
            ui_skin_at(24,0); skin_printf("X Add address   Y Edit IP");
        } else if(rp.menu_row==rp.consoles.count+1 && rp.consoles.count) {
            ui_skin_at(22,0); skin_printf("Remove: %.15s",rp.consoles.records[rp.consoles.selected].address);
        }
        if(!rp.consoles.count) { ui_skin_at(23,0); skin_printf("No saved console. Choose Add console."); }
        draw_wrapped(25,26,rp.console_notice);
        ui_skin_at(27,0); skin_printf("%s",rp.menu_row<rp.consoles.count ?
            "Up/Down select  A set primary  B Back" : "Up/Down select  A open  B Back"); return true;
    }
    if(rp.local_menu==MENU_SESSION) {
        ui_skin_at(0,0); skin_printf("Session");
        if(rp.app_settings.push_options_on_menu) {
            ui_skin_at(2,0); skin_printf("Options sent on entry and resume.");
            ui_skin_at(3,0); skin_printf("Game response depends on the title.");
        }
        for(unsigned i=0;i<SESSION_ITEM_COUNT;i++) {
            char line[64];
            snprintf(line,sizeof(line),"%s",session_items[i]);
            menu_item(5+i*2,i,line,rp.menu_row);
        }
        ui_skin_at(20,0); skin_printf("Local menu: console controls released.");
        ui_skin_at(22,0); skin_printf("Release controls before resuming.");
        ui_skin_at(27,0); skin_printf("Up/Down select  A open  B Resume"); return true;
    }
    if(rp.phase==UI_READY || rp.phase==UI_DONE) {
        for(unsigned i=0;i<5;i++) {
            const char *label=i==0 && !rp.consoles.count ? "SET UP CONSOLE" : ready_items[i];
            menu_item(3+i*2,i,label,rp.ready_row);
        }
        draw_wrapped(16,19,rp.status);
        ui_skin_at(20,0); skin_printf("%.39s",rp.recovery_notice);
        return true;
    }
    if(rp.phase==UI_STREAM && rp.zoom_controls.mode==ZOOM_DIRTY) {
        ui_skin_at(0,0); skin_printf("Unsaved HUD crop");
        ui_skin_at(3,0); skin_printf("Apply crop for this app run?");
        menu_item(7,0,"Apply",rp.zoom_controls.dirty_row);
        menu_item(9,1,"Discard",rp.zoom_controls.dirty_row);
        menu_item(11,2,"Continue editing",rp.zoom_controls.dirty_row);
        ui_skin_at(27,0); skin_printf("Up/Down select  A choose  B Continue"); return true;
    }
    if(rp.phase==UI_STREAM && rp.controller_view && !zoom_controls_menu(&rp.zoom_controls)) {
        draw_controller_view(); return true;
    }
    return false;
}

static void draw_console_top(const char *status,unsigned stage)
{
    const PairRecord *record=rp.consoles.count && !rp.pairing_flow ?
        &rp.consoles.records[rp.consoles.selected] : NULL;
    const char *model=record ? (record->target==CHIAKI_TARGET_PS4_10 ? "PS4" : "PS5") : "PS4/5";
    const char *name=record ? (record->nickname[0] ? record->nickname : model) :
        (rp.pairing_flow ? "New console" : "Add a console");
    const char *detail=record ? (console_address_is_public(record->address) ?
        "Internet  /  Saved console" : "Home network  /  Saved console") :
        (rp.pairing_flow ? "Keep Remote Play open" : "Consoles  >  Add console");
    const uint16_t *image=ui_skin_top(model,name,status,detail,stage);
#ifdef N3DS_GPU_BILINEAR
    (void)video_pipeline_present_ui(rp.video,image);
#else
    uint16_t *top=(uint16_t *)gfxGetFramebuffer(GFX_TOP,GFX_LEFT,NULL,NULL);
    for(unsigned y=0;y<240;y++) for(unsigned x=0;x<400;x++) top[x*240+239-y]=image[y*400+x];
    rp.top_flush_pending=true;
#endif
}

static void draw(void)
{
    bool ready=rp.phase==UI_READY || rp.phase==UI_DONE;
    bool joining=rp.phase==UI_DISCOVERY || rp.phase==UI_CONNECTING;
    bool skin_visible=rp.phase!=UI_STREAM || rp.local_menu!=MENU_NONE || rp.zoom_controls.mode==ZOOM_DIRTY;
    if(skin_visible) ui_skin_begin(
        rp.local_menu==MENU_SETTINGS ? UI_SKIN_SETTINGS :
        rp.local_menu==MENU_HELP ? UI_SKIN_HELP :
        rp.local_menu==MENU_CONSOLES ? UI_SKIN_CONSOLES :
        rp.local_menu==MENU_HUD_HOLD ? UI_SKIN_DENSE :
        rp.local_menu==MENU_NONE && ready ? UI_SKIN_READY :
        joining ? UI_SKIN_CONNECT : UI_SKIN_MENU,osGetWifiStrength(),
        app_settings_resolution_label(&rp.app_settings),rp.app_settings.fps);
    if(ready) {
        draw_console_top(rp.phase==UI_DONE ? "Disconnected" :
            rp.consoles.count ? "Ready to connect" : "First setup",0);
    } else if(joining) {
        RpState state=rp_state(rp.client);
        const char *status=state==RP_WAKING ? "Waking console" :
            state==RP_PAIRING ? "Pairing console" :
            rp.phase==UI_CONNECTING ? "Connecting" : "Finding console";
        /* Once a frame arrives the video pipeline owns the top screen. */
        if(rp.phase==UI_DISCOVERY || !video_pipeline_stats(rp.video).presented)
            draw_console_top(status,rp.phase==UI_CONNECTING || state==RP_PAIRING ? 2 : 1);
        ui_skin_at(0,0); skin_printf("%s",status);
        draw_wrapped(13,16,rp.status);
    }
    if(!joining) draw_local_menu();
    if(skin_visible) ui_skin_end((uint16_t *)gfxGetFramebuffer(GFX_BOTTOM,GFX_LEFT,NULL,NULL));
}

static void draw_zoom_legend(void)
{
    if(!rp.app_settings.onscreen_helpers) return;
    uint16_t *bottom=(uint16_t *)gfxGetFramebuffer(GFX_BOTTOM,GFX_LEFT,NULL,NULL);
    VideoStats stats=video_pipeline_stats(rp.video);
    char line[64];
    if(stats.presented && stats.width && stats.height)
        snprintf(line,sizeof(line),"Stream: %up (%ux%u)",stats.height,stats.width,stats.height);
    else snprintf(line,sizeof(line),"Stream: waiting for picture");
    ui_skin_caption(bottom,29,line);
    if(!zoom_controls_menu(&rp.zoom_controls)) {
        ui_skin_caption(bottom,0,"HUD view touch controls active");
        ui_skin_caption(bottom,1,"SELECT Magnifier  START Session");
        return;
    }
    ZoomPresentation p=zoom_controls_presentation(&rp.zoom_controls);
    bool reading=rp.zoom_controls.mode==ZOOM_READING;
    ui_skin_caption(bottom,0,reading ? "Reading (local controls)" : "HUD setup (local controls)");
    snprintf(line,sizeof(line),"Zoom %u.%ux Pad pan L/R zoom Y centre",p.view.zoom_q/4,(p.view.zoom_q%4)*5/2);
    ui_skin_caption(bottom,1,line);
    ui_skin_caption(bottom,2,reading ? "SELECT HUD / B game controls" : "SELECT game controls / B closes");
    ui_skin_caption(bottom,3,"Game controls released during setup.");
    ui_skin_caption(bottom,5,"[ Help / Controls ]    START Session");
}

int playstation_run(void)
{
    bool applet_active=true;
    memset(&rp,0,sizeof(rp));
    zoom_controls_init(&rp.zoom_controls);
    mkdir("sdmc:/3ds",0777);
    mkdir(RP_ROOT,0777);
    StoreResult settings_loaded=app_settings_load(RP_SETTINGS_FILE,&rp.app_settings);
    /* Import the standalone client once. Never write our extended format over its file. */
    if(settings_loaded==STORE_MISSING)
        settings_loaded=app_settings_load(RP_ROOT "settings.bin",&rp.app_settings);
    if(settings_loaded==STORE_INVALID)
        snprintf(rp.recovery_notice,sizeof(rp.recovery_notice),"Settings damaged; defaults restored.");
    else if(settings_loaded==STORE_IO)
        snprintf(rp.recovery_notice,sizeof(rp.recovery_notice),"Settings unreadable; using defaults.");
    zoom_controls_set_views(&rp.zoom_controls,&rp.app_settings.reading_view,&rp.app_settings.hud_view);

    rp.settings_writer=settings_writer_create(RP_SETTINGS_FILE);
    if(!rp.settings_writer)
        snprintf(rp.recovery_notice,sizeof(rp.recovery_notice),"Settings writer unavailable; changes cannot be saved.");
    if(settings_loaded==STORE_OK && rp.app_settings.migration_pending) {
        rp.zoom_settings_pending=true;
        rp.zoom_settings_changed_at=(uint32_t)chiaki_time_now_monotonic_ms();
        (void)save_zoom_settings();
    }
    rp.client=rp_create();
    rp.video=video_pipeline_create();
    rp.controller_view=rp.app_settings.bottom_view!=APP_BOTTOM_HUD;
    if(!rp.client || !rp.video) {
        rp_destroy(rp.client); video_pipeline_destroy(rp.video);
        settings_writer_stop(rp.settings_writer);
        while(!settings_writer_join(rp.settings_writer)) { svcSleepThread(16666667); }
        settings_writer_destroy(rp.settings_writer);
        secret_clear(&rp,sizeof(rp));
        return PLAYSTATION_ERROR;
    }
    StoreResult loaded=console_store_load(RP_CONSOLES_FILE,&rp.consoles);
    if(loaded==STORE_OK && rp.consoles.count) rp_load_record(rp.client,&rp.consoles.records[rp.consoles.selected]);
    else if(loaded==STORE_MISSING) memset(&rp.consoles,0,sizeof(rp.consoles));
    else if(loaded!=STORE_OK) snprintf(rp.status,sizeof(rp.status),"Console database unreadable; saved pairings retained.");

    if(loaded==STORE_OK && rp.consoles.count)
        rp.status[0]='\0';
    else if(loaded==STORE_MISSING)
        snprintf(rp.status,sizeof(rp.status),"No saved console yet. Open Consoles to add one.");
    if(rp_audio_stats(rp.client).failed) {
        size_t used=strlen(rp.status);
        snprintf(rp.status+used,sizeof(rp.status)-used,"\nAudio unavailable (allocation).");
    }
    rp_set_video_callback(rp.client,video_sample,rp.video);
    rp_set_media_join_callback(rp.client,media_join,rp.video);
    rp.phase_since=(uint32_t)chiaki_time_now_monotonic_ms();
    unsigned redraw=10;
    uint32_t waiting_revision=UINT32_MAX;
    for(;;) {
        if(applet_active && !aptMainLoop()) {
            applet_active=false;
            request_app_exit(5);
        }

        uint32_t pressed=0,held=0;
        if(applet_active) {
            hidScanInput();
            pressed=hidKeysDown();
            held=hidKeysHeld();
        }

        poll_settings_saves();
        if(rp.rest_mode_action_pending) {
            int send_result=rp_goto_bed_result(rp.client);
            if(send_result) {
                rp.rest_mode_action_pending=false;
                rp.rest_mode_queue_failed=send_result<0;
                if(rp.rest_mode_exit_after_action) request_app_exit(1);
                else request_stop(false,2);
            }
        }
        if(rp.exit_after_disconnect && rp.phase==UI_DONE) {
            rp.exit_after_disconnect=false;
            request_stop(true,1);
        }
        ZoomControlResult zoom_result={0};
        bool previous_touchpad_mode=rp.touch_capture.touchpad_mode;
        Input3dsSnapshot snapshot={0};
        bool connected=rp.phase==UI_STREAM && rp_state(rp.client)==RP_CONNECTED;
        motion_3ds_configure(rp.app_settings.sixaxis_invert_yaw,
            rp.app_settings.sixaxis_invert_pitch,rp.app_settings.sixaxis_invert_roll);
        motion_3ds_poll(connected && rp.sixaxis_enabled);
        if(connected) {
            snapshot=sample_input(held);
            if(rp.local_menu==MENU_NONE) {
                VideoStats stats=video_pipeline_stats(rp.video);
                zoom_result=zoom_controls_update(&rp.zoom_controls,&snapshot,(uint32_t)chiaki_time_now_monotonic_ms(),stats.width,stats.height);
                if(zoom_result.saved) {
                    rp.app_settings.reading_view=rp.zoom_controls.reading;
                    rp.app_settings.hud_view=rp.zoom_controls.saved;
                    rp.zoom_settings_pending=true;
                    rp.zoom_settings_changed_at=(uint32_t)chiaki_time_now_monotonic_ms();
                }
                if(rp.zoom_settings_pending && zoom_result.mode_changed)
                    (void)save_zoom_settings();
                if(zoom_result.reset_touch) input_3ds_reset_capture(&rp.touch_capture);

                if(zoom_result.open_session) {
                    rp.local_menu=MENU_SESSION; rp.menu_row=0;
                    if(rp.app_settings.push_options_on_menu) push_options_button();
                }
                else if(zoom_result.open_help) open_help(MENU_NONE);
                /* Entry presses belong to the screen just left. */
                if(zoom_result.open_session || zoom_result.open_help) pressed=0;
            }
            if((rp.local_menu!=MENU_NONE || !zoom_result.forward) && !rp.options_pulse_active) {
                Input3dsSnapshot neutral={0}; submit_controller(&neutral);
            }
        }
        if(rp.phase!=UI_STOPPING && rp.phase!=UI_FLUSHING) {
            if(rp.local_menu!=MENU_NONE || rp.phase==UI_READY || rp.phase==UI_DONE)
                update_local_menu(pressed,&snapshot);
            else if(pressed==KEY_TOUCH && (rp.phase==UI_DISCOVERY || rp.phase==UI_CONNECTING)) {
                touchPosition touch;
                hidTouchRead(&touch);
                if(ui_skin_cancel(touch.px,touch.py)) request_stop(false,2);
            }
            else if(!connected && (pressed & KEY_START)) request_app_exit(1);
            else if(!connected && (pressed & KEY_B)) request_stop(false,2);
        } else if(pressed & KEY_START) request_app_exit(1);
        if(connected && rp.phase==UI_STREAM && rp.local_menu==MENU_NONE && zoom_result.forward && !rp.options_pulse_active) {
            submit_controller(&snapshot);
        }
        bool trail_visible=connected && rp.phase==UI_STREAM && rp.local_menu==MENU_NONE &&
            zoom_result.forward && rp.touch_capture.touchpad_mode;
        bool trail_dirty=touch_trail_update(&rp.touch_trail,trail_visible,
            trail_visible && snapshot.touch_down && rp.touch_capture.surface,
            snapshot.touch_x,snapshot.touch_y,(uint32_t)chiaki_time_now_monotonic_ms());
        bool next_controller_view=rp.touch_capture.touchpad_mode || !app_settings_show_hud(&rp.app_settings,snapshot.held,
            connected && rp.local_menu==MENU_NONE && zoom_result.forward);
        bool touchpad_view_changed=previous_touchpad_mode!=rp.touch_capture.touchpad_mode;
        bool bottom_view_changed=rp.controller_view!=next_controller_view || touchpad_view_changed;
        rp.controller_view=next_controller_view;
        /* Also redraw retained video if the stream has no new decoded frame. */
        if(bottom_view_changed) {
            rp.zoom_controls.revision++;

        }

        uint32_t now=(uint32_t)chiaki_time_now_monotonic_ms();
        if(rp.options_pulse_active && (uint32_t)(now-rp.options_pulse_started)>=120u) {
            release_options_pulse();
        }
        if(rp.phase!=UI_FLUSHING && !rp.menu_save_revision && rp.zoom_settings_pending &&
           (uint32_t)(now-rp.zoom_settings_changed_at)>=750u)
            (void)save_zoom_settings();
        if(rp.phase==UI_DISCOVERY || rp.phase==UI_CONNECTING || rp.phase==UI_STREAM) {
            RpState state=rp_state(rp.client);
            if(rp.pairing_flow && rp.phase==UI_DISCOVERY && state==RP_FOUND && !rp.pairing_wait_pin) {
                bool started=rp_pair(rp.client,rp.pairing_account,rp.pairing_pin);
                secret_clear(rp.pairing_pin,sizeof(rp.pairing_pin)); rp.pairing_wait_pin=started;
                if(!started) { secret_clear(rp.pairing_account,8); rp.pairing_flow=false; remember_failure("Could not start console pairing."); request_stop(false,4); }
                else snprintf(rp.status,sizeof(rp.status),"Pairing with console. Keep Remote Play open.");
            }
            if(rp.pairing_flow && rp.pairing_wait_pin && state==RP_PAIRED) {
                PairRecord candidate={0};
                ConsoleStore before={0};
                bool backed_up=backup_consoles(&before);
                bool candidate_ok=rp_candidate_record(rp.client,&candidate);
                candidate.direct=console_address_is_public(candidate.address);
                bool ok=backed_up && candidate_ok && console_store_add(&rp.consoles,&candidate) &&
                    console_store_save(RP_CONSOLES_FILE,&rp.consoles) && rp_load_record(rp.client,&rp.consoles.records[rp.consoles.selected]);
                if(!ok && backed_up) console_store_rollback(&rp.consoles,&before);
                console_store_free(&before);
                secret_clear(&candidate,sizeof(candidate)); secret_clear(rp.pairing_account,8); rp.pairing_flow=false; rp.pairing_wait_pin=false;
                if(ok) {
                    rp.live_active=false;
                    set_phase(UI_READY);
                    snprintf(rp.status,sizeof(rp.status),"Console paired and saved. Starting session now.");
                    start_attempt();
                }
                else { remember_failure("Pairing succeeded, but the console could not be saved. Existing pairings are unchanged."); request_stop(false,4); }
            }
            state=rp_state(rp.client);
            /* Pairing can start a fresh session attempt above. Refresh the
             * clock before checking its deadline so the pre-pairing sample
             * cannot underflow against the new attempt_since value. */
            now=(uint32_t)chiaki_time_now_monotonic_ms();
            if(video_pipeline_stats(rp.video).failed) { remember_failure("Video playback failed. Please disconnect and retry."); request_stop(false,8); }
#if RP_ATTEMPT_MS
            else if((uint32_t)(now-rp.attempt_since)>=RP_ATTEMPT_MS) {
                remember_failure(rp.phase==UI_DISCOVERY ? "Discovery timed out." : "Session attempt timed out.");
                request_stop(false,3);
            }
#endif
            else if(rp.pairing_flow && state==RP_DISCOVERING && (uint32_t)(now-rp.attempt_since)>=10000u) {
                remember_failure("No reply. Check the IP, Wi-Fi and Remote Play settings.");
                request_stop(false,3);
            }
            else if(state==RP_FAILED || state==RP_STOPPED || state==RP_STANDBY || state==RP_WRONG_CONSOLE) {
                remember_client_failure(state);
                if(rp.pairing_flow) { secret_clear(rp.pairing_pin,sizeof(rp.pairing_pin)); secret_clear(rp.pairing_account,8); rp.pairing_flow=false; rp.pairing_wait_pin=false; }
                request_stop(false,4);
            } else if(rp.phase==UI_DISCOVERY && (state==RP_CONNECTING || state==RP_CONNECTED)) {
                set_phase(UI_CONNECTING);
                snprintf(rp.status,sizeof(rp.status),"Opening session.\nSaved pairing is unchanged.");
            } else if(rp.phase==UI_DISCOVERY && state==RP_WAKING) {
                snprintf(rp.status,sizeof(rp.status),"Waking console; waiting for it to be ready.\nThis can take up to 60 seconds.\nB cancels; START for Kasumi.");
            }
            else if(state==RP_LOGIN_PIN) {
                char passcode[5]={0};
                if(rp_error(rp.client)==RP_ERROR_LOGIN) {
                    remember_failure("Console rejected the login passcode.");
                    request_stop(false,6);
                } else if(!read_code("4-digit console login passcode",passcode,sizeof(passcode)) ||
                          !rp_login_pin(rp.client,passcode)) {
                    remember_failure("Console login canceled or expired.");
                    request_stop(false,6);
                }
                secret_clear(passcode,sizeof(passcode));
            } else if(rp.phase==UI_CONNECTING && state==RP_CONNECTED) {
                set_phase(UI_STREAM);
                snprintf(rp.status,sizeof(rp.status),"Session established. Waiting for decoded video.");
                Input3dsSnapshot neutral={0}; submit_controller(&neutral);
            }
        }
        if(rp.phase==UI_STOPPING) {
            now=(uint32_t)chiaki_time_now_monotonic_ms();

            if(!rp.cleanup_started) {
                rp.cleanup_started=rp_request_stop(rp.client);
            }

            snprintf(rp.status,sizeof(rp.status),"Disconnecting safely: %lus",
                (unsigned long)((now-rp.phase_since)/1000));
            if(rp_cleanup_failed(rp.client)) {
                snprintf(rp.status,sizeof(rp.status),"Cleanup failed; please retry.\nResources retained; Retry is locked.\nExit cannot complete until cleanup succeeds.");
            }

            bool network_done=rp.cleanup_started && rp_poll_stop(rp.client);

            if(network_done) {
                rp.live_active=false;

                /* A local exit retains the last image until return to the hub. Only a
                 * completed disconnect returning to the menu needs a redraw. */
                if(!rp.exit_requested && !rp.exit_after_disconnect && applet_active) {
#ifdef N3DS_GPU_BILINEAR
                    (void)video_pipeline_clear_top(rp.video);
#else
                    void *clear_framebuffer=gfxGetFramebuffer(GFX_TOP,GFX_LEFT,NULL,NULL);

                    memset(clear_framebuffer,0,VIDEO_SCREEN_PIXELS*sizeof(uint16_t));
                    rp.top_flush_pending=true;
#endif
                }
                if(rp.rest_mode_queue_failed)
                    snprintf(rp.status,sizeof(rp.status),"Disconnected; Rest Mode request failed.\nConsole may remain awake.\nB returns to Kasumi.");
                else if(rp.rest_mode_requested)
                    snprintf(rp.status,sizeof(rp.status),"Console Rest Mode request sent.\nThe console may take a moment to sleep.\nB returns to Kasumi.");
                else if(rp.attempt_failure[0])
                    snprintf(rp.status,sizeof(rp.status),"Stopped safely.\n%s\nB returns to Kasumi.",rp.attempt_failure);
                else
                    snprintf(rp.status,sizeof(rp.status),"Disconnected safely.\nB returns to Kasumi.");
                if(rp.exit_requested) { set_phase(UI_FLUSHING); }
                else { set_phase(UI_DONE);  }
            }
        }
        if(rp.phase==UI_STREAM) {
            const char *picture=video_pipeline_stats(rp.video).presented ?
                "Showing video" : "Connected; waiting for picture";
            AudioStats audio=rp_audio_stats(rp.client);
            char audio_line[64];
            if(audio.failed)
                snprintf(audio_line,sizeof(audio_line),"Audio unavailable (%ld).",(long)audio.last_error);
            else if(audio.running && audio.rate)
                snprintf(audio_line,sizeof(audio_line),"Audio %luk Q%lu Drop%lu U%lu",
                    (unsigned long)(audio.rate/1000),(unsigned long)audio.queued,
                    (unsigned long)audio.dropped,(unsigned long)audio.underruns);
            else snprintf(audio_line,sizeof(audio_line),"Audio starting.");
#if RP_ATTEMPT_MS
            uint32_t elapsed=(uint32_t)chiaki_time_now_monotonic_ms()-rp.attempt_since;
            unsigned remaining=elapsed>=RP_ATTEMPT_MS ? 0 : (RP_ATTEMPT_MS-elapsed+999)/1000;
            snprintf(rp.status,sizeof(rp.status),"%s; disconnecting in %us.\n%s",
                picture,remaining,audio_line);
#else
            snprintf(rp.status,sizeof(rp.status),"%s.\n%s\nSELECT magnifier; START Session.",
                picture,audio_line);
#endif
        }
        if(rp.phase==UI_FLUSHING && settings_writer_join(rp.settings_writer)) break;
        /* Keep the last frame while native workers finish. Poll again next UI tick; do not draw, present, flush, or wait
         * on a graphics event during teardown. A completed remote disconnect
         * reaches UI_DONE above and can then draw the retry screen. */
        if(!applet_active || rp.exit_after_disconnect || rp.phase==UI_STOPPING || rp.phase==UI_FLUSHING) {
            svcSleepThread(16666667);
            continue;
        }
        if(rp.phase==UI_CONNECTING || rp.phase==UI_STREAM) {
            bool presented;
            if(rp.phase==UI_STREAM) {
                ZoomPresentation presentation=zoom_controls_presentation(&rp.zoom_controls);
                bool crop_visible=rp.local_menu==MENU_NONE && rp.zoom_controls.mode!=ZOOM_DIRTY &&
                    (zoom_controls_menu(&rp.zoom_controls) || !rp.controller_view);
                presented=video_pipeline_present_zoom(rp.video,
                    (uint16_t *)gfxGetFramebuffer(GFX_TOP,GFX_LEFT,NULL,NULL),
                    crop_visible ? (uint16_t *)gfxGetFramebuffer(GFX_BOTTOM,GFX_LEFT,NULL,NULL) : NULL,&presentation);
                if(presented && crop_visible) {
                    draw_zoom_legend();
                    if(!rp.controller_view && rp.app_settings.touch_grid && !zoom_controls_menu(&rp.zoom_controls))
                        draw_hud_touch_overlay((uint16_t *)gfxGetFramebuffer(GFX_BOTTOM,GFX_LEFT,NULL,NULL));
                    rp.bottom_flush_pending=true;
                }
                else if(crop_visible && !video_pipeline_stats(rp.video).presented && waiting_revision!=presentation.revision) {
                    /* No source exists yet: redraw a blank fallback with local
                     * help, rather than leave obsolete connection controls. */
                    memset(gfxGetFramebuffer(GFX_BOTTOM,GFX_LEFT,NULL,NULL),0,ZOOM_BOTTOM_PIXELS*sizeof(uint16_t));
                    draw_zoom_legend();
                    if(!rp.controller_view && rp.app_settings.touch_grid && !zoom_controls_menu(&rp.zoom_controls))
                        draw_hud_touch_overlay((uint16_t *)gfxGetFramebuffer(GFX_BOTTOM,GFX_LEFT,NULL,NULL));
                    rp.bottom_flush_pending=true;
                    waiting_revision=presentation.revision;
                }
            } else presented=video_pipeline_present(rp.video,(uint16_t *)gfxGetFramebuffer(GFX_TOP,GFX_LEFT,NULL,NULL));

#ifndef N3DS_GPU_BILINEAR
            if(presented) rp.top_flush_pending=true;
#endif
        }

        bool stream_console=rp.phase==UI_STREAM && (rp.local_menu!=MENU_NONE ||
            rp.zoom_controls.mode==ZOOM_DIRTY || (rp.controller_view && !zoom_controls_menu(&rp.zoom_controls)));
        bool should_draw=(rp.phase!=UI_STREAM || stream_console) && (++redraw>=10 || pressed || zoom_result.mode_changed || bottom_view_changed || (trail_visible && trail_dirty));
        if(should_draw) {
            redraw=0;
            draw();
            rp.bottom_flush_pending=true;
        }

        if(rp.top_flush_pending) {
            Result result=GSPGPU_FlushDataCache(gfxGetFramebuffer(GFX_TOP,GFX_LEFT,NULL,NULL),TOP_FRAMEBUFFER_BYTES);

            rp.top_flush_pending=R_FAILED(result);
        }
        if(rp.bottom_flush_pending) {
            Result result=GSPGPU_FlushDataCache(gfxGetFramebuffer(GFX_BOTTOM,GFX_LEFT,NULL,NULL),BOTTOM_FRAMEBUFFER_BYTES);

            rp.bottom_flush_pending=R_FAILED(result);
            if(R_SUCCEEDED(result)) {
                gfxScreenSwapBuffers(GFX_BOTTOM,false);
            }
        }

        gspWaitForVBlank();
    }
    motion_3ds_poll(false);
    rp_destroy(rp.client);
    video_pipeline_destroy(rp.video);
    settings_writer_destroy(rp.settings_writer);
    console_store_free(&rp.consoles);
    secret_clear(&rp,sizeof(rp));
    return applet_active ? PLAYSTATION_BACK : PLAYSTATION_EXIT;
}
