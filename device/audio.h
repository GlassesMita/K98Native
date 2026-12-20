/* Optional local playback response. All WASAPI calls run off the host
   and HID threads. No capture endpoint, recording, file or network access. */
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
/* Serialize start/stop outside DllMain. Initially disabled; the worker sleeps
   and never opens any endpoint until enabled. Stop joins the worker. */
int k98_audio_start(void);
void k98_audio_enable(int enabled);
unsigned k98_audio_level(void);  /* 0..100, zero on silence or failure */
unsigned k98_audio_status(void); /* 0 disabled, 1 waiting, 2 connected, 3 inactive scene */
void k98_audio_stop(void);
#ifdef __cplusplus
}
#endif
