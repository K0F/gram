#ifndef GRAM_WAVEFORM_WRAP_H
#define GRAM_WAVEFORM_WRAP_H

#include <stddef.h>

/*
 * Synthetic FullHD (1920x1080@25) grayscale phonograph waveform video generator
 * wrapping the waveform submodule (git@github.com:K0F/waveform.git).
 * Converts any audio file (WAV/FLAC/MP3) into 48kHz stereo s32 FLAC in /dev/shm,
 * runs `waveform` to emit 25 PNG stripes/sec, stitches into H.264 MP4 via ffmpeg,
 * and cleans up intermediate frames in RAM.
 */

int waveform_resolve_bin(const char *override_path, char *dst, size_t cap);

int waveform_render(const char *audio_in, const char *out_mp4, int mute,
                    const char *bin_override);

#endif /* GRAM_WAVEFORM_WRAP_H */
