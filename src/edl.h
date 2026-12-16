#ifndef GRAM_EDL_H
#define GRAM_EDL_H

#include <stddef.h>
#include <stdint.h>

/*
 * Unified EDL representation, parser, transformer and formatter for gram.
 *
 * Canonical format (tj-compatible, extended for UNIX pipelines):
 *   - One entry per line OR comma-separated (both accepted interchangeably)
 *   - Blank lines and `#` comment lines ignored
 *   - Entry tokens:
 *       in<S>   source in-point in seconds
 *       out<S>  source out-point in seconds
 *       dur<S>  source duration (alternative to out: out = in + dur)
 *       at<S>   timeline placement in seconds
 *       v<dB>   volume in dB (accepts v0, v-6, v+2.5)
 *       fin<S>  fade-in duration in seconds
 *       fout<S> fade-out duration in seconds
 *       <path>  file path (rest of entry, spaces supported)
 *   - Also auto-parses `# mpv EDL v0` (`path,start,length`) and
 *     michacka slides EDL (`slide0001 dur0.28 photo /path`).
 */

typedef enum {
    EDL_FMT_LINES = 0,  /* readable one-entry-per-line (with optional header) */
    EDL_FMT_CSV   = 1,  /* compact comma-separated tj string */
    EDL_FMT_MPV   = 2,  /* # mpv EDL v0 (playable directly by mpv) */
    EDL_FMT_SLIDES = 3, /* michacka / imlearn-cli stream slides EDL */
} EdlFormat;

typedef struct {
    char path[1024];
    double in_sec;
    double out_sec;
    double at_sec;
    double vol_db;
    double fin_sec;
    double fout_sec;
    int has_in;
    int has_out;
    int has_at;
    int has_vol;
    int has_fin;
    int has_fout;
} EdlItem;

typedef struct {
    EdlItem *v;
    int n;
    int cap;
} EdlDoc;

typedef struct {
    int count;
    int unique_sources;
    int missing_files;
    int invalid_ranges;
    int max_overlap;
    double total_dur;
} EdlStats;

void edl_doc_init(EdlDoc *d);
void edl_doc_free(EdlDoc *d);
void edl_doc_push(EdlDoc *d, const EdlItem *it);

/* Parse any supported EDL text (tj CSV, multiline+#comments, mpv EDL, slides EDL).
 * Returns number of parsed entries (>= 0). */
int edl_parse(const char *text, EdlDoc *out);

/* Parse a single EDL entry string into EdlItem. Returns 1 if valid (has path), 0 otherwise. */
int edl_parse_item(const char *entry, EdlItem *out);

/* Format EdlDoc into heap-allocated string (caller frees). header may be NULL. */
char *edl_format(const EdlDoc *d, EdlFormat fmt, const char *header);

/* Parse format name ("lines"|"csv"|"mpv"|"slides"), returns -1 on unknown. */
int edl_format_from_name(const char *name);

/* Sort entries chronologically by timeline `at_sec` (stable order on ties). */
void edl_sort_by_at(EdlDoc *d);

/* Compute summary statistics and optionally check file existence on disk. */
void edl_compute_stats(const EdlDoc *d, int check_files, EdlStats *st);

/* Overlay `src` onto `dst`, shifting timeline by `offset_sec` and volume by `gain_db`. */
void edl_merge_into(EdlDoc *dst, const EdlDoc *src, double offset_sec, double gain_db);

/* Append `src` sequentially after `dst` end minus `crossfade_sec`. */
void edl_concat_into(EdlDoc *dst, const EdlDoc *src, double crossfade_sec);

/* Extract window [from_sec, to_sec] into `out`, clamping overlapping clips and rebasing at>=0. */
void edl_trim(const EdlDoc *src, double from_sec, double to_sec, EdlDoc *out);

/* Adjust volume by gain_db and/or time-scale placements/durations by speed (>0). */
void edl_transform(EdlDoc *d, double gain_db, double speed);

#endif /* GRAM_EDL_H */
