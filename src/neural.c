#include "neural.h"
#include "util.h"
#include "waveform_wrap.h"

#include <ctype.h>
#include <dirent.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

void neural_opts_defaults(NeuralOpts *o)
{
    memset(o, 0, sizeof(*o));
    o->profile = "day";
    o->size = 256;
    o->out_size = 576;
    o->fps = 25;
    o->hold = -1.0;
    o->morph_t = 0.5;
}

static int is_image_ext(const char *name)
{
    const char *dot = strrchr(name, '.');
    if (!dot) return 0;
    char ext[16];
    size_t n = strlen(dot);
    if (n >= sizeof(ext)) return 0;
    for (size_t i = 0; i <= n; i++) ext[i] = (char)tolower((unsigned char)dot[i]);
    return strcmp(ext, ".jpg") == 0 || strcmp(ext, ".jpeg") == 0 ||
           strcmp(ext, ".png") == 0 || strcmp(ext, ".ppm") == 0 ||
           strcmp(ext, ".pgm") == 0;
}

static int cmp_strptr(const void *a, const void *b)
{
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

int neural_resolve_bin(const char *override_path, const char *env_var,
                       const char *local_rel, const char *sibling_rel,
                       const char *bin_name, char *dst, size_t cap)
{
    if (override_path && override_path[0] && access(override_path, X_OK) == 0) {
        snprintf(dst, cap, "%s", override_path);
        return 1;
    }
    if (env_var) {
        const char *env = getenv(env_var);
        if (env && env[0] && access(env, X_OK) == 0) {
            snprintf(dst, cap, "%s", env);
            return 1;
        }
    }
    if (local_rel && access(local_rel, X_OK) == 0) {
        snprintf(dst, cap, "%s", local_rel);
        return 1;
    }
    const char *home = getenv("HOME");
    if (home && sibling_rel) {
        snprintf(dst, cap, "%s/%s", home, sibling_rel);
        if (access(dst, X_OK) == 0) return 1;
    }
    if (home && bin_name) {
        snprintf(dst, cap, "%s/bin/%s", home, bin_name);
        if (access(dst, X_OK) == 0) return 1;
    }
    if (bin_name) {
        snprintf(dst, cap, "/usr/local/bin/%s", bin_name);
        if (access(dst, X_OK) == 0) return 1;
        snprintf(dst, cap, "%s", bin_name);
        return 1;
    }
    dst[0] = '\0';
    return 0;
}

int neural_write_image_list(const char *img_dir, int max_imgs, uint64_t seed,
                            const char *out_list_path)
{
    DIR *d = opendir(img_dir);
    if (!d) return -1;

    char **paths = NULL;
    int n = 0, cap = 0;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        if (de->d_name[0] == '.') continue;
        if (!is_image_ext(de->d_name)) continue;
        char full[2048];
        snprintf(full, sizeof(full), "%s/%s", img_dir, de->d_name);
        if (access(full, R_OK) != 0) continue;
        if (n >= cap) {
            cap = cap ? cap * 2 : 64;
            paths = xrealloc(paths, (size_t)cap * sizeof(char *));
        }
        paths[n++] = xstrdup(full);
    }
    closedir(d);

    if (n == 0) {
        free(paths);
        return 0;
    }

    /* Sort chronologically / lexicographically first, then evenly sample if capped */
    qsort(paths, (size_t)n, sizeof(char *), cmp_strptr);
    (void)seed;

    FILE *fp = fopen(out_list_path, "w");
    if (!fp) {
        for (int i = 0; i < n; i++) free(paths[i]);
        free(paths);
        return -1;
    }

    int written = 0;
    if (max_imgs > 0 && max_imgs < n) {
        for (int i = 0; i < max_imgs; i++) {
            int idx = (int)((double)i * (double)n / (double)max_imgs);
            if (idx >= n) idx = n - 1;
            fprintf(fp, "%s\n", paths[idx]);
            written++;
        }
    } else {
        for (int i = 0; i < n; i++) {
            fprintf(fp, "%s\n", paths[i]);
            written++;
        }
    }

    fclose(fp);
    for (int i = 0; i < n; i++) free(paths[i]);
    free(paths);
    return written;
}

static void append_fmt(char *buf, size_t cap, size_t *off, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int w = vsnprintf(buf + *off, cap - *off, fmt, ap);
    va_end(ap);
    if (w > 0) {
        size_t add = (size_t)w;
        if (*off + add >= cap) *off = cap - 1;
        else *off += add;
    }
}

