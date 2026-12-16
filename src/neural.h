#ifndef GRAM_NEURAL_H
#define GRAM_NEURAL_H

#include <stddef.h>
#include <stdint.h>

/*
 * SIREN 48x48x3 continuous neural image perception integration for gram.
 * Drives the imageLearning submodule (imlearn-cli / imlearn) and optionally
 * synthesizes audio via michacka --scsynth (SuperCollider NRT 4-deck mixer).
 */

typedef struct {
    const char *out_path;     /* output .mp4 / .png / "-" (stdout rgb24) */
    const char *img_dir;      /* photo directory (optional if edl/single_img given) */
    const char *edl_path;     /* existing slides EDL or newline photo list */
    const char *single_img;   /* single target image (-i) */
    const char *wav_path;     /* audio WAV driving adaptation (optional) */
    const char *profile;      /* day | storm | drift | pulse | rupture */
    int size;                 /* internal SIREN square render px (default 256) */
    int out_size;             /* ffmpeg scaled output height px (default 576) */
    int fps;                  /* framerate (default 25) */
    int split;                /* side-by-side [PERCEPTION | 8x8 HIDDEN NEURONS] */
    int mute;                 /* suppress audio muxing */
    int live;                 /* launch interactive Raylib imlearn viewer */
    int max_imgs;             /* cap images loaded from img_dir (0 = all) */
    double dur;               /* duration cap in seconds (0 = WAV duration or 20s) */
    double hold;              /* seconds per photo (<0 = profile default, 0 = exact EDL) */
    uint64_t seed;            /* deterministic RNG seed */
    int have_seed;

    /* Weight-space morphing between two .imln files */
    const char *morph_a;
    const char *morph_b;
    double morph_t;

    /* Optional SuperCollider NRT synthesis via michacka --scsynth */
    int scsynth;
    int audio_only;
    int waveform;
    const char *sc_dir;
    const char *sc_author;
    const char *sc_files;
    const char *sc_list;
    const char *sc_arc;
    int sc_palette;
    double sc_bpm;

    /* Optional binary overrides */
    const char *imlearn_bin;
    const char *michacka_bin;
} NeuralOpts;

void neural_opts_defaults(NeuralOpts *o);

/* Resolve imlearn-cli / imlearn / michacka binary path. Returns 1 if found. */
int neural_resolve_bin(const char *override_path, const char *env_var,
                       const char *local_rel, const char *sibling_rel,
                       const char *bin_name, char *dst, size_t cap);

/* Scan img_dir for PNG/JPG/PPM images, sort lexicographically, write list file.
 * Returns count of images written, or -1 on error. */
int neural_write_image_list(const char *img_dir, int max_imgs, uint64_t seed,
                            const char *out_list_path);

/* Execute gram neural pipeline. Returns 0 on success. */
int neural_run(const NeuralOpts *o);

#endif /* GRAM_NEURAL_H */
