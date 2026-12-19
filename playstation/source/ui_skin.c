#include "ui_skin.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint32_t offset; uint8_t width,height; int8_t x,y; uint8_t advance; } UiGlyph;
typedef struct { unsigned size; const unsigned char *pixels; const UiGlyph *glyphs; } UiFont;
#include "ui_fonts.h"
typedef struct { uint16_t *pixels; unsigned width,height; bool column_major; } Canvas;
static struct {
    bool active,items[30],selected[30];
    unsigned row,column;
    UiSkinKind kind;
    char rows[30][41];
    unsigned wifi;
    char profile[24];
} screen;
static uint16_t rgb(unsigned r,unsigned g,unsigned b) { return (uint16_t)((r>>3)<<11|(g>>2)<<5|(b>>3)); }
static uint16_t *pixel(Canvas *c,int x,int y)
{
    if(x<0 || y<0 || (unsigned)x>=c->width || (unsigned)y>=c->height) return NULL;
    return c->pixels+(c->column_major ? (unsigned)x*c->height+c->height-1-(unsigned)y : (unsigned)y*c->width+(unsigned)x);
}
static void blend(Canvas *c,int x,int y,uint16_t color,unsigned alpha)
{
    uint16_t *p=pixel(c,x,y); if(!p || !alpha) return;
    if(alpha==255) { *p=color; return; }
    unsigned r=((*p>>11)*(255-alpha)+(color>>11)*alpha+127)/255;
    unsigned g=(((*p>>5)&63)*(255-alpha)+((color>>5)&63)*alpha+127)/255;
    unsigned b=((*p&31)*(255-alpha)+(color&31)*alpha+127)/255;
    *p=(uint16_t)(r<<11|g<<5|b);
}
static void rect(Canvas *c,int x,int y,int w,int h,uint16_t color)
{
    for(int iy=0;iy<h;iy++) for(int ix=0;ix<w;ix++) blend(c,x+ix,y+iy,color,255);
}
static void pill(Canvas *c,int x,int y,int w,int h,uint16_t color)
{
    rect(c,x+3,y,w-6,h,color);rect(c,x,y+3,w,h-6,color);
    rect(c,x+1,y+1,w-2,h-2,color);
}
static const UiFont *font(unsigned size)
{
    for(unsigned i=0;i<sizeof(fonts)/sizeof(fonts[0]);i++) if(fonts[i].size==size) return &fonts[i];
    return &fonts[1];
}
static unsigned width(const char *text,unsigned size)
{
    unsigned result=0;const UiFont *f=font(size);
    for(const unsigned char *p=(const unsigned char *)text;*p;p++) result+=f->glyphs[*p>=32 && *p<127 ? *p-32 : '?'-32].advance;
    return result;
}
static void text(Canvas *c,int x,int y,const char *s,unsigned size,uint16_t color,int limit)
{
    const UiFont *f=font(size);int cursor=x;
    for(const unsigned char *p=(const unsigned char *)s;*p;p++) {
        const UiGlyph *g=&f->glyphs[*p>=32 && *p<127 ? *p-32 : '?'-32];
        if(cursor+g->advance>limit) break;
        for(unsigned gy=0;gy<g->height;gy++) for(unsigned gx=0;gx<g->width;gx++)
            blend(c,cursor+g->x+(int)gx,y+g->y+(int)gy,color,f->pixels[g->offset+gy*g->width+gx]);
        cursor+=g->advance;
    }
}
/* The handheld stores colors in RGB565. Dither the sky to avoid broad bands. */
static void sky(Canvas *c,int x,int y,int w,int h,unsigned r,unsigned g,unsigned b)
{
    static const unsigned noise[]={0,4,1,5,6,2,7,3};
    for(int j=0;j<h;j++) for(int i=0;i<w;i++) {
        unsigned d=noise[(i&3)+4*(j&1)];
        *pixel(c,x+i,y+j)=rgb(9+r*j/h+d,16+g*j/h+d/2,36+b*j/h+d);
    }
    for(int i=0;i<w/2;i++) {
        int sx=(i*137+31)%w,sy=(i*i*13+i*7+9)%h;
        blend(c,x+sx,y+sy,rgb(220,239,255),50+i%161);
    }
}
static void disc(Canvas *c,int x,int y,int radius,uint16_t color)
{
    for(int j=-radius;j<=radius;j++) for(int i=-radius;i<=radius;i++)
        if(i*i+j*j<=radius*radius) blend(c,x+i,y+j,color,255);
}
static void center(Canvas *c,int x,int y,const char *s,unsigned size,uint16_t color)
{
    text(c,x-(int)width(s,size)/2,y,s,size,color,c->width);
}
static void signal_bars(Canvas *c,int x,int y,unsigned bars)
{
    for(unsigned i=0;i<3;i++)
        rect(c,x+6*i,y+8-4*i,4,4+i*4,i<bars ? rgb(222,255,78) : rgb(74,88,114));
}

