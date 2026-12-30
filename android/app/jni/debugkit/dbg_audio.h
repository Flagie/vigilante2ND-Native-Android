#ifndef DBG_AUDIO_H
#define DBG_AUDIO_H

#include "debugkit.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline void dbg_audio_init(int sample_rate, int channels, int buffer_frames) {
    dbg_log("audio", "init rate=%d ch=%d buf_frames=%d", sample_rate, channels, buffer_frames);
}

static inline void dbg_audio_underrun(int queued_frames, int count) {
    dbg_log("audio", "UNDERRUN queued=%d total=%d", queued_frames, count);
}

static inline void dbg_audio_state(int active_voices, int queued_frames, int volume_pct) {
    dbg_log("audio", "state voices=%d queued=%d vol=%d%%", active_voices, queued_frames, volume_pct);
}

static inline void dbg_audio_error(const char *msg, int code) {
    dbg_log("audio", "ERROR %s (code=%d)", msg ? msg : "unknown", code);
}

#ifdef __cplusplus
}
#endif

#endif /* DBG_AUDIO_H */
