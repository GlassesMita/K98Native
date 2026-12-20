/* In-process K98 wired lighting. Only the consumer thread touches HID.
   The callback publishes a fully sampled frame, replacing any stale one. */
#include "k98_device.h"
#include "k98_win.h"
#include "k98_report.inc"
#include "k98_hid.inc"
#include "k98_log.inc"
#ifndef K98_OFFLINE_TEST
#include "audio.h"
#endif

static void *lock_word;
static struct {
    int running,dry,has_frame;
    U32 epoch,id,depth,last_frame;
    U32 warm_tick,retire_tick,kind,generation,skipped,active_kind,active_gen;
    int warming,retiring;
    Frame newest,scratch;
    K98Zones zones;
    U32 zones_pending,zones_revision,zones_tick;
    K98Stats stats;
    Handle event,thread;
} shared;
static void enter(void) { AcquireSRWLockExclusive(&lock_word); }
static void leave(void) { ReleaseSRWLockExclusive(&lock_word); }

void k98_depth(unsigned depth){
    enter();
    shared.depth=depth<=40?depth:0;
    leave();
}

/* A newly opened decoder can deliver black while priming its first texture.
   Preserve the last good colors only across a bounded source handover.
   Explicit user disable and plugin destruction always bypass this grace. */
void k98_source(unsigned kind) {
    enter();
    if(shared.running) {
        if(kind) {
            shared.kind=kind;
            ++shared.generation;
            shared.warming=1;
            shared.warm_tick=GetTickCount();
        } else if(shared.has_frame && !shared.retiring) {
            shared.retiring=1;
            shared.retire_tick=GetTickCount();
        }
    }
    leave();
}

int k98_submit(const void *p,unsigned w,unsigned h,unsigned stride,unsigned format) {
    if(!TryAcquireSRWLockExclusive(&lock_word)) return 0;
    int accepted=shared.running && map_frame(&shared.scratch,(const U8*)p,w,h,stride,format);
    if(accepted && shared.warming && GetTickCount()-shared.warm_tick<1200 &&
       !lit_count(&shared.scratch)) {
        ++shared.skipped;
        leave();
        return 0;
    }
    if(accepted) {
        shared.warming=shared.retiring=0;
        shared.active_kind=shared.kind;
        shared.active_gen=shared.generation;
        shared.last_frame=GetTickCount();
        copy_bytes(&shared.newest,&shared.scratch,sizeof(Frame));
        ++shared.id;
        if(!shared.has_frame) SetEvent(shared.event);
        shared.has_frame=1;
    }
    leave();
    return accepted;
}
void k98_clear(void) {
    enter();
    shared.warming=shared.retiring=0;
    if(shared.running && shared.has_frame) {
        ++shared.epoch;
        shared.has_frame=0;
        SetEvent(shared.event);
    }
    leave();
}
void k98_stats(K98Stats *out) {
    if(!out) return;
    enter();
    copy_bytes(out,&shared.stats,sizeof(*out));
    out->received=shared.id;
    leave();
}
static int live(U32 epoch) {
    enter();
    int yes=shared.running && shared.has_frame && shared.epoch==epoch;
    leave();
    return yes;
}

static I64 frequency;
static I64 micros(void) {
    I64 t;
    QueryPerformanceCounter(&t);
    return (t/frequency)*1000000+((t%frequency)*1000000)/frequency;
}
static void wait_until(Handle timer,I64 target) {
    I64 delay=target-micros();
    if(delay<=0) return;
    U32 fallback=(U32)((delay+999)/1000);
    I64 due=-delay*10;
    if(timer && SetWaitableTimer(timer,&due,0,0,0,0)) {
        Handle waits[2]={shared.event,timer};
        WaitForMultipleObjects(2,waits,0,fallback+20);
    } else {
        WaitForSingleObject(shared.event,fallback);
    }
}

typedef struct {
    Filter filter;
    Frame incoming,last_sent,output;
    unsigned envelope;
    U32 epoch,id;
    Handle keyboard;
    int have_sent,blocked;
    I64 render_at,check_at,open_at,last_start,last_end;
    K98Stats stats;
    I64 log_at;
    unsigned logged_state,logged_err,logged_gen,logged_audio,logged_zones;
} Consumer;
static Consumer worker;

