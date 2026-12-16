#include "edl.h"
#include "util.h"

#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

void edl_doc_init(EdlDoc *d)
{
    d->v = NULL;
    d->n = 0;
    d->cap = 0;
}

void edl_doc_free(EdlDoc *d)
{
    free(d->v);
    d->v = NULL;
    d->n = 0;
    d->cap = 0;
}

void edl_doc_push(EdlDoc *d, const EdlItem *it)
{
    if (d->n >= d->cap) {
        d->cap = d->cap ? d->cap * 2 : 32;
        d->v = xrealloc(d->v, (size_t)d->cap * sizeof(EdlItem));
    }
    d->v[d->n++] = *it;
}

static int is_num_start(char c)
{
    return isdigit((unsigned char)c) || c == '.' || c == '-' || c == '+';
}

int edl_parse_item(const char *entry, EdlItem *out)
{
    memset(out, 0, sizeof(*out));
    if (!entry) return 0;

    char buf[2048];
    snprintf(buf, sizeof(buf), "%s", entry);
    trim_ws(buf);
    if (!buf[0] || buf[0] == '#') return 0;

    /* Slides EDL line: "slide0001 dur0.28 photo /path" or "slide01 dur8.29 zoom... /path" */
    if (strncmp(buf, "slide", 5) == 0 && isdigit((unsigned char)buf[5])) {
        double dur = 0.28;
        char *dp = strstr(buf, "dur");
        if (dp && (dp == buf || isspace((unsigned char)dp[-1])) && is_num_start(dp[3])) {
            dur = strtod(dp + 3, NULL);
        }
        const char *path = NULL;
        char *ph = strstr(buf, " photo ");
        if (ph) {
            path = ph + 7;
            while (*path && isspace((unsigned char)*path)) path++;
        } else {
            char *sl = strchr(buf, '/');
            path = sl ? sl : strrchr(buf, ' ');
            if (path && *path == ' ') path++;
        }
        if (!path || !*path) return 0;
        out->in_sec = 0.0; out->has_in = 1;
        out->out_sec = dur > 0.0 ? dur : 0.28; out->has_out = 1;
        out->at_sec = 0.0; out->has_at = 0; /* caller assigns sequential at if unset */
        snprintf(out->path, sizeof(out->path), "%s", path);
        trim_ws(out->path);
        return out->path[0] != '\0';
    }

    int has_dur = 0;
    double dur_val = 0.0;

    char *p = buf;
    while (*p) {
        while (*p && isspace((unsigned char)*p)) p++;
        if (!*p) break;

        if (strncmp(p, "fin", 3) == 0 && is_num_start(p[3])) {
            out->fin_sec = strtod(p + 3, NULL);
            out->has_fin = 1;
            while (*p && !isspace((unsigned char)*p)) p++;
        } else if (strncmp(p, "fout", 4) == 0 && is_num_start(p[4])) {
            out->fout_sec = strtod(p + 4, NULL);
            out->has_fout = 1;
            while (*p && !isspace((unsigned char)*p)) p++;
        } else if (strncmp(p, "in", 2) == 0 && is_num_start(p[2])) {
            out->in_sec = strtod(p + 2, NULL);
            out->has_in = 1;
            while (*p && !isspace((unsigned char)*p)) p++;
        } else if (strncmp(p, "out", 3) == 0 && is_num_start(p[3])) {
            out->out_sec = strtod(p + 3, NULL);
            out->has_out = 1;
            while (*p && !isspace((unsigned char)*p)) p++;
        } else if (strncmp(p, "dur", 3) == 0 && is_num_start(p[3])) {
            dur_val = strtod(p + 3, NULL);
            has_dur = 1;
            while (*p && !isspace((unsigned char)*p)) p++;
        } else if (strncmp(p, "at", 2) == 0 && is_num_start(p[2])) {
            out->at_sec = strtod(p + 2, NULL);
            out->has_at = 1;
            while (*p && !isspace((unsigned char)*p)) p++;
        } else if (p[0] == 'v' && is_num_start(p[1])) {
            out->vol_db = strtod(p + 1, NULL);
            out->has_vol = 1;
            while (*p && !isspace((unsigned char)*p)) p++;
        } else {
            snprintf(out->path, sizeof(out->path), "%.*s", (int)(sizeof(out->path) - 1), p);
            trim_ws(out->path);
            break;
        }
    }

    if (has_dur && !out->has_out) {
        out->out_sec = (out->has_in ? out->in_sec : 0.0) + dur_val;
        out->has_out = 1;
        if (!out->has_in) { out->in_sec = 0.0; out->has_in = 1; }
    }

    return out->path[0] != '\0';
}

