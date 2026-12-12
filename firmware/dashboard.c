#include "dashboard.h"
#include "guide_tft.h"

typedef struct {
    uint16_t code;
    uint8_t width, advance;
    uint16_t offset;
} Glyph;
typedef struct {
    const Glyph *glyphs;
    const uint8_t *coverage;
    unsigned count, height, baseline;
} Typeface;

#include "ui_type.inc"
#include "ui_plates.inc"

enum { INK, PANEL, SLATE, RULE, GRAY, MIST, PALE, PAPER, BLUE, COBALT,
       ICE, AMBER, RUST, CORAL, WHITE, PERIWINKLE };
enum { WIDTH=320, HEIGHT=240, HISTORY=48, GAP=65535, FRONTISPIECE=5, TITLE=6, COVER_PLATE=4 };
static uint8_t surface[HEIGHT][WIDTH/2];
static uint32_t dirty[HEIGHT/8];
static unsigned sheet;
static uint16_t samples[HISTORY];
static unsigned head, used;
static bool new_sample;
static Dashboard latest, last;
static bool composed, received;

/* Sheets are run-length coded per row, so any rectangle can be put back from
   flash without keeping a second frame in RAM. Horizontal bounds are even. */
static void restore(unsigned x,unsigned y,unsigned w,unsigned h)
{
    unsigned first=x/2, end=(x+w)/2;
    for (unsigned row=y;row<y+h;++row) {
        const uint8_t *data=sheets[sheet]+sheet_rows[sheet][row];
        uint8_t *dst=surface[row];
        unsigned col=0;
        while (col<end) {
            unsigned op=*data++, n=(op&127u)+1;
            bool repeat=(op&128u)!=0;
            uint8_t value=repeat?*data++:0;
            for (unsigned k=0;k<n;++k,++col) {
                uint8_t v=repeat?value:*data++;
                if (col>=first && col<end) dst[col]=v;
            }
        }
    }
}
static void load_sheet(unsigned index)
{
    sheet=index;
    restore(0,0,WIDTH,HEIGHT);
    for (unsigned i=0;i<HEIGHT/8;++i) dirty[i]=0;
}
/* Plate frames are a plain run-length stream covering one rectangle. */
static void unpack_art(const uint8_t *data,unsigned x,unsigned y,unsigned w,unsigned h)
{
    unsigned block=0;
    bool repeat=false;
    uint8_t value=0;
    for (unsigned row=y;row<y+h;++row) {
        uint8_t *dst=&surface[row][x/2];
        for (unsigned j=0;j<w/2;++j) {
            if (!block) {
                unsigned op=*data++;
                block=(op&127u)+1;
                repeat=(op&128u)!=0;
                if (repeat) value=*data++;
            }
            *dst++=repeat?value:*data++;
            --block;
        }
    }
}

static unsigned at(unsigned x,unsigned y)
{
    uint8_t v=surface[y][x/2];
    return (x&1u)?v&15u:v>>4;
}
static void pixel(unsigned x,unsigned y,unsigned color)
{
    uint8_t *p=&surface[y][x/2];
    if (x&1u) *p=(uint8_t)((*p&0xf0u)|color);
    else *p=(uint8_t)((*p&15u)|(color<<4));
}
static void rect(unsigned x,unsigned y,unsigned w,unsigned h,unsigned color)
{
    for (unsigned row=y;row<y+h;++row)
        for (unsigned col=x;col<x+w;++col) pixel(col,row,color);
}
static void mark(unsigned x,unsigned y,unsigned w,unsigned h)
{
    unsigned first=x/16, count=(x+w-1)/16-first+1;
    uint32_t mask=((1u<<count)-1)<<first;
    for (unsigned i=y/8;i<=(y+h-1)/8;++i) dirty[i]|=mask;
}
static void present(unsigned x,unsigned y,unsigned w,unsigned h)
{
    /* All callers align horizontal endpoints to pairs of indexed pixels. */
    static uint16_t tile[WIDTH*4];
    while (h) {
        unsigned rows=h<4?h:4;
        uint16_t *out=tile;
        for (unsigned j=0;j<rows;++j) {
            const uint8_t *src=&surface[y+j][x/2];
            for (unsigned i=0;i<w/2;++i) {
                unsigned v=*src++;
                *out++=palette[v>>4]; *out++=palette[v&15u];
            }
        }
        guide_tft_pixels(x,y,w,rows,tile);
        h-=rows; y+=rows;
    }
}
static void flush(void)
{
    for (unsigned y=0;y<HEIGHT/8;++y) {
        uint32_t bits=dirty[y];
        if (!bits) continue;
        dirty[y]=0;
        unsigned x=0;
        while (bits) {
            while (!(bits&1)) { bits>>=1; ++x; }
            unsigned first=x;
            while (bits&1) { bits>>=1; ++x; }
            present(first*16,y*8,(x-first)*16,8);
        }
    }
}

