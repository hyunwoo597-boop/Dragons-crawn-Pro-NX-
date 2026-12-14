#include "dcp_touchscreen.h"
#include "dcp_pad_buttons.h"
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TAP_MAX_NS 300000000ull
#define TAP_RADIUS (DCP_TOUCH_RES_X/32)
/* The game polls the pad once per frame, so the click is held for a few reads. */
#define CLICK_READS 3

typedef enum { CONTACT_NONE, CONTACT_DOWN, CONTACT_LIFTED } Contact;

/* PS4NX: absolute pointer. The game moves its pointer only by the difference between a finger's positions on two
 * reads, scaled by its cursor gain. To put the pointer under a touch, a synthetic finger first drives it into the
 * top-left corner (where the game stops it) and then out by the touch position; while the finger stays down the pointer
 * follows it 1:1. */
#define ABS_GAIN 0.6f            /* the game's cursor gain at its default Cursor Speed 3 (see dcp_mouse.c) */
#define ABS_STEP_X (DCP_TOUCH_RES_X/3)
#define ABS_STEP_Y (DCP_TOUCH_RES_Y/3)
#define ABS_EDGE_X (DCP_TOUCH_RES_X/10)
#define ABS_EDGE_Y (DCP_TOUCH_RES_Y/10)
#define ABS_HOME_X (-1920.0f-240.0f)
#define ABS_HOME_Y (-1080.0f-240.0f)

typedef struct {
    int active;            /* a touch is being turned into pointer moves */
    int homing;            /* the corner run is not finished */
    float home_x, home_y;  /* game pixels of the corner run left (negative) */
    float pend_x, pend_y;  /* game pixels to move after it */
    int finger;            /* the synthetic finger is down */
    float fx, fy;          /* its position, touch units */
    uint8_t id;
    int released;          /* the real finger lifted */
    int click_reads;       /* reads of touchpad click once the pointer arrived */
    float last_x, last_y;  /* the real finger, game pixels */
} AbsDriver;

static atomic_int absolute_mode = 1;

struct DcpTouchscreen {
    atomic_flag lock;
    AbsDriver abs;
    int blocked;
    Contact contact;
    uint64_t finger;
    uint64_t down_ns;
    uint16_t x, y, start_x, start_y;
    int moved;
    int shown;       /* reads that carried this contact */
    int click_reads; /* reads left holding the tap's click */
    uint8_t id;
};

static void state_lock(DcpTouchscreen *s) { while (atomic_flag_test_and_set_explicit(&s->lock,memory_order_acquire)) {} }
static void state_unlock(DcpTouchscreen *s) { atomic_flag_clear_explicit(&s->lock,memory_order_release); }

DcpTouchscreen *dcp_touchscreen_new(void) {
    DcpTouchscreen *s=calloc(1,sizeof(*s));
    if (s) atomic_flag_clear(&s->lock);
    return s;
}
void dcp_touchscreen_free(DcpTouchscreen *s) { free(s); }

DcpTouchscreen *dcp_touchscreen_global(void) {
    static _Atomic(DcpTouchscreen *) global;
    DcpTouchscreen *state=atomic_load(&global);
    if (state) return state;
    DcpTouchscreen *created=dcp_touchscreen_new(), *expected=NULL;
    if (!created) abort();
    const char *mode=getenv("DCP_TOUCH_ABS"); /* nx.ini TOUCH_ABS, from the Options menu */
    if (mode && mode[0]=='0') atomic_store(&absolute_mode,0);
    if (atomic_compare_exchange_strong(&global,&expected,created)) return created;
    dcp_touchscreen_free(created);
    return expected;
}

DcpTouchArea dcp_touch_area_from_pixels(int x, int y, int width, int height, int surface_width, int surface_height) {
    const DcpTouchArea whole={0.0f,0.0f,1.0f,1.0f};
    if (width<=0 || height<=0 || surface_width<=0 || surface_height<=0) return whole;
    const float sw=(float)surface_width, sh=(float)surface_height;
    return (DcpTouchArea){(float)x/sw,(float)y/sh,(float)width/sw,(float)height/sh};
}