static int parse_mpv_edl(const char *text, EdlDoc *out)
{
    char *copy = xstrdup(text);
    char *save = NULL;
    double cursor = 0.0;
    int added = 0;

    for (char *line = strtok_r(copy, "\r\n", &save); line; line = strtok_r(NULL, "\r\n", &save)) {
        trim_ws(line);
        if (!line[0] || line[0] == '#') continue;

        /* mpv EDL v0 line: path,start,length (or %len%path,start,length) */
        char *p = line;
        if (p[0] == '%') {
            char *p2 = strchr(p + 1, '%');
            if (p2) {
                long plen = strtol(p + 1, NULL, 10);
                p = p2 + 1;
                if (plen > 0 && (size_t)plen < strlen(p)) {
                    EdlItem it;
                    memset(&it, 0, sizeof(it));
                    size_t cpy = (size_t)plen < sizeof(it.path) - 1 ? (size_t)plen : sizeof(it.path) - 1;
                    memcpy(it.path, p, cpy);
                    it.path[cpy] = '\0';
                    char *rest = p + plen;
                    double st = 0.0, ln = 0.0;
                    if (*rest == ',') {
                        st = strtod(rest + 1, &rest);
                        if (*rest == ',') ln = strtod(rest + 1, NULL);
                    }
                    it.in_sec = st; it.has_in = 1;
                    it.out_sec = st + (ln > 0.0 ? ln : 1.0); it.has_out = 1;
                    it.at_sec = cursor; it.has_at = 1;
                    cursor += (it.out_sec - it.in_sec);
                    edl_doc_push(out, &it);
                    added++;
                    continue;
                }
            }
        }

        char *c2 = strrchr(p, ',');
        if (!c2) continue;
        *c2 = '\0';
        char *c1 = strrchr(p, ',');
        if (!c1) continue;
        *c1 = '\0';

        EdlItem it;
        memset(&it, 0, sizeof(it));
        snprintf(it.path, sizeof(it.path), "%s", p);
        trim_ws(it.path);
        if (!it.path[0]) continue;
        double st = strtod(c1 + 1, NULL);
        double ln = strtod(c2 + 1, NULL);
        it.in_sec = st; it.has_in = 1;
        it.out_sec = st + (ln > 0.0 ? ln : 1.0); it.has_out = 1;
        it.at_sec = cursor; it.has_at = 1;
        cursor += (it.out_sec - it.in_sec);
        edl_doc_push(out, &it);
        added++;
    }

    free(copy);
    return added;
}