static unsigned next_code(const char **s)
{
    const char *p=*s;
    unsigned code=(uint8_t)*p++;
    if ((code&0xe0u)==0xc0u && *p) code=((code&31u)<<6)|((uint8_t)*p++&63u);
    else if ((code&0xf0u)==0xe0u && p[0] && p[1]) {
        code=((code&15u)<<12)|(((uint8_t)p[0]&63u)<<6)|((uint8_t)p[1]&63u); p+=2;
    }
    *s=p;
    return code;
}
static const Glyph *glyph(const Typeface *f,unsigned code)
{
    for (unsigned i=0;i<f->count;++i) if (f->glyphs[i].code==code) return &f->glyphs[i];
    return 0;
}
/* Glyphs are placed on a baseline and blended into whatever is already printed
   beneath them, so readings can sit directly on the art. Returns the pen. */
static unsigned text(unsigned x,unsigned base,const char *s,const Typeface *f,unsigned fg)
{
    unsigned y=base-f->baseline;
    while (*s) {
        const Glyph *g=glyph(f,next_code(&s));
        if (!g) continue;
        const uint8_t *src=f->coverage+g->offset;
        unsigned k=0;
        for (unsigned row=0;row<f->height;++row) {
            for (unsigned col=0;col<g->width;++col,++k) {
                unsigned pair=src[k/2], level=(k&1u)?pair&15u:pair>>4;
                if (level && x+col<WIDTH) pixel(x+col,y+row,ramps[fg][at(x+col,y+row)][level]);
            }
        }
        x+=g->advance;
    }
    return x;
}
static unsigned measure(const char *s,const Typeface *f)
{
    unsigned w=0;
    while (*s) {
        const Glyph *g=glyph(f,next_code(&s));
        if (g) w+=g->advance;
    }
    return w;
}
static const char *digits(unsigned value,bool valid)
{
    static char buf[6];
    char *p=buf+5;
    *p=0;
    do { *--p=(char)('0'+value%10u); value/=10u; } while(value);
    return valid?p:"--";
}
static unsigned number(unsigned x,unsigned base,unsigned value,bool valid,const Typeface *f,unsigned fg)
{
    return text(x,base,digits(value,valid),f,fg);
}
void dashboard_sample_gas(uint16_t adc,bool available)
{
    samples[head]=available?adc:GAP;
    head=(head+1)%HISTORY;
    if (used<HISTORY) ++used;
    new_sample=true;
}
static bool alarm(const Dashboard *v) { return v->gas==GAS_ALERT || v->thermal_alert; }
/* The trace is printed across the cobalt disc: white inside it, cobalt outside. */
enum { CHART_X=PLOT_X-4, CHART_Y=22, CHART_W=WIDTH-4-CHART_X, CHART_H=PLOT_BOTTOM+4-CHART_Y };
static unsigned trace_y(unsigned adc) { return PLOT_BOTTOM-adc*(PLOT_BOTTOM-PLOT_TOP)/4095u; }
static bool on_disc(unsigned x,unsigned y)
{
    int dx=(int)x-DISC_X, dy=(int)y-DISC_Y;
    return dx*dx+dy*dy<=DISC_R*DISC_R;
}
static void ink(unsigned x,unsigned y,unsigned outside,unsigned inside)
{
    pixel(x,y,on_disc(x,y)?inside:outside);
}
static void chart(const Dashboard *v)
{
    restore(CHART_X,CHART_Y,CHART_W,CHART_H);
    unsigned threshold=trace_y(v->gas_limit);
    for (unsigned x=PLOT_X-2;x<WIDTH-8;x+=6)
        for (unsigned k=0;k<3;++k) ink(x+k,threshold,PERIWINKLE,ICE);
    bool alert=v->gas==GAS_ALERT;
    unsigned out=alert?RUST:COBALT, in=alert?CORAL:WHITE;
    unsigned previous=GAP;
    for (unsigned i=0;i<used;++i) {
        unsigned adc=samples[(head+HISTORY-used+i)%HISTORY];
        if (adc==GAP) { previous=GAP; continue; }
        unsigned y=trace_y(adc), x=PLOT_X+(HISTORY-used+i)*4;
        if (previous!=GAP) {
            unsigned prev_y=previous;
            for (unsigned k=1;k<=4;++k) {
                unsigned next_y=((4-k)*previous+k*y+2)/4;
                unsigned top=next_y<prev_y?next_y:prev_y;
                unsigned bottom=next_y>prev_y?next_y:prev_y;
                for (unsigned row=top;row<=bottom+1;++row) ink(x-4+k,row,out,in);
                prev_y=next_y;
            }
        }
        ink(x,y,out,in);
        if (i+1==used) {
            for (unsigned row=y+4;row<PLOT_BOTTOM;row+=3) ink(x,row,MIST,PERIWINKLE);
            bool disc=on_disc(x,y);
            rect(x-2,y-2,5,5,disc?in:out);
            pixel(x,y,disc?COBALT:WHITE);
        }
        previous=y;
    }
    new_sample=false;
    mark(CHART_X,CHART_Y,CHART_W,CHART_H);
}
static void mode_tag(const Dashboard *v)
{
    restore(176,2,140,16);
    bool red=alarm(v);
    const char *mode=v->automatic?"自动":"手动";
    const char *note=red?"报警":v->automatic?"AUTO":"MANUAL";
    const Typeface *nf=red?&body_font:&tiny_font;
    unsigned w=measure(mode,&body_font)+measure(note,nf)+14, x=314-w;
    rect(x,3,w,15,red?RUST:INK);
    unsigned pen=text(x+5,15,mode,&body_font,PAPER);
    text(pen+4,red?15:14,note,nf,red?WHITE:ICE);
    if (v->memory_error) text(x-measure("保存失败",&small_font)-6,15,"保存失败",&small_font,RUST);
    mark(176,2,140,16);
}
static void gas(const Dashboard *v)
{
    static const char *const states[]={"预热中","待启用","监测中","无信号","气体超限"};
    restore(10,94,108,46);
    bool alert=v->gas==GAS_ALERT;
    unsigned pen=number(12,120,v->gas_adc,v->gas_valid||v->gas_saturated,&reading_font,
                        alert?RUST:v->gas_saturated?AMBER:INK);
    text(pen+3,120,"ADC",&tiny_font,SLATE);
    pen=text(12,136,v->gas_saturated?"ADC HI":states[v->gas],&small_font,
             alert?RUST:v->gas==GAS_FAULT||v->gas_saturated?AMBER:SLATE);
    pen=text(pen+8,136,"阈值",&small_font,SLATE);
    number(pen+3,136,v->gas_limit,true,&small_font,COBALT);
    mark(10,94,108,46);
}
static void metric(unsigned k,unsigned n,bool valid,unsigned color)
{
    restore(cells[k],156,94,26);
    number(cells[k]+1,178,n,valid,&value_font,color);
    mark(cells[k],156,94,26);
}
static void output_strip(const Dashboard *v)
{
    restore(0,190,WIDTH,18);
    unsigned pen=number(52,203,v->fan,true,&body_font,WHITE);
    text(pen+2,203,"%",&small_font,GRAY);
    text(148,203,alarm(v)?"报警":v->lamp?"开":"关",&body_font,alarm(v)?CORAL:ICE);
    const char *note=v->page==UI_HOME?"SAMPLE 200 MS · DHT 3 S":"SAVED 1.5 S AFTER EDIT";
    text(312-measure(note,&tiny_font),202,note,&tiny_font,GRAY);
    mark(0,190,WIDTH,18);
}
static void hints(const Dashboard *v)
{
    restore(0,226,WIDTH,14);
    const char *left="K1 模式 · 长按 设置", *right="";
    if (v->page!=UI_HOME) {
        left="K1 返回 · 长按 下一项";
        right="K2 加 · 长按 减";
    } else if (v->gas==GAS_WAITING) right="长按K2 启用气敏";
    else if (!v->automatic && v->gas!=GAS_ALERT) right="K2 风扇 · 长按 照明";
    text(10,237,left,&small_font,SLATE);
    text(312-measure(right,&small_font),237,right,&small_font,COBALT);
    mark(0,226,WIDTH,14);
}
static void limits(const Dashboard *v)
{
    unsigned values[]={v->gas_limit,v->light_limit,v->temperature_limit,v->humidity_limit};
    unsigned index=(unsigned)v->page-1;
    restore(10,98,104,46);
    number(12,138,values[index],true,&display_font,INK);
    mark(10,98,104,46);
    for (unsigned i=0;i<4;++i) {
        unsigned x=8+78*i;
        restore(x,176,72,12);
        number(x+3,186,values[i],true,&body_font,i==index?INK:SLATE);
        mark(x,176,72,12);
    }
}
static void compose(bool all)
{
    const Dashboard *v=&latest;
    if (all || alarm(v)!=alarm(&last) || v->automatic!=last.automatic ||
        v->memory_error!=last.memory_error) mode_tag(v);
    bool state=all || v->gas!=last.gas || v->gas_saturated!=last.gas_saturated;
    if (v->page==UI_HOME) {
        if (state || v->gas_adc!=last.gas_adc || v->gas_valid!=last.gas_valid || v->gas_limit!=last.gas_limit) gas(v);
        if (state || new_sample || v->gas_limit!=last.gas_limit) chart(v);
        bool dht=all || v->dht_valid!=last.dht_valid;
        if (dht || v->temperature!=last.temperature) metric(0,v->temperature,v->dht_valid,INK);
        if (dht || v->humidity!=last.humidity) metric(1,v->humidity,v->dht_valid,INK);
        if (all || v->dark!=last.dark || v->light_adc!=last.light_adc || v->light_valid!=last.light_valid)
            metric(2,v->light_adc,v->light_valid,v->dark?AMBER:INK);
    } else if (all || v->gas_limit!=last.gas_limit || v->light_limit!=last.light_limit ||
               v->temperature_limit!=last.temperature_limit || v->humidity_limit!=last.humidity_limit) limits(v);
    if (all || v->fan!=last.fan || v->lamp!=last.lamp || alarm(v)!=alarm(&last)) output_strip(v);
    if (state || v->automatic!=last.automatic) hints(v);
    last=*v;
    composed=true;
}
typedef enum { STILL, PRINT_IN, COVER, TYPE_IN, HOLD, ENTER, RETURN, LEAF, ASSEMBLE, MODE } Motion;
static Motion motion;
static uint32_t started, clock_at;
static unsigned previous_phase;
static uint8_t underprint[TYPE_H][TYPE_W/2];

