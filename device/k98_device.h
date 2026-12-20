/* Internal C API. The plugin owns one device session, not an extra process. */
#pragma once
#define K98_VERSION "3.1.0"
#ifdef __cplusplus
extern "C" {
#endif

enum K98Format {
    K98_RGB=0, K98_BGR=1, K98_RGBA=2, K98_BGRA=3,
    K98_FLIP_Y=4 /* OR with a format for a bottom-up buffer. */
};
enum K98State {
    K98_OFF=0, K98_WAITING=1, K98_STREAMING=2, K98_NO_DEVICE=3,
    K98_MULTIPLE=4, K98_WRONG_DEVICE=5, K98_CONFLICT=6, K98_IO_ERROR=7,
    K98_DRY=8
};
typedef struct K98Stats {
    unsigned state, last_error;
    unsigned zone_status, zone_mask, zone_writes, zone_events; /* K98State, Win32 error or zero */
    unsigned received, processed, sent, black_sent;
    unsigned source_kind, generation, skipped_black;
    unsigned audio_status;
    unsigned source_lit, usb_lit; /* nonblack LEDs, each 0..101 */
    unsigned last_gap_ms, max_gap_ms, transfer_us;
} K98Stats;

/* Serialize start/stop with each other outside DllMain. Returns nonzero on success.
   The worker opens the device only after the first frame. Dry mode never probes
   devices or writes lighting and is intended for initial integration tests. */
int k98_start(void);
int k98_start_dry(void);
void k98_stop(void); /* synchronous join before plugin destruction/unload */

/* CPU-readable bytes, RGB/BGR/RGBA/BGRA. Supply at least
   (height-1)*stride + width*channels readable bytes. stride=0 selects packed.
   1..16384 per axis. The producer samples 101 LEDs immediately, never retains
   the buffer, never waits on USB, and returns zero on invalid/busy/stopped. */
int k98_submit(const void *pixels, unsigned width, unsigned height,
               unsigned strideBytes, unsigned format);
void k98_source(unsigned kind); /* 0: retiring, 1: scene, 3: video */
void k98_depth(unsigned depth);
/* Modes: 0 leaves the board untouched. 1..5 select firmware modes 0..4.
   Side color and brightness use the firmware indices directly. */
typedef struct { unsigned side, color, light, top; } K98Zones;
enum { K98_SIDE=1, K98_TOP=2 };
void k98_zones(K98Zones zones,unsigned changed);
void k98_clear(void); /* discard current colors and return ownership to keyboard */
void k98_stats(K98Stats *out);
#ifdef __cplusplus
}
#endif