int edl_parse(const char *text, EdlDoc *out)
{
    if (!text || !text[0]) return 0;

    /* Detect mpv EDL header */
    const char *p = text;
    while (*p && isspace((unsigned char)*p)) p++;
    if (strncmp(p, "# mpv EDL", 9) == 0) {
        return parse_mpv_edl(text, out);
    }

    char *copy = xstrdup(text);
    char *save_line = NULL;
    double slide_cursor = 0.0;
    int added = 0;

    for (char *line = strtok_r(copy, "\r\n", &save_line); line;
         line = strtok_r(NULL, "\r\n", &save_line)) {
        trim_ws(line);
        if (!line[0] || line[0] == '#') continue;

        /* Strip inline `#` comment only when preceded by whitespace */
        for (char *q = line + 1; *q; q++) {
            if (*q == '#' && isspace((unsigned char)q[-1])) {
                *q = '\0';
                break;
            }
        }
        trim_ws(line);
        if (!line[0]) continue;

        /* Split comma-separated entries on the same line (tj CSV compatibility) */
        char *save_tok = NULL;
        for (char *tok = strtok_r(line, ",", &save_tok); tok;
             tok = strtok_r(NULL, ",", &save_tok)) {
            EdlItem it;
            if (edl_parse_item(tok, &it)) {
                if (!it.has_at && strncmp(tok, "slide", 5) == 0) {
                    it.at_sec = slide_cursor;
                    it.has_at = 1;
                    slide_cursor += (it.has_out ? (it.out_sec - it.in_sec) : 0.28);
                }
                edl_doc_push(out, &it);
                added++;
            }
        }
    }

    free(copy);
    return added;
}

int edl_format_from_name(const char *name)
{
    if (!name) return -1;
    if (strcmp(name, "lines") == 0 || strcmp(name, "edl") == 0) return EDL_FMT_LINES;
    if (strcmp(name, "csv") == 0 || strcmp(name, "tj") == 0) return EDL_FMT_CSV;
    if (strcmp(name, "mpv") == 0) return EDL_FMT_MPV;
    if (strcmp(name, "slides") == 0) return EDL_FMT_SLIDES;
    return -1;
}

typedef struct {
    char *buf;
    size_t len, cap;
} EdlSb;

static void esb_init(EdlSb *s)
{
    s->cap = 1024;
    s->buf = xmalloc(s->cap);
    s->buf[0] = '\0';
    s->len = 0;
}

static void esb_put(EdlSb *s, const char *fmt, ...)
{
    va_list ap, ap2;
    va_start(ap, fmt);
    va_copy(ap2, ap);
    int w = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (w < 0) { va_end(ap2); return; }
    if (s->len + (size_t)w + 1 > s->cap) {
        while (s->len + (size_t)w + 1 > s->cap) s->cap *= 2;
        s->buf = xrealloc(s->buf, s->cap);
    }
    vsnprintf(s->buf + s->len, s->cap - s->len, fmt, ap2);
    va_end(ap2);
    s->len += (size_t)w;
}

char *edl_format(const EdlDoc *d, EdlFormat fmt, const char *header)
{
    EdlSb s;
    esb_init(&s);

    if (fmt == EDL_FMT_MPV) {
        esb_put(&s, "# mpv EDL v0\n");
        if (header && header[0]) esb_put(&s, "# %s\n", header);
        for (int i = 0; i < d->n; i++) {
            const EdlItem *it = &d->v[i];
            double in_s = it->has_in ? it->in_sec : 0.0;
            double len_s = (it->has_out && it->out_sec > in_s) ? (it->out_sec - in_s) : 5.0;
            if (strchr(it->path, ',')) {
                esb_put(&s, "%%%zu%%%s,%.3f,%.3f\n", strlen(it->path), it->path, in_s, len_s);
            } else {
                esb_put(&s, "%s,%.3f,%.3f\n", it->path, in_s, len_s);
            }
        }
        return s.buf;
    }

    if (fmt == EDL_FMT_SLIDES) {
        if (header && header[0]) esb_put(&s, "# %s\n", header);
        for (int i = 0; i < d->n; i++) {
            const EdlItem *it = &d->v[i];
            double in_s = it->has_in ? it->in_sec : 0.0;
            double dur = (it->has_out && it->out_sec > in_s) ? (it->out_sec - in_s) : 2.5;
            esb_put(&s, "slide%04d dur%.2f photo %s\n", i + 1, dur, it->path);
        }
        return s.buf;
    }

    if (fmt == EDL_FMT_LINES && header && header[0]) {
        esb_put(&s, "# %s\n", header);
    }

    for (int i = 0; i < d->n; i++) {
        const EdlItem *it = &d->v[i];
        if (fmt == EDL_FMT_CSV && i > 0) esb_put(&s, ",");
        int need_sp = 0;
        if (it->has_in)  { esb_put(&s, "%sin%.2f",  need_sp ? " " : "", it->in_sec);  need_sp = 1; }
        if (it->has_out) { esb_put(&s, "%sout%.2f", need_sp ? " " : "", it->out_sec); need_sp = 1; }
        if (it->has_at)  { esb_put(&s, "%sat%.2f",  need_sp ? " " : "", it->at_sec);  need_sp = 1; }
        if (it->has_vol) { esb_put(&s, "%sv%.1f",   need_sp ? " " : "", it->vol_db);  need_sp = 1; }
        if (it->has_fin) { esb_put(&s, "%sfin%.2f", need_sp ? " " : "", it->fin_sec); need_sp = 1; }
        if (it->has_fout){ esb_put(&s, "%sfout%.2f",need_sp ? " " : "", it->fout_sec);need_sp = 1; }
        esb_put(&s, "%s%s", need_sp ? " " : "", it->path);
        if (fmt == EDL_FMT_LINES) esb_put(&s, "\n");
    }
    if (fmt == EDL_FMT_CSV && d->n > 0) esb_put(&s, "\n");
    return s.buf;
}