static void begin_motion(Motion next)
{
    motion=next;
    started=clock_at;
    previous_phase=0;
}
void dashboard_begin(uint32_t now)
{
    clock_at=now;
    guide_tft_fill(0,0,WIDTH,HEIGHT,palette[PAPER]);
    load_sheet(FRONTISPIECE);
    begin_motion(PRINT_IN);
}
/* A page arrives with its plate taken apart; ASSEMBLE puts the pieces back. */
static void open_page(Motion effect)
{
    load_sheet(latest.page);
    compose(true);
    if (effect!=STILL && latest.page!=UI_HOME)
        unpack_art(passes[latest.page-1][0],ART_X,ART_Y,ART_W,ART_H);
    /* A transition visits every pixel; the marks here describe its initial state. */
    for (unsigned i=0;i<HEIGHT/8;++i) dirty[i]=0;
    begin_motion(effect);
}
void dashboard_render(const Dashboard *v)
{
    bool navigate=received && latest.page!=v->page;
    bool mode=received && latest.automatic!=v->automatic;
    bool urgent=alarm(v) && (!received || !alarm(&latest) || latest.gas!=v->gas);
    latest=*v;
    received=true;
    if (urgent || (navigate && alarm(v))) {
        open_page(STILL);
        present(0,0,WIDTH,HEIGHT);
        return;
    }
    if (navigate) {
        Motion effect=v->page==UI_HOME?RETURN:!composed || last.page==UI_HOME?ENTER:LEAF;
        open_page(effect);
        return;
    }
    if (motion==PRINT_IN || motion==COVER || motion==TYPE_IN || motion==HOLD) {
        if (mode) open_page(ENTER);
        return;
    }
    if (!composed) {
        open_page(ENTER);
        return;
    }
    if (motion==STILL && mode) {
        /* Only the mode tab flips. Data and the alarm strip stay live. */
        compose(false);
        guide_tft_fill(176,2,140,16,palette[COBALT]);
        begin_motion(MODE);
    } else if (motion==STILL || motion==ASSEMBLE) {
        /* Live widgets never overlap the plate, so readings keep updating while it assembles. */
        compose(false);
        flush();
    }
}

