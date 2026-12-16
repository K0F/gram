#include "waveform_wrap.h"
#include "util.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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

    char tmpdir[128];
    snprintf(tmpdir, sizeof(tmpdir), "/dev/shm/gram_wf_%ld", (long)getpid());

    printf("=== gram waveform (1920x1080@25 synthetic phonograph -> %s) ===\n", out_mp4);
    fflush(stdout);

    char cmd[6144];
    if (mute) {
        snprintf(cmd, sizeof(cmd),
                 "mkdir -p '%s' && "
                 "ffmpeg -v error -y -i %s -ar 48000 -ac 2 -sample_fmt s32 '%s/in.flac' && "
                 "(cd '%s' && %s '%s/in.flac') && "
                 "ffmpeg -v error -y -r 25 -i '%s/waveform_%%06d.png' -an "
                 "-c:v libx264 -crf 19 -preset faster -pix_fmt yuv420p "
                 "-movflags +faststart %s",
                 tmpdir, qin, tmpdir, tmpdir, qbin, tmpdir, tmpdir, qout);
    } else {
        snprintf(cmd, sizeof(cmd),
                 "mkdir -p '%s' && "
                 "ffmpeg -v error -y -i %s -ar 48000 -ac 2 -sample_fmt s32 '%s/in.flac' && "
                 "(cd '%s' && %s '%s/in.flac') && "
                 "ffmpeg -v error -y -r 25 -i '%s/waveform_%%06d.png' -i %s "
                 "-c:v libx264 -crf 19 -preset faster -pix_fmt yuv420p "
                 "-c:a aac -b:a 192k -shortest -movflags +faststart %s",
                 tmpdir, qin, tmpdir, tmpdir, qbin, tmpdir, tmpdir, qin, qout);
    }

    int rc = system(cmd);
    char rmcmd[256];
    snprintf(rmcmd, sizeof(rmcmd), "rm -rf '%s'", tmpdir);
    (void)system(rmcmd);

    if (rc != 0) {
        fprintf(stderr, "gram waveform: render failed (check %s)\n", wfbin);
        return 1;
    }
    printf("Waveform output: %s\n", out_mp4);
    return 0;
}