typedef struct {
    EdlItem item;
    int orig_idx;
} SortWrap;

static int cmp_wrap_at(const void *a, const void *b)
{
    const SortWrap *wa = (const SortWrap *)a;
    const SortWrap *wb = (const SortWrap *)b;
    double ta = wa->item.has_at ? wa->item.at_sec : 0.0;
    double tb = wb->item.has_at ? wb->item.at_sec : 0.0;
    if (ta < tb) return -1;
    if (ta > tb) return  1;
    return (wa->orig_idx > wb->orig_idx) - (wa->orig_idx < wb->orig_idx);
}

void edl_sort_by_at(EdlDoc *d)
{
    if (d->n <= 1) return;
    SortWrap *w = xmalloc((size_t)d->n * sizeof(SortWrap));
    for (int i = 0; i < d->n; i++) {
        w[i].item = d->v[i];
        w[i].orig_idx = i;
    }
    qsort(w, (size_t)d->n, sizeof(SortWrap), cmp_wrap_at);
    for (int i = 0; i < d->n; i++) d->v[i] = w[i].item;
    free(w);
}

typedef struct {
    double t;
    int delta;
} SweepEv;

static int cmp_sweep(const void *a, const void *b)
{
    const SweepEv *ea = (const SweepEv *)a;
    const SweepEv *eb = (const SweepEv *)b;
    if (ea->t < eb->t) return -1;
    if (ea->t > eb->t) return  1;
    /* process ends (-1) before starts (+1) at identical timestamps */
    return (ea->delta > eb->delta) - (ea->delta < eb->delta);
}

void edl_compute_stats(const EdlDoc *d, int check_files, EdlStats *st)
{
    memset(st, 0, sizeof(*st));
    st->count = d->n;
    if (d->n == 0) return;

    SweepEv *ev = xmalloc((size_t)(d->n * 2) * sizeof(SweepEv));
    int nev = 0;

    for (int i = 0; i < d->n; i++) {
        const EdlItem *it = &d->v[i];
        /* Count unique source paths */
        int dup = 0;
        for (int j = 0; j < i; j++) {
            if (strcmp(d->v[j].path, it->path) == 0) { dup = 1; break; }
        }
        if (!dup) st->unique_sources++;

        if (check_files && access(it->path, R_OK) != 0) {
            st->missing_files++;
        }

        double in_s = it->has_in ? it->in_sec : 0.0;
        double span = 0.0;
        if (it->has_out) {
            span = it->out_sec - in_s;
            if (span <= 0.0) st->invalid_ranges++;
        }
        double at = it->has_at ? it->at_sec : 0.0;
        double end = at + (span > 0.0 ? span : 0.0);
        if (end > st->total_dur) st->total_dur = end;

        if (span > 0.0) {
            ev[nev++] = (SweepEv){ at, +1 };
            ev[nev++] = (SweepEv){ end, -1 };
        }
    }

    qsort(ev, (size_t)nev, sizeof(SweepEv), cmp_sweep);
    int cur = 0;
    for (int i = 0; i < nev; i++) {
        cur += ev[i].delta;
        if (cur > st->max_overlap) st->max_overlap = cur;
    }
    free(ev);
}