/* Smoothstep runs in fixed point; frame drops advance directly to wall time. */
static unsigned span(unsigned t,unsigned lag,unsigned end,unsigned length)
{
    if (t<=lag) return 0;
    if (t>=end) return length;
    unsigned q=(t-lag)*256u/(end-lag);
    unsigned eased=q*q*(768u-2u*q)>>16;
    return length*eased/256u;
}
static void horizontal(unsigned x,unsigned y,unsigned w,unsigned h,
                       unsigned a,unsigned b,bool reverse,bool edge)
{
    a&=~1u; b&=~1u;
    if (a==b) return;
    unsigned left=reverse?x+w-b:x+a;
    present(left,y,b-a,h);
    /* The next reveal overwrites this fine cobalt leading edge. */
    if (edge && b<w) guide_tft_fill(reverse?x+w-b-2:x+b,y,2,h,palette[COBALT]);
}
static void vertical(unsigned x,unsigned y,unsigned w,unsigned h,unsigned a,unsigned b)
{
    if (b>a) present(x,y+h-b,w,b-a);
}
/* Plate frames are stepped by wall time; the final frame is the sheet itself. */
static void assemble(unsigned plate,unsigned x,unsigned y,unsigned w,unsigned h,unsigned old,unsigned now)
{
    unsigned a=old*ART_FRAMES/1000, b=now*ART_FRAMES/1000;
    if (a==b) return;
    if (b<ART_FRAMES) unpack_art(passes[plate][b],x,y,w,h);
    else restore(x,y,w,h);
    present(x,y,w,h);
}
/* A second ink plate lifts into register over the cover. Only the title
   rectangle needs backing storage, not a second LCD frame. */