static void close_keyboard(Consumer *c) {
    release_device(c->keyboard);
    c->keyboard=0;
    c->have_sent=0;
    c->stats.usb_lit=0;
}
#include "k98_zones.inc"
static void publish(Consumer *c,I64 now) {
    enter();
    copy_bytes(&shared.stats,&c->stats,sizeof(c->stats));
    leave();
    if(c->logged_zones!=c->stats.zone_events || c->logged_state!=c->stats.state || c->logged_err!=c->stats.last_error ||
       c->logged_audio!=c->stats.audio_status ||
       (c->logged_gen!=c->stats.generation && c->stats.state==K98_STREAMING) || now>=c->log_at) {
        log_stats(&c->stats);
        c->logged_zones=c->stats.zone_events;
        c->logged_state=c->stats.state;
        c->logged_gen=c->stats.generation;
        c->logged_audio=c->stats.audio_status;
        c->logged_err=c->stats.last_error;
        c->log_at=now+30000000;
    }
}
static void reset_stream(Consumer *c) {
    close_keyboard(c);
    c->envelope=0;
    reset_filter(&c->filter);
    c->render_at=c->open_at=c->check_at=0;
    c->blocked=0;
    c->stats.source_lit=c->stats.last_error=0;
    c->stats.state=K98_WAITING;
}
static I64 earlier(I64 a,I64 b) { return a<b?a:b; }
static I64 output_step(Consumer *c,I64 now) {
    if(now>=c->check_at) {
        c->blocked=conflict();
        c->check_at=now+3500000;
        if(c->blocked) {
            close_keyboard(c);
            c->stats.state=K98_CONFLICT;
            c->stats.last_error=0;
        }
    }
    if(c->blocked) return c->check_at;
    if(!c->keyboard && now>=c->open_at) {
        if(!live(c->epoch)) return now;
        U32 state,error;
        c->keyboard=open_device(&state,&error);
        c->stats.state=state;
        c->stats.last_error=error;
        c->open_at=micros()+2800000;
        if(c->keyboard) {
            c->last_end=micros();
            c->last_start=c->last_end-400000;
        }
    }
    if(!c->keyboard) return c->open_at;
    Frame *frame=&c->output;
    int unchanged=c->have_sent && same(c->last_sent.bytes,frame->bytes,REPORT);
    I64 due=next_send(c->last_start,c->last_end,idle_ms(),unchanged);
    if(now<due) return due;
    if(!live(c->epoch)) return now;
    I64 start=micros();
    U32 elapsed=(U32)((start-c->last_start)/1000);
    U32 result=send_device(c->keyboard,frame,elapsed,unchanged);
    if(result==1237) return start+1000;
    if(result!=0) {
        close_keyboard(c);
        c->stats.state=K98_IO_ERROR;
        c->stats.last_error=result;
        c->open_at=micros()+1800000;
        return c->open_at;
    }
    c->last_end=micros();
    c->stats.transfer_us=(unsigned)(c->last_end-start);
    if(c->have_sent) {
        c->stats.last_gap_ms=elapsed;
        if(elapsed>c->stats.max_gap_ms) c->stats.max_gap_ms=elapsed;
    }
    c->last_start=start;
    c->have_sent=1;
    copy_bytes(&c->last_sent,frame,sizeof(*frame));
    c->stats.state=K98_STREAMING;
    c->stats.last_error=0;
    ++c->stats.sent;
    c->stats.usb_lit=lit_count(frame);
    if(!c->stats.usb_lit) ++c->stats.black_sent;
    return next_send(c->last_start,c->last_end,0,1);
}

/* Use the brightness chosen in the plugin as a ceiling. While music is
   present, fade in headroom for pulses. Restore full color on silence.
   Always start with the unmodulated frame, so gain cannot accumulate. */
static void modulate(Consumer *c,unsigned depth,unsigned level){
    copy_bytes(&c->output,&c->filter.rendered,sizeof(Frame));
    if(!depth){c->envelope=0;return;}
    if(level>100)level=100;
    if(level>2)c->envelope=c->envelope<94?c->envelope+7:100;
    else c->envelope=c->envelope>3?c->envelope-3:0;
    unsigned gain=1000000-depth*c->envelope*(100-level);
    if(gain==1000000)return;
    for(U32 i=START;i<END;i++){
        unsigned value=c->output.bytes[i];
        c->output.bytes[i]=(U8)((value*gain+500000)/1000000);
    }
}

