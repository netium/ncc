/* System V AMD64 argument classification and stack frame layout. */
#include "codegen/mach.h"

#include <string.h>

const Reg abi_int_args[6] = { RDI, RSI, RDX, RCX, R8, R9 };
const Reg abi_sse_args[8] = { XMM0, XMM1, XMM2, XMM3, XMM4, XMM5, XMM6, XMM7 };

static ArgClass merge_class(ArgClass a, ArgClass b)
{
    if (a == b || b == CLS_NONE)
        return a;
    if (a == CLS_NONE)
        return b;
    if (a == CLS_MEMORY || b == CLS_MEMORY)
        return CLS_MEMORY;
    if (a == CLS_INTEGER || b == CLS_INTEGER)
        return CLS_INTEGER;
    return CLS_SSE;
}

/* Classifies each eightbyte of a type by walking its scalar fields. */
static void classify_type(const Type *t, uint64_t base, ArgClass *cls)
{
    switch (t->kind) {
    case TY_STRUCT:
    case TY_UNION: {
        const Record *rec = t->rec;
        for (const Field *f = rec->fields; f; f = f->next) {
            if (f->is_bitfield) {
                cls[(base + f->offset) / 8] =
                    merge_class(cls[(base + f->offset) / 8], CLS_INTEGER);
                continue;
            }
            classify_type(f->type, base + f->offset, cls);
        }
        return;
    }
    case TY_ARRAY: {
        uint64_t esz = ty_size(t->base);
        for (uint64_t i = 0; i < t->len; i++)
            classify_type(t->base, base + i * esz, cls);
        return;
    }
    case TY_FLOAT:
    case TY_DOUBLE:
    case TY_LDOUBLE:
        cls[base / 8] = merge_class(cls[base / 8], CLS_SSE);
        return;
    default:
        cls[base / 8] = merge_class(cls[base / 8], CLS_INTEGER);
        return;
    }
}

void abi_classify(uint64_t size, unsigned align, const Type *type, ArgInfo *out)
{
    memset(out, 0, sizeof *out);
    out->size = size;
    out->align = align ? align : 1;
    if (size == 0 || size > 16) {
        out->memory = true;
        return;
    }
    ArgClass cls[2] = { CLS_NONE, CLS_NONE };
    if (type)
        classify_type(type, 0, cls);
    else
        cls[0] = CLS_INTEGER;
    if (cls[0] == CLS_MEMORY || cls[1] == CLS_MEMORY) {
        out->memory = true;
        return;
    }
    out->nclasses = size > 8 ? 2 : 1;
    out->cls[0] = cls[0] == CLS_NONE ? CLS_INTEGER : cls[0];
    if (out->nclasses == 2)
        out->cls[1] = cls[1] == CLS_NONE ? CLS_INTEGER : cls[1];
    out->memory = false;
}

/* ---- frame layout ---- */

typedef struct PendingSlot {
    int      index;
    uint64_t size;
    unsigned align;
    bool     incoming; /* an argument passed on the stack */
    int64_t  offset;
} PendingSlot;

static int64_t align_down(int64_t v, int64_t a)
{
    return v & ~(a - 1);
}

static int64_t align_up(int64_t v, int64_t a)
{
    return (v + a - 1) & ~(a - 1);
}

/* Decides which parameters arrive in registers and which on the stack, and
   lays out the frame. The classification mirrors the call sequence in
   isel.c. */