static void background(Canvas *c)
{
    sky(c,0,0,320,240,18,13,26);
}
void ui_skin_begin(UiSkinKind kind,unsigned wifi,const char *resolution,unsigned fps)
{
    memset(&screen,0,sizeof(screen));screen.active=true;screen.kind=kind;
    for(unsigned r=0;r<30;r++) memset(screen.rows[r],' ',40);
    screen.wifi=wifi>3 ? 3 : wifi;
    snprintf(screen.profile,sizeof(screen.profile),"%s / %u fps",resolution,fps);
}
void ui_skin_at(unsigned row,unsigned column)
{
    if(screen.active) { screen.row=row;screen.column=column; }
}
void ui_skin_write(const char *s)
{
    if(!screen.active || !s || (unsigned char)*s==27) return;
    for(;*s;s++) {
        if(*s=='\n') { screen.row++;screen.column=0;continue; }
        if(*s=='\r') { screen.column=0;continue; }
        if(screen.column>=40) { screen.column=0;screen.row++; }
        if(screen.row<30) screen.rows[screen.row][screen.column]=*s;
        screen.column++;
    }
}
void ui_skin_item(unsigned row,bool selected)
{
    if(screen.active && row<30) { screen.items[row]=true;screen.selected[row]=selected; }
}
static void trim(char *line)
{
    size_t n=strlen(line);while(n && line[n-1]==' ') line[--n]=0;
}
#define LIME rgb(222,255,78)
#define WHITE rgb(244,248,255)
#define DIM rgb(181,198,226)
#define INK rgb(11,18,35)
#define CORAL rgb(255,101,112)

typedef struct { int x,y,w,h; } Button;
static const Button actions[]={
    {14,50,292,36}, {14,90,292,23}, {14,115,292,23},
    {14,140,292,23}, {14,165,292,23}
};
static const Button cancel={50,180,220,44};
static bool inside(Button b,int x,int y)
{
    return x>=b.x && x<b.x+b.w && y>=b.y && y<b.y+b.h;
}
int ui_skin_action(int x,int y)
{
    for(unsigned i=0;i<sizeof(actions)/sizeof(*actions);i++)
        if(inside(actions[i],x,y)) return (int)i;
    return -1;
}
bool ui_skin_cancel(int x,int y) { return inside(cancel,x,y); }

