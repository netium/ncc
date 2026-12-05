#include "diag/source.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "diag/diag.h"

void src_init(SrcMgr *m, Arena *a)
{
    m->arena = a;
    vec_init(&m->files, a, sizeof(SrcFile *));
}

uint32_t src_add_buffer(SrcMgr *m, const char *display, const char *data, size_t size)
{
    SrcFile *f = (SrcFile *)arena_alloc(m->arena, sizeof(SrcFile), 8);
    f->id = (uint32_t)vec_len(&m->files);
    f->path = NULL;
    f->display = arena_strdup(m->arena, display);
    f->data = (char *)arena_alloc(m->arena, size + 1, 1);
    if (size)
        memcpy(f->data, data, size);
    f->data[size] = '\0';
    f->size = size;
    f->clean = NULL;
    f->map = NULL;
    f->clean_len = 0;
    f->remaps = NULL;
    f->nremaps = 0;
    f->remaps_cap = 0;
    f->prepared = false;

    size_t nlines = 1;
    for (size_t i = 0; i < size; i++)
        if (data[i] == '\n')
            nlines++;
    f->line_starts = (uint32_t *)arena_alloc(m->arena, nlines * sizeof(uint32_t), 4);
    size_t k = 0;
    f->line_starts[k++] = 0;
    for (size_t i = 0; i < size; i++)
        if (data[i] == '\n')
            f->line_starts[k++] = (uint32_t)(i + 1);
    f->nlines = nlines;

    vec_push_val(&m->files, SrcFile *, f);
    return f->id;
}

bool src_add_file(SrcMgr *m, const char *path, const char *display,
                  uint32_t *id_out, struct Diag *diag)
{
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        if (diag)
            diag_report(diag, ERR_FILE_OPEN, SRC_LOC_NONE, path, strerror(errno));
        return false;
    }
    size_t cap = 8192, len = 0;
    char *buf = (char *)malloc(cap);
    if (!buf) {
        fclose(fp);
        return false;
    }
    for (;;) {
        if (len == cap) {
            cap *= 2;
            char *nb = (char *)realloc(buf, cap);
            if (!nb) {
                free(buf);
                fclose(fp);
                return false;
            }
            buf = nb;
        }
        size_t r = fread(buf + len, 1, cap - len, fp);
        len += r;
        if (r == 0)
            break;
    }
    bool failed = ferror(fp) != 0;
    fclose(fp);
    if (failed) {
        if (diag)
            diag_report(diag, ERR_FILE_READ, SRC_LOC_NONE, path);
        free(buf);
        return false;
    }
    uint32_t id = src_add_buffer(m, display ? display : path, buf, len);
    free(buf);
    SrcFile *f = src_file(m, id);
    f->path = arena_strdup(m->arena, path);
    if (id_out)
        *id_out = id;
    return true;
}

SrcFile *src_file(SrcMgr *m, uint32_t id)
{
    if (id >= vec_len(&m->files))
        return NULL;
    return vec_get(&m->files, SrcFile *, id);
}

void src_prepare(SrcFile *f, Arena *a, bool trigraphs)
{
    if (f->prepared)
        return;
    size_t n = f->size;
    char *out = (char *)arena_alloc(a, n + 1, 1);
    uint32_t *map = (uint32_t *)arena_alloc(a, (n + 1) * sizeof(uint32_t), 4);
    size_t o = 0, i = 0;
    while (i < n) {
        char c = f->data[i];
        size_t adv = 1;
        if (trigraphs && c == '?' && i + 2 < n && f->data[i + 1] == '?') {
            static const char from[] = "=/'()!<>-";
            static const char to[] = "#\\^[]|{}~";
            const char *p = strchr(from, f->data[i + 2]);
            if (p) {
                c = to[p - from];
                adv = 3;
            }
        }
        if (c == '\\') {
            size_t j = i + adv;
            if (j < n && f->data[j] == '\n') {
                i = j + 1;
                continue;
            }
            if (j + 1 < n && f->data[j] == '\r' && f->data[j + 1] == '\n') {
                i = j + 2;
                continue;
            }
        }
        out[o] = c;
        map[o] = (uint32_t)i;
        o++;
        i += adv;
    }
    out[o] = '\0';
    map[o] = (uint32_t)n;
    f->clean = out;
    f->map = map;
    f->clean_len = o;
    f->prepared = true;
}

void src_add_line_remap(SrcFile *f, Arena *a, uint32_t raw_off, uint32_t line,
                        const char *file)
{
    if (f->nremaps == f->remaps_cap) {
        size_t ncap = f->remaps_cap ? f->remaps_cap * 2 : 4;
        LineRemap *nr = (LineRemap *)arena_alloc(a, ncap * sizeof(LineRemap), 8);
        if (f->nremaps)
            memcpy(nr, f->remaps, f->nremaps * sizeof(LineRemap));
        f->remaps = nr;
        f->remaps_cap = ncap;
    }
    /* physical line of raw_off */
    size_t lo = 0, hi = f->nlines;
    while (lo + 1 < hi) {
        size_t mid = (lo + hi) / 2;
        if (f->line_starts[mid] <= raw_off)
            lo = mid;
        else
            hi = mid;
    }
    LineRemap *r = &f->remaps[f->nremaps++];
    r->off = raw_off;
    r->phys_line = (uint32_t)lo + 1;
    r->line = line;
    r->file = file;
}

uint32_t src_raw_offset(const SrcFile *f, size_t clean_off)
{
    if (!f->prepared || !f->map)
        return clean_off <= f->size ? (uint32_t)clean_off : (uint32_t)f->size;
    if (clean_off >= f->clean_len)
        return (uint32_t)f->size;
    return f->map[clean_off];
}

static size_t src_phys_line(const SrcFile *f, uint32_t raw)
{
    size_t lo = 0, hi = f->nlines;
    while (lo + 1 < hi) {
        size_t mid = (lo + hi) / 2;
        if (f->line_starts[mid] <= raw)
            lo = mid;
        else
            hi = mid;
    }
    return lo;
}

void src_locate(SrcMgr *m, SrcLoc loc, const char **file, unsigned *line,
                unsigned *col)
{
    SrcFile *f = src_file(m, loc.file);
    if (!f) {
        *file = NULL;
        *line = 0;
        *col = 0;
        return;
    }
    uint32_t raw = src_raw_offset(f, loc.off);
    size_t li = src_phys_line(f, raw);
    unsigned phys = (unsigned)li + 1;
    const char *name = f->display;
    unsigned ln = phys;
    for (size_t i = f->nremaps; i > 0; i--) {
        LineRemap *r = &f->remaps[i - 1];
        if (r->off <= raw) {
            ln = r->line + (phys - r->phys_line);
            name = r->file;
            break;
        }
    }
    *file = name;
    *line = ln;
    *col = raw - f->line_starts[li] + 1;
}

const char *src_line_text(SrcMgr *m, SrcLoc loc, size_t *len)
{
    SrcFile *f = src_file(m, loc.file);
    if (!f) {
        *len = 0;
        return NULL;
    }
    uint32_t raw = src_raw_offset(f, loc.off);
    size_t li = src_phys_line(f, raw);
    size_t start = f->line_starts[li];
    size_t end = start;
    while (end < f->size && f->data[end] != '\n')
        end++;
    if (end > start && f->data[end - 1] == '\r')
        end--;
    *len = end - start;
    return f->data + start;
}

const char *src_path_dir(Arena *a, const char *path)
{
    const char *slash = strrchr(path, '/');
    if (!slash)
        return "";
    return arena_strndup(a, path, (size_t)(slash - path) + 1);
}