void frame_layout(const IrFunc *fn, Frame *fr, Arena *arena)
{
    memset(fr, 0, sizeof *fr);
    vec_init(&fr->slots, arena, sizeof(FrameSlot));
    fr->is_variadic = fn->is_variadic;

    size_t nslots = vec_len(&fn->slots);
    for (size_t i = 0; i < nslots; i++) {
        const IrSlot *s = &vec_get(&fn->slots, IrSlot, i);
        FrameSlot *fs = (FrameSlot *)vec_push(&fr->slots);
        fs->offset = 0;
        fs->size = s->size;
        fs->align = s->align;
        fs->is_param = s->is_param;
        fs->in_regs = false;
        fs->nregs = 0;
        fs->regs[0] = fs->regs[1] = REG_NONE;
        fs->cls[0] = fs->cls[1] = CLS_NONE;
    }

    /* Incoming arguments: walk the parameter slots in order. */
    int nint = 0, nsse = 0;
    int64_t stack_off = 16; /* above the saved return address and %rbp */
    if (fn->ret_aggregate) {
        ArgInfo ri;
        abi_classify(fn->ret_size, fn->ret_align, fn->ret_type, &ri);
        if (ri.memory) {
            fr->has_ret_ptr = true;
            fr->ret_in_memory = true;
            nint = 1; /* the hidden pointer takes %rdi */
        } else {
            fr->ret_in_regs = true;
            fr->ret_nclasses = ri.nclasses;
            fr->ret_cls[0] = ri.cls[0];
            fr->ret_cls[1] = ri.cls[1];
        }
    }
    for (size_t i = 0; i < vec_len(&fn->params); i++) {
        int slot = vec_get(&fn->params, int, i);
        const IrSlot *s = &vec_get(&fn->slots, IrSlot, (size_t)slot);
        ArgInfo ai;
        abi_classify(s->size, s->align, s->type, &ai);
        bool in_regs = !ai.memory;
        int need_int = 0, need_sse = 0;
        for (int k = 0; k < ai.nclasses; k++) {
            if (ai.cls[k] == CLS_INTEGER)
                need_int++;
            else if (ai.cls[k] == CLS_SSE)
                need_sse++;
        }
        if (in_regs && (nint + need_int > 6 || nsse + need_sse > 8))
            in_regs = false;
        FrameSlot *fs = &vec_get(&fr->slots, FrameSlot, (size_t)slot);
        if (in_regs) {
            fs->in_regs = true;
            fs->nregs = ai.nclasses;
            for (int k = 0; k < ai.nclasses; k++) {
                fs->cls[k] = ai.cls[k];
                if (ai.cls[k] == CLS_INTEGER)
                    fs->regs[k] = abi_int_args[nint++];
                else
                    fs->regs[k] = abi_sse_args[nsse++];
            }
            fs->offset = 0; /* assigned in the local area below */
        } else {
            int64_t a = (int64_t)(s->align > 8 ? s->align : 8);
            stack_off = align_up(stack_off, a);
            fs->offset = stack_off;
            stack_off += (int64_t)((s->size + 7) & ~(uint64_t)7);
        }
    }
    fr->stack_args = stack_off - 16;
    fr->va_nint = nint;
    fr->va_nsse = nsse;
    fr->va_stack_off = stack_off;

    /* Local area: everything that is not an incoming stack argument. */
    int64_t off = 0;
    for (size_t i = 0; i < nslots; i++) {
        FrameSlot *fs = &vec_get(&fr->slots, FrameSlot, i);
        const IrSlot *s = &vec_get(&fn->slots, IrSlot, i);
        if (s->is_param && fs->offset > 0)
            continue; /* incoming stack argument */
        int64_t a = (int64_t)(fs->align ? fs->align : 1);
        off -= (int64_t)fs->size;
        off = align_down(off, a);
        fs->offset = off;
    }
    if (fr->has_ret_ptr) {
        off -= 8;
        off = align_down(off, 8);
        fr->ret_ptr_off = off;
    }
    if (fn->is_variadic) {
        off -= 176;
        off = align_down(off, 16);
        fr->reg_save_off = off;
    }
    off -= 40;
    off = align_down(off, 8);
    fr->callee_save_off = off;
    fr->spill_base = off;
    /* frame_size counts the bytes below %rbp and must be a multiple of 16. */
    fr->frame_size = (-off + 15) & ~(int64_t)15;
}

int64_t frame_slot_offset(const Frame *fr, int slot)
{
    return vec_get(&fr->slots, FrameSlot, (size_t)slot).offset;
}