static void facts(Canvas *c)
{
    char count[12];
    snprintf(count,sizeof(count),"%u/3",screen.wifi);
    rect(c,0,0,320,44,rgb(26,36,59));
    rect(c,0,43,320,1,rgb(69,82,109));
    rect(c,159,7,1,29,rgb(69,82,109));
    center(c,80,3,"WI-FI",10,DIM);
    signal_bars(c,55,22,screen.wifi);
    text(c,80,17,count,14,WHITE,140);
    center(c,240,3,"STREAM PROFILE",10,DIM);
    center(c,240,17,screen.profile,14,WHITE);
}
static void ready(Canvas *c)
{
    facts(c);
    for(unsigned i=0;i<5;i++) {
        Button b=actions[i];
        unsigned row=3+2*i;
        bool focus=screen.selected[row];
        uint16_t fill=focus ? (i==4 ? CORAL : LIME) : rgb(36,47,72);
        uint16_t fg=focus ? INK : WHITE;
        pill(c,b.x,b.y,b.w,b.h,fill);
        if(!i) {
            center(c,160,b.y+7,screen.rows[row]+2,14,fg);
            for(int j=-5;j<=5;j++) rect(c,31,b.y+18+j,10-abs(j)*2,1,fg);
        } else {
            text(c,28,b.y+4,screen.rows[row]+2,11,fg,270);
            text(c,281,b.y+3,">",11,focus ? INK : DIM,302);
        }
    }
    if(screen.rows[16][0] || screen.rows[20][0]) {
        for(unsigned r=16;r<=20;r++)
            text(c,15,191+(int)(r-16)*9,screen.rows[r],8,r==20 ? CORAL : WHITE,308);
    } else {
        center(c,160,202,"A  Open       Y  Settings       B  Kasumi",11,DIM);
    }
}
enum { SETTINGS_Y=24, SETTINGS_STEP=18, SETTINGS_ROWS=10 };
int ui_skin_setting(int x,int y)
{
    if(x<10 || x>=310 || y<SETTINGS_Y || y>=SETTINGS_Y+SETTINGS_STEP*SETTINGS_ROWS) return -1;
    return (y-SETTINGS_Y)/SETTINGS_STEP;
}
static void settings(Canvas *c)
{
    text(c,14,1,"Settings",14,WHITE,145);
    text(c,188,5,"B   Back",10,DIM,270);
    text(c,251,5,"A   Edit",10,LIME,315);
    for(int i=0;i<SETTINGS_ROWS;i++) {
        int row=3+2*i,y=SETTINGS_Y+i*SETTINGS_STEP;
        bool focus=screen.selected[row];
        pill(c,10,y,300,17,focus ? LIME : rgb(36,47,72));
        char *label=screen.rows[row]+2;
        char *value=strstr(label,": ");
        if(value) {
            *value=0;
            value+=2;
            text(c,294-(int)width(value,11),y+1,value,11,focus ? INK : LIME,304);
        }
        text(c,21,y+1,label,11,focus ? INK : WHITE,213);
    }
    center(c,160,206,screen.rows[23],10,DIM);
    center(c,160,222,screen.rows[29][0] ? screen.rows[29] : "Left / Right to change",10,
           screen.rows[29][0] ? CORAL : WHITE);
}
static void connecting(Canvas *c)
{
    facts(c);
    pill(c,14,57,292,107,rgb(36,47,72));
    rect(c,144,57,32,2,LIME);
    center(c,160,68,screen.rows[0],14,WHITE);
    for(int i=0;i<4;i++)
        center(c,160,96+i*14,screen.rows[13+i],10,DIM);
    pill(c,cancel.x,cancel.y,cancel.w,cancel.h,CORAL);
    center(c,160,191,"B   CANCEL",14,INK);
}
/* Draw directly over a live magnifier frame. Only the requested text row
 * changes and the host app retains its stdout/stderr devices. */
void ui_skin_caption(uint16_t *bottom,unsigned row,const char *line)
{
    if(row>=30) return;
    Canvas c={bottom,320,240,true};
    int y=(int)row*8;
    rect(&c,0,y,(int)width(line,8)+8,8,rgb(7,12,24));
    text(&c,4,y,line,8,rgb(235,242,255),316);
}
void ui_skin_end(uint16_t *bottom)
{
    if(!screen.active) return;
    screen.active=false;
    Canvas c={bottom,320,240,true};background(&c);
    for(unsigned r=0;r<30;r++) trim(screen.rows[r]);
    if(screen.kind==UI_SKIN_SETTINGS) { settings(&c);return; }
    if(screen.kind==UI_SKIN_CONNECT) { connecting(&c);return; }
    if(screen.kind==UI_SKIN_READY) { ready(&c);return; }
    uint16_t white=rgb(235,242,255),muted=rgb(151,167,191),accent=LIME;
    rect(&c,0,0,4,19,accent);
    text(&c,14,0,screen.rows[0],14,white,309);
    for(unsigned r=1;r<30;r++) {
        if(!screen.rows[r][0]) continue;
        const char *line=screen.rows[r];int y=(int)r*8-1;
        unsigned size=8;
        if(screen.kind==UI_SKIN_HELP) {
            if(r==1) { text(&c,263,4,line,8,muted,316);continue; }
            if(r>=3 && r<=23) { y=27+((int)r-3)*17/2;size=10; }
            else if(r>=27) y=219+((int)r-27)*10;
        }
        if(screen.items[r]) {
            bool dense=(screen.kind==UI_SKIN_DENSE && r>=3 && r<=15) ||
                (screen.kind==UI_SKIN_CONSOLES && r>=3 && r<=10);
            size=dense ? 8 : 11;
            if(screen.selected[r]) {
                if(dense) rect(&c,11,y+1,298,8,rgb(53,74,98));
                else pill(&c,11,y,298,15,rgb(53,74,98));
                rect(&c,11,y+2,2,dense ? 6 : 11,accent);
            }
            line+=2;
        }
        uint16_t color=r>=25 ? muted : white;
        if(r==29) color=rgb(255,190,132);
        text(&c,17,y,line,size,color,308);
    }
}
/* A moonlit ridge and a miniature controller cover. No texture allocation
 * or file access while the stream is starting. */
