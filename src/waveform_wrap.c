#include "waveform_wrap.h"
#include "util.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void waveform_abs(const char *cand, char *dst, size_t cap)
{
    if (cap == 0) return;
    char resolved[PATH_MAX];
    const char *src = realpath(cand, resolved) ? resolved : cand;
    snprintf(dst, cap, "%.*s", (int)(cap - 1), src);
}

int waveform_resolve_bin(const char *override_path, char *dst, size_t cap)
{
    if (override_path && override_path[0] && access(override_path, X_OK) == 0) {
        waveform_abs(override_path, dst, cap);
        return 1;
    }
    const char *env = getenv("GRAM_WAVEFORM");
    if (env && env[0] && access(env, X_OK) == 0) {
        waveform_abs(env, dst, cap);
        return 1;
    }
    if (access("waveform/waveform", X_OK) == 0) {
        waveform_abs("waveform/waveform", dst, cap);
        return 1;
    }
    const char *home = getenv("HOME");
    if (home) {
        char cand[PATH_MAX];
        snprintf(cand, sizeof(cand), "%s/src/gram/waveform/waveform", home);
        if (access(cand, X_OK) == 0) { waveform_abs(cand, dst, cap); return 1; }
        snprintf(cand, sizeof(cand), "%s/bin/waveform", home);
        if (access(cand, X_OK) == 0) { waveform_abs(cand, dst, cap); return 1; }
    }
    if (access("/mnt/ssd/src/waveform/waveform", X_OK) == 0) {
        waveform_abs("/mnt/ssd/src/waveform/waveform", dst, cap);
        return 1;
    }
    snprintf(dst, cap, "waveform");
    return 1;
}

int waveform_render(const char *audio_in, const char *out_mp4, int mute,
                    const char *bin_override)
{
    if (!audio_in || !audio_in[0] || access(audio_in, R_OK) != 0) {
        fprintf(stderr, "gram waveform: cannot read audio input '%s'\n",
                audio_in ? audio_in : "(null)");
        return 1;
    }
    if (!out_mp4 || !out_mp4[0]) {
        fprintf(stderr, "gram waveform: output .mp4 path required\n");
        return 1;
    }

    char wfbin[1024], qbin[1200], qin[1200], qout[1200];
    waveform_resolve_bin(bin_override, wfbin, sizeof(wfbin));
    sh_quote(qbin, sizeof(qbin), wfbin);
    sh_quote(qin, sizeof(qin), audio_in);
    sh_quote(qout, sizeof(qout), out_mp4);

    printf("=== gram waveform (1920x1080@25 streaming pipe -> %s) ===\n", out_mp4);
    fflush(stdout);

    char cmd[6144];
    if (mute) {
        snprintf(cmd, sizeof(cmd),
                 "ffmpeg -nostdin -v error -i %s -ar 48000 -ac 2 -f s32le - "
                 "| %s --raw2 - "
                 "| ffmpeg -v error -y "
                 "-f rawvideo -pix_fmt gray -s 1920x2 -r 25 -i - -an "
                 "-vf 'scale=1920:1080:flags=neighbor,format=yuv420p' "
                 "-c:v libx264 -preset ultrafast -crf 24 "
                 "-x264-params 'keyint=1:scenecut=0:bframes=0:no-deblock=1:aq-mode=0:no-mbtree=1:rc-lookahead=0' "
                 "-movflags +faststart %s",
                 qin, qbin, qout);
    } else {
        snprintf(cmd, sizeof(cmd),
                 "ffmpeg -nostdin -v error -i %s -ar 48000 -ac 2 -f s32le - "
                 "| %s --raw2 - "
                 "| ffmpeg -v error -y "
                 "-f rawvideo -pix_fmt gray -s 1920x2 -r 25 -i - -i %s "
                 "-vf 'scale=1920:1080:flags=neighbor,format=yuv420p' "
                 "-c:v libx264 -preset ultrafast -crf 24 "
                 "-x264-params 'keyint=1:scenecut=0:bframes=0:no-deblock=1:aq-mode=0:no-mbtree=1:rc-lookahead=0' "
                 "-c:a aac -b:a 192k -shortest -movflags +faststart %s",
                 qin, qbin, qin, qout);
    }

    int rc = system(cmd);
    struct stat st_out;
    if (rc != 0 || stat(out_mp4, &st_out) != 0 || st_out.st_size < 1024) {
        fprintf(stderr, "gram waveform: render failed (check %s)\n", wfbin);
        return 1;
    }
    printf("Waveform output: %s\n", out_mp4);
    return 0;
}