int neural_run(const NeuralOpts *o)
{
    uint64_t seed = o->have_seed ? o->seed : ((uint64_t)time(NULL) ^ ((uint64_t)getpid() << 32));
    if (seed == 0) seed = 42;

    /* 1) Interactive Raylib viewer mode (`gram neural --live [IMG | --morph A B]`) */
    if (o->live) {
        char bin[1024], qbin[1200], cmd[4096];
        neural_resolve_bin(o->imlearn_bin, "GRAM_IMLEARN_GUI",
                           "imageLearning/imlearn", "src/imageLearning/imlearn",
                           "imlearn", bin, sizeof(bin));
        sh_quote(qbin, sizeof(qbin), bin);
        size_t off = 0;
        append_fmt(cmd, sizeof(cmd), &off, "%s", qbin);
        if (o->morph_a && o->morph_b) {
            char qa[1200], qb[1200];
            sh_quote(qa, sizeof(qa), o->morph_a);
            sh_quote(qb, sizeof(qb), o->morph_b);
            append_fmt(cmd, sizeof(cmd), &off, " --morph %s %s", qa, qb);
        } else if (o->single_img) {
            char qi[1200];
            sh_quote(qi, sizeof(qi), o->single_img);
            append_fmt(cmd, sizeof(cmd), &off, " %s", qi);
        }
        return system(cmd) == 0 ? 0 : 1;
    }

    char cli_bin[1024], qcli[1200];
    neural_resolve_bin(o->imlearn_bin, "GRAM_IMLEARN",
                       "imageLearning/imlearn-cli", "src/imageLearning/imlearn-cli",
                       "imlearn-cli", cli_bin, sizeof(cli_bin));
    sh_quote(qcli, sizeof(qcli), cli_bin);

    /* 2) Static weight-space morph mode (`gram neural out.png --morph a.imln b.imln`) */
    if (o->morph_a && o->morph_b) {
        const char *out = o->out_path ? o->out_path : "morph.png";
        char qa[1200], qb[1200], qout[1200], cmd[5120];
        sh_quote(qa, sizeof(qa), o->morph_a);
        sh_quote(qb, sizeof(qb), o->morph_b);
        sh_quote(qout, sizeof(qout), out);
        int sz = o->out_size > 0 ? o->out_size : (o->size > 0 ? o->size : 256);
        snprintf(cmd, sizeof(cmd), "%s morph %s %s --t %.4f --size %d -o %s",
                 qcli, qa, qb, o->morph_t, sz, qout);
        return system(cmd) == 0 ? 0 : 1;
    }

    /* 3) Continuous SIREN neural memory stream mode */
    const char *profile = (o->profile && o->profile[0]) ? o->profile : "day";
    const char *out_path = o->out_path ? o->out_path : "gram_neural.mp4";
    int size = o->size >= 48 ? o->size : 256;
    int out_size = o->out_size > 0 ? o->out_size : 576;
    int fps = o->fps > 0 ? o->fps : 25;

    char tmp_list[256] = "";
    char tmp_sc_prefix[256] = "";
    char tmp_sc_wav[300] = "";
    const char *use_edl = o->edl_path;
    const char *use_wav = o->mute ? NULL : o->wav_path;

    /* Prepare image list when given --img or -i */
    if (!use_edl && o->single_img) {
        snprintf(tmp_list, sizeof(tmp_list), "/tmp/gram_neural_img_%ld.txt", (long)getpid());
        FILE *fp = fopen(tmp_list, "w");
        if (fp) {
            fprintf(fp, "%s\n", o->single_img);
            fclose(fp);
            use_edl = tmp_list;
        }
    } else if (!use_edl && o->img_dir && o->img_dir[0]) {
        snprintf(tmp_list, sizeof(tmp_list), "/tmp/gram_neural_imgs_%ld.txt", (long)getpid());
        int cnt = neural_write_image_list(o->img_dir, o->max_imgs, seed, tmp_list);
        if (cnt > 0) {
            use_edl = tmp_list;
        } else {
            remove(tmp_list);
            tmp_list[0] = '\0';
        }
    }

    /* Optional SuperCollider NRT synthesis via michacka --scsynth */
    if (o->scsynth && !use_wav && !o->mute) {
        char mbin[1024], qmbin[1200], mcmd[4096], qpref[1200];
        neural_resolve_bin(o->michacka_bin, "GRAM_MICHACKA",
                           "michacka/michacka", "src/michacka/michacka",
                           "michacka", mbin, sizeof(mbin));
        sh_quote(qmbin, sizeof(qmbin), mbin);
        if (o->audio_only) {
            sh_quote(qpref, sizeof(qpref), o->out_path ? o->out_path : "gram_scsynth");
        } else {
            snprintf(tmp_sc_prefix, sizeof(tmp_sc_prefix), "/tmp/gram_neural_sc_%ld", (long)getpid());
            sh_quote(qpref, sizeof(qpref), tmp_sc_prefix);
        }
        double sc_dur = o->dur > 0.0 ? o->dur : 60.0;

        size_t moff = 0;
        append_fmt(mcmd, sizeof(mcmd), &moff,
                   "%s %s %llu --parts 1 --len %.2f --scsynth --audio-only -o %s",
                   qmbin, profile, (unsigned long long)seed, sc_dur, qpref);
        if (o->sc_dir && o->sc_dir[0]) {
            char qd[1200]; sh_quote(qd, sizeof(qd), o->sc_dir);
            append_fmt(mcmd, sizeof(mcmd), &moff, " --sc-dir %s", qd);
        }
        if (o->sc_author && o->sc_author[0]) {
            char qa[128]; sh_quote(qa, sizeof(qa), o->sc_author);
            append_fmt(mcmd, sizeof(mcmd), &moff, " --sc-author %s", qa);
        }
        if (o->sc_files && o->sc_files[0]) {
            char qf[1200]; sh_quote(qf, sizeof(qf), o->sc_files);
            append_fmt(mcmd, sizeof(mcmd), &moff, " --sc-files %s", qf);
        }
        if (o->sc_list && o->sc_list[0]) {
            char ql[1200]; sh_quote(ql, sizeof(ql), o->sc_list);
            append_fmt(mcmd, sizeof(mcmd), &moff, " --sc-list %s", ql);
        }
        if (o->sc_arc && o->sc_arc[0]) {
            char qarc[128]; sh_quote(qarc, sizeof(qarc), o->sc_arc);
            append_fmt(mcmd, sizeof(mcmd), &moff, " --sc-arc %s", qarc);
        }
        if (o->sc_palette > 0) {
            append_fmt(mcmd, sizeof(mcmd), &moff, " --sc-palette %d", o->sc_palette);
        }
        if (o->sc_bpm > 20.0) {
            append_fmt(mcmd, sizeof(mcmd), &moff, " --sc-bpm %.2f", o->sc_bpm);
        }

        if (system(mcmd) != 0) {
            fprintf(stderr, "gram neural: michacka --scsynth failed\n");
            if (tmp_list[0]) remove(tmp_list);
            return 1;
        }
        if (o->audio_only) {
            if (tmp_list[0]) remove(tmp_list);
            return 0;
        }
        snprintf(tmp_sc_wav, sizeof(tmp_sc_wav), "%s_mix.wav", tmp_sc_prefix);
        use_wav = tmp_sc_wav;
        if (o->waveform) {
            int wrc = waveform_render(use_wav, out_path, o->mute, NULL);
            if (tmp_list[0]) remove(tmp_list);
            char fbuf[320];
            const char *exts[] = { "_mix.wav", "_mix.flac", "_mix.mp3", "_sc.edl" };
            for (size_t i = 0; i < 4; i++) {
                snprintf(fbuf, sizeof(fbuf), "%s%s", tmp_sc_prefix, exts[i]);
                remove(fbuf);
            }
            return wrc;
        }
    }

    char cmd[4096], qout[1200];
    sh_quote(qout, sizeof(qout), out_path);
    size_t off = 0;
    append_fmt(cmd, sizeof(cmd), &off,
               "%s stream --profile %s --size %d --out-size %d --fps %d --seed %llu",
               qcli, profile, size, out_size, fps, (unsigned long long)seed);
    if (use_edl) {
        char qe[1200]; sh_quote(qe, sizeof(qe), use_edl);
        append_fmt(cmd, sizeof(cmd), &off, " --edl %s", qe);
    }
    if (use_wav) {
        char qw[1200]; sh_quote(qw, sizeof(qw), use_wav);
        append_fmt(cmd, sizeof(cmd), &off, " --wav %s", qw);
    }
    if (o->split) append_fmt(cmd, sizeof(cmd), &off, " --split");
    if (o->hold >= 0.0) append_fmt(cmd, sizeof(cmd), &off, " --hold %.3f", o->hold);
    if (o->dur > 0.0) append_fmt(cmd, sizeof(cmd), &off, " --duration %.3f", o->dur);
    append_fmt(cmd, sizeof(cmd), &off, " -o %s", qout);

    int rc = system(cmd) == 0 ? 0 : 1;

    if (tmp_list[0]) remove(tmp_list);
    if (tmp_sc_prefix[0]) {
        char fbuf[320];
        const char *exts[] = { "_mix.wav", "_mix.flac", "_mix.mp3", "_sc.edl" };
        for (size_t i = 0; i < 4; i++) {
            snprintf(fbuf, sizeof(fbuf), "%s%s", tmp_sc_prefix, exts[i]);
            remove(fbuf);
        }
    }
    return rc;
}