static float clamp01(float v) { return v<0.0f ? 0.0f : v>1.0f ? 1.0f : v; }

int dcp_touch_point(DcpTouchArea area, float window_x, float window_y, uint16_t *x, uint16_t *y) {
    if (!(area.width>0.0f) || !(area.height>0.0f)) area=(DcpTouchArea){0.0f,0.0f,1.0f,1.0f};
    const float u=(window_x-area.x)/area.width, v=(window_y-area.y)/area.height;
    const int inside=u>=0.0f && u<=1.0f && v>=0.0f && v<=1.0f;
    *x=(uint16_t)lroundf(clamp01(u)*(float)DCP_TOUCH_MAX_X);
    *y=(uint16_t)lroundf(clamp01(v)*(float)DCP_TOUCH_MAX_Y);
    return inside;
}

static void clear_contact(DcpTouchscreen *s) {
    s->contact=CONTACT_NONE;
    s->click_reads=0;
    memset(&s->abs,0,sizeof(s->abs));
}

void dcp_touchscreen_set_absolute(int on) { atomic_store(&absolute_mode,on!=0); }
int dcp_touchscreen_absolute(void) { return atomic_load(&absolute_mode); }

/* The finger's place on the game picture in game pixels (1920 x 1080). */
static void game_point(DcpTouchArea area, float x, float y, float *gx, float *gy) {
    if (!(area.width>0.0f) || !(area.height>0.0f)) area=(DcpTouchArea){0.0f,0.0f,1.0f,1.0f};
    *gx=clamp01((x-area.x)/area.width)*1920.0f;
    *gy=clamp01((y-area.y)/area.height)*1080.0f;
}

static float clampf_(float v, float lo, float hi) { return v<lo ? lo : v>hi ? hi : v; }

/* One read of the absolute driver: a finger down, moving, lifted (to start over from the other side), or done. */
static void abs_sample(DcpTouchscreen *s, DcpTouchSample *out) {
    AbsDriver *a=&s->abs;
    const float px_per_unit_x=ABS_GAIN*1920.0f/(float)DCP_TOUCH_RES_X;
    const float px_per_unit_y=ABS_GAIN*1080.0f/(float)DCP_TOUCH_RES_Y;
    float want_x, want_y; /* game pixels this stage still needs */
    if (a->homing) {
        want_x=a->home_x; want_y=a->home_y;
        if (want_x>-1.0f && want_y>-1.0f) { a->homing=0; want_x=a->pend_x; want_y=a->pend_y; }
    } else {
        want_x=a->pend_x; want_y=a->pend_y;
    }
    const int moving=fabsf(want_x)>=1.0f || fabsf(want_y)>=1.0f;
    if (!moving && a->released) {
        if (a->click_reads>0) {
            --a->click_reads;
            out->buttons=BTN_TOUCHPAD;
            if (a->finger) { out->touch=1; out->x=(uint16_t)a->fx; out->y=(uint16_t)a->fy; out->id=a->id; }
            return;
        }
        clear_contact(s);
        return;
    }
    if (!a->finger) {
        /* Down where the stage has the most room: away from the side it moves to. */
        a->fx=want_x<-0.5f ? (float)(DCP_TOUCH_MAX_X-ABS_EDGE_X) : want_x>0.5f ? (float)ABS_EDGE_X : (float)(DCP_TOUCH_MAX_X/2);
        a->fy=want_y<-0.5f ? (float)(DCP_TOUCH_MAX_Y-ABS_EDGE_Y) : want_y>0.5f ? (float)ABS_EDGE_Y : (float)(DCP_TOUCH_MAX_Y/2);
        a->id=(uint8_t)((s->id+1+a->id)&0x7f);
        a->finger=1;
    } else if (moving) {
        const float ux=clampf_(want_x/px_per_unit_x,-(float)ABS_STEP_X,(float)ABS_STEP_X);
        const float uy=clampf_(want_y/px_per_unit_y,-(float)ABS_STEP_Y,(float)ABS_STEP_Y);
        const float nx=clampf_(a->fx+ux,0.0f,(float)DCP_TOUCH_MAX_X), ny=clampf_(a->fy+uy,0.0f,(float)DCP_TOUCH_MAX_Y);
        const float mx=(nx-a->fx)*px_per_unit_x, my=(ny-a->fy)*px_per_unit_y;
        if (fabsf(nx-a->fx)<0.5f && fabsf(ny-a->fy)<0.5f) {
            a->finger=0; /* at an edge: lift for one read, then land on the other side */
            return;
        }
        a->fx=nx; a->fy=ny;
        if (a->homing) { a->home_x-=mx; a->home_y-=my; if (a->home_x>0) a->home_x=0; if (a->home_y>0) a->home_y=0; }
        else { a->pend_x-=mx; a->pend_y-=my; }
    }
    out->touch=1;
    out->x=(uint16_t)lroundf(a->fx);
    out->y=(uint16_t)lroundf(a->fy);
    out->id=a->id;
    out->new_contact=0;
}