static void landscape(Canvas *c)
{
    sky(c,0,0,400,184,44,54,93);
    disc(c,362,54,22,rgb(92,120,171));
    disc(c,362,54,19,rgb(255,242,203));
    const int ridge[][11]={
        {96,80,104,117,143,149,152,144,118,101,122},
        {119,102,125,141,154,162,164,154,141,132,102},
        {128,145,146,157,169,177,176,169,156,147,132}
    };
    const uint16_t colors[]={rgb(55,74,124),rgb(33,49,87),rgb(17,26,48)};
    for(int layer=0;layer<3;layer++) for(int x=0;x<400;x++) {
        const int *r=&ridge[layer][x/40];
        int y=r[0]+(r[1]-r[0])*(x%40)/40+((x*37+x*x/9)%5)+abs(x%26-13)/3;
        rect(c,x,y,1,184-y,colors[layer]);
    }
    for(int x=314;x<400;x+=7) {
        int base=171-(x-314)/3, height=5+(x*x%15);
        for(int i=0;i<height;i++) rect(c,x-i/4,base-height+i,1+2*(i/4),1,colors[2]);
    }
    rect(c,0,184,400,56,INK);
}
static void cover(Canvas *c,const char *model)
{
    pill(c,26,39,108,134,LIME);
    sky(c,29,42,102,128,57,91,186);
    center(c,80,53,model,18,WHITE);
    /* Grips, face, thumbsticks, D-pad and face buttons. */
    for(int i=0;i<24;i++) {
        disc(c,56-i/4,103+i,12-i/6,WHITE);
        disc(c,104+i/4,103+i,12-i/6,WHITE);
    }
    pill(c,55,91,50,26,WHITE);
    pill(c,68,91,24,10,rgb(102,143,200));
    pill(c,64,105,32,13,INK);
    for(int x=70;x<=90;x+=20) {
        disc(c,x,112,8,INK);
        disc(c,x,112,5,rgb(74,89,119));
    }
    rect(c,51,101,11,3,INK);
    rect(c,55,97,3,11,INK);
    for(int i=-1;i<=1;i+=2) {
        disc(c,104+5*i,102,2,INK);
        disc(c,104,102+5*i,2,INK);
    }
    center(c,80,146,"REMOTE PLAY",10,WHITE);
}
const uint16_t *ui_skin_top(const char *model,const char *name,const char *status,
                            const char *detail,unsigned stage)
{
    static uint16_t image[400u*240u];
    Canvas c={image,400,240,false};
    landscape(&c);
    rect(&c,0,0,400,24,INK);
    signal_bars(&c,14,6,screen.wifi);
    center(&c,200,4,"KASUMI",11,WHITE);
    text(&c,345,5,"3DSRP",10,DIM,396);
    cover(&c,model);
    pill(&c,154,48,16,16,LIME);
    disc(&c,162,56,4,INK);
    text(&c,178,47,status,11,WHITE,394);
    static const unsigned sizes[]={22,18,14,11,10,8};
    unsigned size=0;
    while(size+1<sizeof(sizes)/sizeof(*sizes) && width(name,sizes[size])>233) size++;
    char display[36];
    snprintf(display,sizeof(display),"%.31s",name);
    if(width(display,sizes[size])>233) {
        size_t length=strlen(display);
        while(length && width(display,sizes[size])>233) strcpy(display+--length,"...");
    }
    text(&c,153,78,display,sizes[size],LIME,390);
    text(&c,154,116,detail,11,WHITE,397);
    static const char *const steps[]={"READY","FIND","LINK","STREAM"};
    rect(&c,71,188,258,2,rgb(71,86,116));
    rect(&c,71,188,86*stage,2,LIME);
    for(unsigned i=0;i<4;i++) {
        int x=71+i*86;
        disc(&c,x,189,i==stage ? 6 : 4,i<=stage ? LIME : DIM);
        if(i>=stage) disc(&c,x,189,i==stage ? 3 : 2,INK);
        center(&c,x,199,steps[i],10,i==stage ? LIME : WHITE);
    }
    center(&c,200,219,stage ? "B  Cancel       START  Kasumi" : "PS4 / PS5 Remote Play",11,DIM);
    return image;
}