static void register_type(unsigned y,unsigned h,unsigned lag,unsigned old,unsigned now)
{
    unsigned a=span(old,lag,lag+620,144), b=span(now,lag,lag+620,144);
    if (a==b) return;
    if (b==144) { present(TYPE_X,y,TYPE_W,h); return; }
    unsigned shift=(144-b)/16, opacity=b*15/144;
    static uint16_t line[TYPE_W];
    for (unsigned row=0;row<h;++row) {
        const uint8_t *back=underprint[y+row-TYPE_Y];
        for (unsigned x=0;x<TYPE_W;++x) {
            unsigned bit=(x&1u)?0:4;
            unsigned base=(back[x/2]>>bit)&15u, color=base;
            if (row>=shift) {
                unsigned sy=y+row-shift;
                unsigned fg=(surface[sy][(TYPE_X+x)/2]>>bit)&15u;
                unsigned original=(underprint[sy-TYPE_Y][x/2]>>bit)&15u;
                if (fg!=original) color=ramps[fg][base][opacity];
            }
            line[x]=palette[color];
        }
        guide_tft_pixels(TYPE_X,y+row,TYPE_W,1,line);
    }
}
/* The opening mask expands from the centre of the cover disc. Only newly
   exposed runs cross the LCD bus; endpoints are aligned to packed pixel pairs. */