static int audio_allowed(const Consumer *c,unsigned depth){
    return depth && c->keyboard && !c->blocked && c->stats.state==K98_STREAMING;
}
static U32 __stdcall consume(void *unused) {
    (void)unused;
    Consumer *c=&worker;
    clear_bytes(c,sizeof(*c));
    setup_log();
#ifndef K98_OFFLINE_TEST
    int has_audio=!shared.dry && k98_audio_start();
#endif
    Handle timer=CreateWaitableTimerExW(0,0,2,0x100002);
    reset_stream(c);
    for(;;) {
        enter();
        if(!shared.running) { leave(); break; }
        if(shared.retiring && GetTickCount()-shared.retire_tick>=1500) {
            shared.retiring=0;
            shared.has_frame=0;
            ++shared.epoch;
        }
        ZoneJob job;
        U32 zone_wait=next_zone_job(&job);
        if(!zone_wait){
            leave();
            run_zone_job(c,&job);
            publish(c,micros());
            continue; /* discard obsolete frames from the profile transaction */
        }
        int ready=shared.has_frame;
        unsigned depth=ready && shared.active_kind==1 && !shared.retiring &&
            GetTickCount()-shared.last_frame<1800 ? shared.depth:0;
        c->stats.skipped_black=shared.skipped;
        c->stats.source_kind=shared.active_kind;
        c->stats.generation=shared.active_gen;
        U32 epoch=shared.epoch;
        if(ready && (shared.id!=c->id || epoch!=c->epoch)) {
            copy_bytes(&c->incoming,&shared.newest,sizeof(Frame));
            c->id=shared.id;
        }
        leave();
        if(epoch!=c->epoch) {
            reset_stream(c);
            c->epoch=epoch;
        }
        /* Don't open the playback endpoint until this device has actually
           accepted lighting. Drop it on disconnect, conflict or release. */
        if(!audio_allowed(c,depth))depth=0;
#ifndef K98_OFFLINE_TEST
        if(has_audio){
            k98_audio_enable(depth!=0);
            c->stats.audio_status=k98_audio_status();
        }
#endif
        I64 now=micros();
        if(!ready) {
            publish(c,now);
            WaitForSingleObject(shared.event,zone_wait);
            continue;
        }
        c->stats.received=c->id;
        if(now>=c->render_at) {
            c->stats.source_lit=lit_count(&c->incoming);
            render(&c->filter,&c->incoming,c->id,c->stats.source_lit,now);
            unsigned level=0;
#ifndef K98_OFFLINE_TEST
            if(c->stats.audio_status==2)level=k98_audio_level();
            else depth=0;
#endif
            modulate(c,depth,level);
            ++c->stats.processed;
            c->render_at+=16667;
            if(c->render_at<=now) c->render_at=now+16667;
        }
        I64 next=c->render_at;
        if(shared.dry) c->stats.state=K98_DRY;
        else next=earlier(next,output_step(c,now));
        publish(c,now);
        wait_until(timer,next);
    }
    close_keyboard(c);
#ifndef K98_OFFLINE_TEST
    if(has_audio)k98_audio_stop();
#endif
    c->stats.audio_status=0;
    c->stats.state=K98_OFF;
    publish(c,micros());
    if(timer) CloseHandle(timer);
    return 0;
}

static int begin_session(int dry) {
    enter();
    if(shared.running || shared.thread) { leave(); return 0; }
    clear_bytes(&shared,sizeof(shared));
    if(!QueryPerformanceFrequency(&frequency) || frequency<=0) { leave(); return 0; }
    shared.event=CreateEventW(0,0,0,0);
    if(!shared.event) { leave(); return 0; }
    shared.dry=dry;
    shared.running=1;
    shared.stats.state=K98_WAITING;
    shared.thread=CreateThread(0,0,consume,0,0,0);
    if(!shared.thread) {
        CloseHandle(shared.event);
        clear_bytes(&shared,sizeof(shared));
        leave();
        return 0;
    }
    leave();
    return 1;
}
int k98_start(void) { return begin_session(0); }
int k98_start_dry(void) { return begin_session(1); }
void k98_stop(void) {
    enter();
    if(!shared.running) { leave(); return; }
    shared.running=0;
    SetEvent(shared.event);
    Handle thread=shared.thread;
    leave();
    if(WaitForSingleObject(thread,1000)==258) {
        CancelSynchronousIo(thread);
        WaitForSingleObject(thread,0xffffffffu);
    }
    enter();
    CloseHandle(thread);
    CloseHandle(shared.event);
    shared.thread=shared.event=0;
    leave();
}
