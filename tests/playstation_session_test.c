#include <assert.h>
/* Scripted input drives the real menu, settings and SD store. Mock only
 * the platform, workers and remote session. No live account or network. */
#include "../playstation/remote_play.c"

#define COUNT(a) (sizeof(a)/sizeof(*a))
static size_t k;
static int ticks=0, active=0, writer=0, video=0, client=0, started=0, stopped=0, paired=0;
static int swkbd=0;
static uint32_t pressed;
static uint32_t *script;
static size_t length;
static bool fail_video=false;
static bool session=false;
static RpState state;
static int stop_ticks=0;
static int connected_count;
static uint16_t top[400*240],bottom[320*240];
void hidCircleRead(circlePosition *c) {}
void hidCstickRead(circlePosition *c) {}
static touchPosition tap;
static AppSettings requested;
void hidTouchRead(touchPosition *t) { *t=tap; }
void swkbdInit(SwkbdState *s,int a,int b,int c) {}
void swkbdSetHintText(SwkbdState *s,const char *hint) {}
void swkbdSetInitialText(SwkbdState *s,const char *initial) {}
SwkbdButton swkbdInputText(SwkbdState *s,char *out,int len) {
    const char *answer[]={"192.168.1.44","AAECAwQFBgc=","12345678","0001"};
    assert(swkbd<4);
    snprintf(out,len,"%s",answer[swkbd++]);
    return 1;
}
uint8_t *gfxGetFramebuffer(int which,int b,void *c,void *d) {
    assert(active);
    return (uint8_t*)(which?bottom:top);
}
int GSPGPU_FlushDataCache(void *p,size_t n){assert(p==bottom&&n==sizeof(bottom)&&active);return 0;}
void gfxScreenSwapBuffers(int a,bool b){assert(active&&a==1);}
void gspWaitForVBlank(void){ticks++;assert(active&&ticks<300);}
void svcSleepThread(long ns){ticks++;assert(ticks<300);}
bool aptMainLoop(void){assert(active);if (k>=length) active=0;return active;}
uint32_t hidKeysDown(void){return pressed;}
uint32_t hidKeysHeld(void){return pressed;}
void hidScanInput(void){assert(active);pressed=script[k++];}
uint64_t chiaki_time_now_monotonic_us(void){return ticks*16667ull;}
void motion_3ds_apply_current(ChiakiControllerState *s) {}
void motion_3ds_configure(bool a,bool b,bool c) {}
void motion_3ds_poll(bool on) {}
AudioStats rp_audio_stats(RpClient *c){return (AudioStats){0};}
bool rp_candidate_record(RpClient *c,PairRecord *out){assert(state==RP_PAIRED); *out=(PairRecord){.address="192.168.1.44",.identity="020000000044",.nickname="PS4",.target=CHIAKI_TARGET_PS4_10};return true;}
bool rp_cleanup_failed(RpClient *c){return false;}
void rp_clear_active_record(RpClient *c){paired=0;}
RpClient *rp_create(void){assert(!client);client=1;state=RP_IDLE;paired=0;return (RpClient*)&client;}
void rp_destroy(RpClient *c){assert(!session&&client);client=0;}
bool rp_discover(RpClient *c){state=RP_FOUND;return true;}
RpError rp_error(RpClient *c){return RP_ERROR_NONE;}
bool rp_goto_bed(RpClient *c){return true;}
int rp_goto_bed_result(RpClient *c){return 1;}
bool rp_has_pair(const RpClient *c){return paired;}
bool rp_load_record(RpClient *c,const PairRecord *r){assert(!strcmp(r->address,"192.168.1.44")); paired=1;return true;}
bool rp_pair(RpClient *c,const uint8_t *account,const char *pin){assert(!strcmp(pin,"12345678"));state=RP_PAIRED;return true;}
bool rp_poll_stop(RpClient *c){assert(stop_ticks); if(--stop_ticks==0){session=false;stopped++;return true;}return false;}
bool rp_request_stop(RpClient *c){assert(!stop_ticks);stop_ticks=3;return true;}
bool rp_set_controller(RpClient *c,const ChiakiControllerState *s){return true;}
void rp_set_media_join_callback(RpClient *c,RpMediaJoinCallback cb,void *v) {}
bool rp_set_pair_target(RpClient *c,const char *ip,const char *name){return !strcmp(ip,"192.168.1.44");}
bool rp_set_stream_settings(RpClient *c,const AppSettings *s){requested=*s; return true;}
void rp_set_video_callback(RpClient *c,RpVideoCallback cb,void *u) {}
bool rp_start_attempt(RpClient *c) {
    assert(paired);
    started++;
    session=true;
    state=started==2 ? RP_LOGIN_PIN : RP_CONNECTED;
    return true;
}
bool rp_login_pin(RpClient *c,const char *pin) {
    assert(state==RP_LOGIN_PIN && !strcmp(pin,"0001"));
    state=RP_CONNECTED;
    return true;
}
RpState rp_state(RpClient *c){return state;}
SettingsWriter *settings_writer_create(const char *path){assert(!writer);writer=1;return (SettingsWriter*)&writer;}
void settings_writer_destroy(SettingsWriter *w){assert(writer==4);writer=0;}
bool settings_writer_join(SettingsWriter *w){assert(writer==2||writer==3);return ++writer==4;}
SettingsWriteStatus settings_writer_status(SettingsWriter *w){return (SettingsWriteStatus){1,1,1};}
void settings_writer_stop(SettingsWriter *w){assert(writer==1);writer=2;}
uint32_t settings_writer_submit(SettingsWriter *w,const AppSettings *s){assert(writer==1);return 1;}
bool video_pipeline_clear_top(VideoPipeline *v){assert(active);return true;}
VideoPipeline *video_pipeline_create(void){assert(!video);if(fail_video)return NULL;video=1;return (VideoPipeline*)&video;}
void video_pipeline_destroy(VideoPipeline *v){assert(!session); video=0;}
bool video_pipeline_join(VideoPipeline *v){return true;}
bool video_pipeline_present(VideoPipeline *v,uint16_t *dst){assert(active);return true;}
bool video_pipeline_present_ui(VideoPipeline *v,const uint16_t *p){assert(active);memcpy(top,p,sizeof(top));return true;}
bool video_pipeline_present_zoom(VideoPipeline *v,uint16_t *top,uint16_t *bottom,const ZoomPresentation *p){assert(active);connected_count++;return true;}
bool video_pipeline_push(VideoPipeline *v,const uint8_t *b,size_t n,unsigned w,unsigned h,int32_t lost){return true;}
bool video_pipeline_start(VideoPipeline *v){return true;}
VideoStats video_pipeline_stats(VideoPipeline *v){return (VideoStats){.width=640,.height=360,.presented=1};}
void video_pipeline_stop(VideoPipeline *v){}