void edl_merge_into(EdlDoc *dst, const EdlDoc *src, double offset_sec, double gain_db)
{
    for (int i = 0; i < src->n; i++) {
        EdlItem it = src->v[i];
        it.at_sec = (it.has_at ? it.at_sec : 0.0) + offset_sec;
        if (it.at_sec < 0.0) it.at_sec = 0.0;
        it.has_at = 1;
        if (fabs(gain_db) > 1e-6) {
            it.vol_db = (it.has_vol ? it.vol_db : 0.0) + gain_db;
            it.has_vol = 1;
        }
        edl_doc_push(dst, &it);
    }
}

void edl_concat_into(EdlDoc *dst, const EdlDoc *src, double crossfade_sec)
{
    EdlStats st;
    edl_compute_stats(dst, 0, &st);
    double off = st.total_dur - (crossfade_sec > 0.0 ? crossfade_sec : 0.0);
    if (off < 0.0) off = 0.0;
    edl_merge_into(dst, src, off, 0.0);
}

void edl_trim(const EdlDoc *src, double from_sec, double to_sec, EdlDoc *out)
{
    if (from_sec < 0.0) from_sec = 0.0;
    for (int i = 0; i < src->n; i++) {
        EdlItem it = src->v[i];
        double at = it.has_at ? it.at_sec : 0.0;
        double in_s = it.has_in ? it.in_sec : 0.0;
        double span = (it.has_out && it.out_sec > in_s) ? (it.out_sec - in_s) : 0.0;
        double end = span > 0.0 ? (at + span) : (to_sec > 0.0 ? to_sec : at + 1e6);

        if (end <= from_sec) continue;
        if (to_sec > 0.0 && at >= to_sec) continue;

        double new_at = at;
        if (new_at < from_sec) {
            double cut = from_sec - new_at;
            in_s += cut;
            new_at = from_sec;
            it.has_in = 1;
        }
        double new_end = (to_sec > 0.0 && end > to_sec) ? to_sec : end;
        if (it.has_out || to_sec > 0.0) {
            it.out_sec = in_s + (new_end - new_at);
            it.has_out = 1;
        }
        it.in_sec = in_s;
        it.at_sec = new_at - from_sec;
        it.has_at = 1;
        if (!it.has_out || it.out_sec > it.in_sec + 1e-4) {
            edl_doc_push(out, &it);
        }
    }
}

void edl_transform(EdlDoc *d, double gain_db, double speed)
{
    if (speed <= 0.0) speed = 1.0;
    for (int i = 0; i < d->n; i++) {
        EdlItem *it = &d->v[i];
        if (fabs(gain_db) > 1e-6) {
            it->vol_db = (it->has_vol ? it->vol_db : 0.0) + gain_db;
            it->has_vol = 1;
        }
        if (fabs(speed - 1.0) > 1e-6) {
            double inv = 1.0 / speed;
            if (it->has_at) it->at_sec *= inv;
            if (it->has_in && it->has_out && it->out_sec > it->in_sec) {
                double dur = (it->out_sec - it->in_sec) * inv;
                it->out_sec = it->in_sec + dur;
            }
            if (it->has_fin) it->fin_sec *= inv;
            if (it->has_fout) it->fout_sec *= inv;
        }
    }
}
