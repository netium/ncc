#include "diag/diag.h"

#include <stdlib.h>
#include <string.h>

typedef struct DiagInfo {
    DiagKind    kind;
    DiagGroup   group;
    const char *fmt;
} DiagInfo;

static const DiagInfo diag_table[DIAG__COUNT] = {
#define DIAG(id, kind, group, fmt) { DK_##kind, DG_##group, fmt },
#include "diag.def"
#undef DIAG
};

static const char *const diag_names[DIAG__COUNT] = {
#define DIAG(id, kind, group, fmt) #id,
#include "diag.def"
#undef DIAG
};

#define DIAG_DEFAULT_ERROR_LIMIT 20

void diag_init(Diag *d, Arena *arena, SrcMgr *src, FILE *out)
{
    d->arena = arena;
    d->src = src;
    d->out = out;
    vec_init(&d->entries, arena, sizeof(DiagEntry));
    d->n_errors = 0;
    d->n_warnings = 0;
    d->error_limit = DIAG_DEFAULT_ERROR_LIMIT;
    d->werror = false;
    d->wall = false;
    d->wextra = false;
    d->no_warnings = false;
    d->capture = false;
    d->fatal = false;
}

DiagKind diag_kind_of(DiagId id)
{
    return diag_table[id].kind;
}

DiagGroup diag_group_of(DiagId id)
{
    return diag_table[id].group;
}

const char *diag_id_name(DiagId id)
{
    return diag_names[id];
}

bool diag_enabled(const Diag *d, DiagKind kind, DiagGroup group)
{
    if (kind == DK_NOTE)
        return true;
    if (kind == DK_ERROR)
        return true;
    if (d->no_warnings)
        return false;
    if (group == DG_WALL && !d->wall && !d->werror)
        return false;
    if (group == DG_EXTRA && !d->wextra && !d->werror)
        return false;
    return true;
}

static const char *kind_str(DiagKind k)
{
    switch (k) {
    case DK_ERROR:
        return "error";
    case DK_WARNING:
        return "warning";
    default:
        return "note";
    }
}

static char *diag_vformat(Arena *arena, const char *fmt, va_list ap)
{
    va_list ap2;
    va_copy(ap2, ap);
    int n = vsnprintf(NULL, 0, fmt, ap);
    if (n < 0) {
        va_end(ap2);
        return arena_strdup(arena, fmt);
    }
    char *p = (char *)arena_alloc(arena, (size_t)n + 1, 1);
    vsnprintf(p, (size_t)n + 1, fmt, ap2);
    va_end(ap2);
    return p;
}

static void diag_print_entry(Diag *d, FILE *out, const DiagEntry *e)
{
    const char *file;
    unsigned line, col;
    src_locate(d->src, e->loc, &file, &line, &col);
    if (!file) {
        fprintf(out, "ncc: %s: %s\n", kind_str(e->kind), e->msg);
        return;
    }
    fprintf(out, "%s:%u:%u: %s: %s\n", file, line, col, kind_str(e->kind), e->msg);

    size_t len = 0;
    const char *text = src_line_text(d->src, e->loc, &len);
    if (!text)
        return;
    fwrite(text, 1, len, out);
    fputc('\n', out);

    unsigned width = 1;
    if (e->end.file != SRC_LOC_NONE.file) {
        const char *efile;
        unsigned eline, ecol;
        src_locate(d->src, e->end, &efile, &eline, &ecol);
        if (efile == file && eline == line && ecol > col)
            width = ecol - col;
    }
    for (unsigned i = 1; i < col; i++)
        fputc(i - 1 < len && text[i - 1] == '\t' ? '\t' : ' ', out);
    fputc('^', out);
    for (unsigned i = 1; i < width; i++)
        fputc('~', out);
    fputc('\n', out);
}

static void diag_add(Diag *d, DiagKind kind, DiagGroup group, SrcLoc loc,
                     SrcLoc end, char *msg)
{
    if (!diag_enabled(d, kind, group))
        return;
    if (kind == DK_WARNING && d->werror)
        kind = DK_ERROR;

    DiagEntry *e = (DiagEntry *)vec_push(&d->entries);
    e->kind = kind;
    e->loc = loc;
    e->end = end;
    e->msg = msg;

    if (kind == DK_ERROR)
        d->n_errors++;
    else if (kind == DK_WARNING)
        d->n_warnings++;

    if (d->fatal)
        return;
    if (kind == DK_ERROR && d->n_errors > d->error_limit) {
        d->fatal = true;
        if (!d->capture && d->out)
            fprintf(d->out, "ncc: too many errors emitted, stopping now\n");
        return;
    }
    if (!d->capture && d->out)
        diag_print_entry(d, d->out, e);
}

void diag_vreport(Diag *d, DiagId id, SrcLoc loc, va_list ap)
{
    const DiagInfo *info = &diag_table[id];
    if (!diag_enabled(d, info->kind, info->group))
        return;
    char *msg = diag_vformat(d->arena, info->fmt, ap);
    diag_add(d, info->kind, info->group, loc, SRC_LOC_NONE, msg);
}

void diag_report_range(Diag *d, DiagId id, SrcLoc loc, SrcLoc end, ...)
{
    const DiagInfo *info = &diag_table[id];
    if (!diag_enabled(d, info->kind, info->group))
        return;
    va_list ap;
    va_start(ap, end);
    char *msg = diag_vformat(d->arena, info->fmt, ap);
    va_end(ap);
    diag_add(d, info->kind, info->group, loc, end, msg);
}

void diag_report(Diag *d, DiagId id, SrcLoc loc, ...)
{
    const DiagInfo *info = &diag_table[id];
    if (!diag_enabled(d, info->kind, info->group))
        return;
    va_list ap;
    va_start(ap, loc);
    char *msg = diag_vformat(d->arena, info->fmt, ap);
    va_end(ap);
    diag_add(d, info->kind, info->group, loc, SRC_LOC_NONE, msg);
}

void diag_note(Diag *d, SrcLoc loc, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    char *msg = diag_vformat(d->arena, fmt, ap);
    va_end(ap);
    diag_add(d, DK_NOTE, DG_NONE, loc, SRC_LOC_NONE, msg);
}

void diag_flush(Diag *d)
{
    if (!d->out)
        return;
    for (size_t i = 0; i < vec_len(&d->entries); i++)
        diag_print_entry(d, d->out, (const DiagEntry *)vec_at(&d->entries, i));
    if (d->fatal)
        fprintf(d->out, "ncc: too many errors emitted, stopping now\n");
    d->entries.len = 0;
}

bool diag_has_errors(const Diag *d)
{
    return d->n_errors > 0;
}