static void follow(DcpTouchscreen *s, DcpTouchArea area, float x, float y) {
    dcp_touch_point(area,x,y,&s->x,&s->y);
    if (abs((int)s->x-(int)s->start_x)>TAP_RADIUS || abs((int)s->y-(int)s->start_y)>TAP_RADIUS) s->moved=1;
}

void dcp_touchscreen_down(DcpTouchscreen *s, uint64_t finger, DcpTouchArea area, float x, float y, uint64_t time_ns) {
    uint16_t tx, ty;
    if (!dcp_touch_point(area,x,y,&tx,&ty)) return;
    state_lock(s);
    if (!s->blocked && s->contact!=CONTACT_DOWN) {
        s->contact=CONTACT_DOWN;
        s->finger=finger;
        s->down_ns=time_ns;
        s->x=s->start_x=tx;
        s->y=s->start_y=ty;
        s->moved=0;
        s->shown=0;
        s->click_reads=0;
        s->id=(uint8_t)((s->id+1)&0x7f);
        if (atomic_load(&absolute_mode)) {
            AbsDriver *a=&s->abs;
            const int keep_finger=a->active && a->finger;
            const float fx=a->fx, fy=a->fy;
            const uint8_t id=a->id;
            memset(a,0,sizeof(*a));
            a->active=1;
            a->homing=1;
            a->home_x=ABS_HOME_X; a->home_y=ABS_HOME_Y;
            game_point(area,x,y,&a->pend_x,&a->pend_y);
            a->last_x=a->pend_x; a->last_y=a->pend_y;
            a->finger=keep_finger; a->fx=fx; a->fy=fy; a->id=id;
        }
    }
    state_unlock(s);
}

void dcp_touchscreen_motion(DcpTouchscreen *s, uint64_t finger, DcpTouchArea area, float x, float y) {
    state_lock(s);
    if (s->contact==CONTACT_DOWN && s->finger==finger) {
        follow(s,area,x,y);
        if (s->abs.active) { /* the pointer follows the finger 1:1 */
            float gx, gy;
            game_point(area,x,y,&gx,&gy);
            s->abs.pend_x+=gx-s->abs.last_x; s->abs.pend_y+=gy-s->abs.last_y;
            s->abs.last_x=gx; s->abs.last_y=gy;
        }
    }
    state_unlock(s);
}

