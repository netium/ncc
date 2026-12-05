/* Diagnostics: collection, gating and formatting. */
#ifndef NCC_DIAG_DIAG_H
#define NCC_DIAG_DIAG_H

#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>

#include "diag/source.h"
#include "util/arena.h"
#include "util/vec.h"

typedef enum {
#define DIAG(id, kind, group, fmt) id,
#include "diag.def"
#undef DIAG
    DIAG__COUNT
} DiagId;

typedef enum { DK_ERROR, DK_WARNING, DK_NOTE } DiagKind;
typedef enum { DG_NONE, DG_WALL, DG_EXTRA } DiagGroup;

typedef struct DiagEntry {
    DiagKind kind;
    SrcLoc   loc;
    SrcLoc   end; /* SRC_LOC_NONE when there is no range */
    char    *msg;
} DiagEntry;

typedef struct Diag {
    Arena   *arena;
    SrcMgr  *src;
    FILE    *out;
    Vec      entries; /* DiagEntry, every diagnostic that was accepted */
    unsigned n_errors;
    unsigned n_warnings;
    unsigned error_limit;
    bool     werror;
    bool     wall;
    bool     wextra;
    bool     no_warnings;
    bool     capture; /* do not print; the caller prints with diag_flush */
    bool     fatal;   /* error limit reached */
} Diag;

void diag_init(Diag *d, Arena *arena, SrcMgr *src, FILE *out);

/* True when a diagnostic of this kind and group would be reported. */
bool diag_enabled(const Diag *d, DiagKind kind, DiagGroup group);

DiagKind  diag_kind_of(DiagId id);
DiagGroup diag_group_of(DiagId id);
const char *diag_id_name(DiagId id);

void diag_report(Diag *d, DiagId id, SrcLoc loc, ...);
void diag_vreport(Diag *d, DiagId id, SrcLoc loc, va_list ap);
void diag_report_range(Diag *d, DiagId id, SrcLoc loc, SrcLoc end, ...);
void diag_note(Diag *d, SrcLoc loc, const char *fmt, ...);

/* Prints everything collected so far, in order. */
void diag_flush(Diag *d);

bool diag_has_errors(const Diag *d);

#endif /* NCC_DIAG_DIAG_H */
