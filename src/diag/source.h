/* Source file table, locations and the translation phases 1-2. */
#ifndef NCC_DIAG_SOURCE_H
#define NCC_DIAG_SOURCE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "util/arena.h"
#include "util/vec.h"

struct Diag;

/* A location is a file index plus a byte offset into that file's cleaned
   text (see src_prepare). */
typedef struct SrcLoc {
    uint32_t file;
    uint32_t off;
} SrcLoc;

#define SRC_LOC_NONE ((SrcLoc){ 0xffffffffu, 0u })

typedef struct LineRemap {
    uint32_t    off;       /* raw offset at which the #line takes effect */
    uint32_t    phys_line; /* physical line of that offset */
    uint32_t    line;      /* presumed line */
    const char *file;      /* presumed file name */
} LineRemap;

typedef struct SrcFile {
    uint32_t    id;
    const char *path;    /* path used to open the file; NULL for buffers */
    const char *display; /* name used in diagnostics and __FILE__ */
    char       *data;    /* raw contents, NUL-terminated */
    size_t      size;
    char       *clean;   /* after trigraph replacement and line splicing */
    uint32_t   *map;     /* clean[i] -> raw offset; map[clean_len] == size */
    size_t      clean_len;
    uint32_t   *line_starts;
    size_t      nlines;
    LineRemap  *remaps;
    size_t      nremaps;
    size_t      remaps_cap;
    bool        prepared;
} SrcFile;

typedef struct SrcMgr {
    Arena *arena;
    Vec    files; /* SrcFile * */
} SrcMgr;

void        src_init(SrcMgr *m, Arena *a);

/* Copies data into the arena and returns the new file's id. */
uint32_t    src_add_buffer(SrcMgr *m, const char *display, const char *data, size_t size);

/* Reads a file from disk. On failure reports through diag (if not NULL) and
   returns false. */
bool        src_add_file(SrcMgr *m, const char *path, const char *display,
                         uint32_t *id_out, struct Diag *diag);

SrcFile    *src_file(SrcMgr *m, uint32_t id);

/* Translation phases 1 and 2: trigraph replacement and line splicing. */
void        src_prepare(SrcFile *f, Arena *a, bool trigraphs);

void        src_add_line_remap(SrcFile *f, Arena *a, uint32_t raw_off,
                               uint32_t line, const char *file);

/* Presumed file, line and column (1-based), honouring #line remaps. */
void        src_locate(SrcMgr *m, SrcLoc loc, const char **file, unsigned *line,
                       unsigned *col);

/* Text of the physical line containing loc, without its newline. */
const char *src_line_text(SrcMgr *m, SrcLoc loc, size_t *len);

uint32_t    src_raw_offset(const SrcFile *f, size_t clean_off);

/* Directory part of path, including the trailing slash; "" when there is none. */
const char *src_path_dir(Arena *a, const char *path);

#endif /* NCC_DIAG_SOURCE_H */