void dcp_touchscreen_up(DcpTouchscreen *s, uint64_t finger, DcpTouchArea area, float x, float y, uint64_t time_ns) {
    state_lock(s);
    if (s->contact==CONTACT_DOWN && s->finger==finger) {
        follow(s,area,x,y);
        const int tap=!s->moved && time_ns>=s->down_ns && time_ns-s->down_ns<=TAP_MAX_NS;
        s->contact=CONTACT_LIFTED;
        s->click_reads=tap ? CLICK_READS : 0;
        if (s->abs.active) {
            float gx, gy;
            game_point(area,x,y,&gx,&gy);
            s->abs.pend_x+=gx-s->abs.last_x; s->abs.pend_y+=gy-s->abs.last_y;
            s->abs.last_x=gx; s->abs.last_y=gy;
            s->abs.released=1;
            s->abs.click_reads=tap ? CLICK_READS : 0;
        }
    }
    state_unlock(s);
}

void dcp_touchscreen_cancel(DcpTouchscreen *s, uint64_t finger) {
    state_lock(s);
    if (s->contact!=CONTACT_NONE && s->finger==finger) clear_contact(s);
    state_unlock(s);
}

void dcp_touchscreen_block(DcpTouchscreen *s, int blocked) {
    state_lock(s);
    s->blocked=blocked!=0;
    if (s->blocked) clear_contact(s);
    state_unlock(s);
}

void dcp_touchscreen_release_all(DcpTouchscreen *s) {
    state_lock(s);
    clear_contact(s);
    state_unlock(s);
}

/* A lifted contact is still shown once if no read saw it, so a tap shorter than a frame moves the cursor before the
 * click lands. */
void dcp_touchscreen_sample(DcpTouchscreen *s, DcpTouchSample *out) {
    memset(out,0,sizeof(*out));
    state_lock(s);
    if (s->abs.active) {
        out->new_contact=s->shown==0;
        ++s->shown;
        abs_sample(s,out);
        state_unlock(s);
        return;
    }
    if (s->contact==CONTACT_LIFTED && s->shown>0) {
        if (s->click_reads>0) {
            --s->click_reads;
            out->buttons=BTN_TOUCHPAD;
        } else {
            clear_contact(s);
        }
    }
    if (s->contact!=CONTACT_NONE) {
        out->new_contact=s->shown==0;
        ++s->shown;
        out->touch=1;
        out->x=s->x;
        out->y=s->y;
        out->id=s->id;
    }
    state_unlock(s);
}

static const char *const telemetry_names[DCP_TOUCH_EVENT_COUNT]={
    "touchscreen_detected","touchscreen_touchpad_used","touchscreen_synthetic_mouse_suppressed"};

struct DcpTouchTelemetry { _Atomic uint64_t count[DCP_TOUCH_EVENT_COUNT]; };

DcpTouchTelemetry *dcp_touch_telemetry_new(void) { return calloc(1,sizeof(DcpTouchTelemetry)); }
void dcp_touch_telemetry_free(DcpTouchTelemetry *t) { free(t); }

static int line_due(uint64_t count) {
    while (count>=10 && count%10==0) count/=10;
    return count==1;
}

int dcp_touch_telemetry_note(DcpTouchTelemetry *t, DcpTouchEvent event, char *line, size_t size) {
    if (event<0 || event>=DCP_TOUCH_EVENT_COUNT) return 0;
    const uint64_t count=atomic_fetch_add(&t->count[event],1)+1;
    if (event==DCP_TOUCH_EVENT_DETECTED && count>1) return 0;
    if (!line_due(count)) return 0;
    snprintf(line,size,"Touchscreen telemetry: event=%s count=%llu",telemetry_names[event],(unsigned long long)count);
    return 1;
}

void dcp_touch_telemetry_record(DcpTouchEvent event) {
    static _Atomic(DcpTouchTelemetry *) global;
    DcpTouchTelemetry *t=atomic_load(&global);
    if (!t) {
        DcpTouchTelemetry *created=dcp_touch_telemetry_new(), *expected=NULL;
        if (!created) return;
        if (atomic_compare_exchange_strong(&global,&expected,created)) t=created;
        else { dcp_touch_telemetry_free(created); t=expected; }
    }
    char line[96];
    if (dcp_touch_telemetry_note(t,event,line,sizeof(line))) puts(line);
}