static unsigned aperture_half(unsigned radius,unsigned dy)
{
    if (dy>=radius) return 0;
    unsigned square=radius*radius-dy*dy, lo=0, hi=radius+1;
    while (hi-lo>1) {
        unsigned mid=(lo+hi)/2;
        if (mid*mid<=square) lo=mid; else hi=mid;
    }
    return lo & ~1u;
}
static void aperture(unsigned old,unsigned now)
{
    unsigned a=span(old,0,1000,288), b=span(now,0,1000,288);
    if (a==b) return;
    for (unsigned y=0;y<HEIGHT;y+=4) {
        unsigned dy=y>COVER_CY?y-COVER_CY:COVER_CY-y;
        unsigned before=aperture_half(a,dy), after=aperture_half(b,dy);
        unsigned left0=before>COVER_CX?0:COVER_CX-before, left1=after>COVER_CX?0:COVER_CX-after;
        unsigned right0=before>WIDTH-COVER_CX?WIDTH:COVER_CX+before;
        unsigned right1=after>WIDTH-COVER_CX?WIDTH:COVER_CX+after;
        if (left1<left0) present(left1,y,left0-left1,4);
        if (right1>right0) present(right0,y,right1-right0,4);
    }
}
static void step_frame(unsigned old,unsigned now)
{
    if (motion==PRINT_IN) aperture(old,now);
    else if (motion==COVER) {
        /* The cover's last frame comes from the title sheet, which shares it. */
        if (now==1000) sheet=TITLE;
        assemble(COVER_PLATE,COVER_X,COVER_Y,COVER_W,COVER_H,old,now);
    } else if (motion==ASSEMBLE) {
        assemble((unsigned)latest.page-1,ART_X,ART_Y,ART_W,ART_H,old,now);
    } else if (motion==TYPE_IN) {
        for (unsigned i=0;i<sizeof type_bands/sizeof type_bands[0];++i)
            register_type(type_bands[i][0],type_bands[i][1],i*95,old,now);
    } else if (motion==LEAF) {
        /* The plate and the index turn at different speeds, from a shared baseline. */
        for (unsigned x=0;x<WIDTH;x+=16) {
            unsigned lag=x<160?x/2:140+(x-160)/2;
            vertical(x,0,16,HEIGHT,span(old,lag,lag+760,HEIGHT),span(now,lag,lag+760,HEIGHT));
        }
    } else if (motion==MODE) {
        horizontal(176,2,140,16,span(old,0,1000,140),span(now,0,1000,140),false,false);
    } else {
        bool reverse=motion==ENTER;
        for (unsigned y=0;y<HEIGHT;y+=8) {
            unsigned lag=y/2;
            unsigned end=lag+875;
            horizontal(0,y,WIDTH,8,span(old,lag,end,WIDTH),span(now,lag,end,WIDTH),reverse,true);
        }
    }
}
void dashboard_animate(uint32_t now)
{
    clock_at=now;
    if (motion==STILL) return;
    uint32_t elapsed=now-started;
    if (motion==HOLD) {
        if (elapsed>=520 && received) open_page(RETURN);
        return;
    }
    static const uint16_t durations[]={0,520,380,760,0,380,380,320,360,176};
    unsigned duration=durations[motion];
    unsigned phase=elapsed>=duration?1000:elapsed*1000/duration;
    step_frame(previous_phase,phase);
    previous_phase=phase;
    if (phase!=1000) return;
    if (motion==PRINT_IN) begin_motion(COVER);
    else if (motion==COVER) {
        for (unsigned y=0;y<TYPE_H;++y)
            for (unsigned x=0;x<TYPE_W/2;++x)
                underprint[y][x]=surface[TYPE_Y+y][TYPE_X/2+x];
        load_sheet(TITLE);
        begin_motion(TYPE_IN);
    } else if (motion==TYPE_IN) {
        present(0,0,WIDTH,HEIGHT);
        begin_motion(HOLD);
    } else if ((motion==ENTER || motion==LEAF) && latest.page!=UI_HOME) begin_motion(ASSEMBLE);
    else {
        motion=STILL;
        compose(false);
        flush();
    }
}