static void run(uint32_t *keys,size_t size,int expected){
    k=0;ticks=0;active=1;script=keys;length=size;
    int result=playstation_run();
    fprintf(stderr,"keys=%zu, result=%d, started=%d, stopped=%d\n",k,result,started,stopped);
    assert(expected==result && !writer && !video && !client && !session && started==stopped);
    const unsigned char *buf=(const unsigned char*)&rp;
    for(size_t i=0;i<sizeof(rp);i++)assert(!buf[i]);
}
int main(void){
    assert(ui_skin_action(15,49)==-1 && ui_skin_action(160,60)==0);
    assert(ui_skin_action(200,100)==1 && ui_skin_action(200,187)==4);
    assert(ui_skin_setting(100,24)==0 && ui_skin_setting(140,43)==1);
    assert(ui_skin_setting(100,204)==-1);
    assert(ui_skin_cancel(160,200) && !ui_skin_cancel(160,179));
    uint32_t back[]={0,KEY_B,0,0};
    run(back,COUNT(back),PLAYSTATION_BACK);
    fail_video=true;run(back,COUNT(back),PLAYSTATION_ERROR);fail_video=false;
    uint32_t setup[]={0,KEY_A,0,KEY_A,0,0,0,0,KEY_START,0,KEY_UP,0,KEY_A,0,KEY_DOWN,0,KEY_A,0,0,0,0,0,0,0};
    run(setup,COUNT(setup),PLAYSTATION_BACK);
    assert(started==1&&connected_count>0&&swkbd==3);
    assert(requested.resolution==APP_RESOLUTION_360P && requested.fps==30);
    tap=(touchPosition){160,48};
    uint32_t again[]={0,KEY_Y,0,KEY_RIGHT,0,KEY_TOUCH,0,KEY_B,0,KEY_A,0,0,0,KEY_START,0,KEY_UP,0,KEY_A,0,KEY_UP,0,KEY_A,0,0,0,0,0,0,0,0};
    run(again,COUNT(again),PLAYSTATION_BACK);
    assert(started==2 && swkbd==4);
    assert(requested.resolution==APP_RESOLUTION_540P && requested.fps==60);
    uint32_t apt[]={0,KEY_A,0,0};
    run(apt,COUNT(apt),PLAYSTATION_EXIT);
    assert(started==3);
    run(back,COUNT(back),PLAYSTATION_BACK);
    puts("Mocked APT/GPU/HID/RP lifecycle passed.");
}
