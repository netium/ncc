/* Unit tests for the System V AMD64 argument classification and the frame
   layout. */
#include "testlib/test.h"
#include "testlib/testutil.h"

#include <string.h>

#include "codegen/mach.h"

static Arena *g_arena;

static void setup(void)
{
    g_arena = arena_create(0);
}

static void teardown(void)
{
    arena_destroy(g_arena);
    g_arena = NULL;
}

/* Builds a struct type from a list of field types. */
static Type *struct_of(TypeKind kind, Type **fields, size_t n)
{
    Record *rec = (Record *)arena_alloc(g_arena, sizeof(Record), 8);
    memset(rec, 0, sizeof *rec);
    rec->is_union = kind == TY_UNION;
    rec->complete = true;
    Field *tail = NULL;
    for (size_t i = 0; i < n; i++) {
        Field *f = (Field *)arena_alloc(g_arena, sizeof(Field), 8);
        memset(f, 0, sizeof *f);
        f->name = "f";
        f->type = fields[i];
        if (tail)
            tail->next = f;
        else
            rec->fields = f;
        tail = f;
    }
    ty_layout_record(rec, g_arena);
    return ty_record(g_arena, kind, rec);
}

static Type *array_of(Type *base, uint64_t len)
{
    return ty_array(g_arena, base, len);
}

static void classify(Type *t, ArgInfo *out)
{
    abi_classify(ty_size(t), ty_align(t), t, out);
}

TEST(abi, scalars)
{
    setup();
    ArgInfo ai;
    classify(ty_basic(TY_INT), &ai);
    CHECK(!ai.memory);
    CHECK_EQ(ai.nclasses, 1);
    CHECK_EQ(ai.cls[0], CLS_INTEGER);

    classify(ty_basic(TY_LONG), &ai);
    CHECK_EQ(ai.nclasses, 1);
    CHECK_EQ(ai.cls[0], CLS_INTEGER);

    classify(ty_basic(TY_DOUBLE), &ai);
    CHECK_EQ(ai.nclasses, 1);
    CHECK_EQ(ai.cls[0], CLS_SSE);

    classify(ty_basic(TY_FLOAT), &ai);
    CHECK_EQ(ai.nclasses, 1);
    CHECK_EQ(ai.cls[0], CLS_SSE);

    classify(ty_pointer(g_arena, ty_basic(TY_INT)), &ai);
    CHECK_EQ(ai.nclasses, 1);
    CHECK_EQ(ai.cls[0], CLS_INTEGER);
    teardown();
}

TEST(abi, small_aggregates)
{
    setup();
    ArgInfo ai;
    Type *ii[2] = { ty_basic(TY_INT), ty_basic(TY_INT) };
    classify(struct_of(TY_STRUCT, ii, 2), &ai);
    CHECK(!ai.memory);
    CHECK_EQ(ai.nclasses, 1);
    CHECK_EQ(ai.cls[0], CLS_INTEGER);

    Type *dd[2] = { ty_basic(TY_DOUBLE), ty_basic(TY_DOUBLE) };
    classify(struct_of(TY_STRUCT, dd, 2), &ai);
    CHECK_EQ(ai.nclasses, 2);
    CHECK_EQ(ai.cls[0], CLS_SSE);
    CHECK_EQ(ai.cls[1], CLS_SSE);

    Type *id[2] = { ty_basic(TY_INT), ty_basic(TY_DOUBLE) };
    classify(struct_of(TY_STRUCT, id, 2), &ai);
    CHECK_EQ(ai.nclasses, 2);
    CHECK_EQ(ai.cls[0], CLS_INTEGER);
    CHECK_EQ(ai.cls[1], CLS_SSE);

    Type *di[2] = { ty_basic(TY_DOUBLE), ty_basic(TY_INT) };
    classify(struct_of(TY_STRUCT, di, 2), &ai);
    CHECK_EQ(ai.nclasses, 2);
    CHECK_EQ(ai.cls[0], CLS_SSE);
    CHECK_EQ(ai.cls[1], CLS_INTEGER);

    Type *ff[2] = { ty_basic(TY_FLOAT), ty_basic(TY_FLOAT) };
    classify(struct_of(TY_STRUCT, ff, 2), &ai);
    CHECK_EQ(ai.nclasses, 1);
    CHECK_EQ(ai.cls[0], CLS_SSE);

    /* an integer field makes the whole eightbyte INTEGER */
    Type *fi[2] = { ty_basic(TY_FLOAT), ty_basic(TY_INT) };
    classify(struct_of(TY_STRUCT, fi, 2), &ai);
    CHECK_EQ(ai.nclasses, 1);
    CHECK_EQ(ai.cls[0], CLS_INTEGER);

    /* twelve bytes still fit in two eightbytes */
    Type *iii[3] = { ty_basic(TY_INT), ty_basic(TY_INT), ty_basic(TY_INT) };
    classify(struct_of(TY_STRUCT, iii, 3), &ai);
    CHECK(!ai.memory);
    CHECK_EQ(ai.nclasses, 2);
    CHECK_EQ(ai.cls[0], CLS_INTEGER);
    CHECK_EQ(ai.cls[1], CLS_INTEGER);
    teardown();
}

TEST(abi, large_and_empty_aggregates_are_passed_in_memory)
{
    setup();
    ArgInfo ai;
    /* more than sixteen bytes does not fit in two registers */
    Type *arr[1] = { array_of(ty_basic(TY_INT), 5) };
    classify(struct_of(TY_STRUCT, arr, 1), &ai);
    CHECK_EQ(ty_size(struct_of(TY_STRUCT, arr, 1)), 20);
    CHECK(ai.memory);
    CHECK_EQ(ai.nclasses, 0);

    Type *big[2] = { ty_basic(TY_DOUBLE), ty_basic(TY_DOUBLE) };
    Type *nested[1] = { struct_of(TY_STRUCT, big, 2) };
    Type *wrapper[2] = { struct_of(TY_STRUCT, nested, 1), ty_basic(TY_LONG) };
    classify(struct_of(TY_STRUCT, wrapper, 2), &ai);
    CHECK(ai.memory);

    abi_classify(0, 1, NULL, &ai);
    CHECK(ai.memory);
    teardown();
}

TEST(abi, arrays_and_unions)
{
    setup();
    ArgInfo ai;
    classify(array_of(ty_basic(TY_INT), 2), &ai);
    CHECK(!ai.memory);
    CHECK_EQ(ai.nclasses, 1);
    CHECK_EQ(ai.cls[0], CLS_INTEGER);

    Type *mix[2] = { ty_basic(TY_INT), ty_basic(TY_DOUBLE) };
    classify(struct_of(TY_UNION, mix, 2), &ai);
    CHECK(!ai.memory);
    CHECK_EQ(ai.nclasses, 1);
    CHECK_EQ(ai.cls[0], CLS_INTEGER);
    teardown();
}

/* ---- frame layout ---- */

static IrFunc *func_of(FrontEnd *fe, const char *src, const char *name)
{
    IrModule *mod = front_end_ir(fe, src);
    if (!mod)
        return NULL;
    for (size_t i = 0; i < vec_len(&mod->funcs); i++) {
        IrFunc *fn = vec_get(&mod->funcs, IrFunc *, i);
        if (strcmp(fn->name, name) == 0)
            return fn;
    }
    test_fail(__FILE__, __LINE__, "no function named %s in: %s", name, src);
    return NULL;
}

static const FrameSlot *param_slot(const Frame *fr, const IrFunc *fn, size_t index)
{
    int slot = vec_get(&fn->params, int, index);
    return &vec_get(&fr->slots, FrameSlot, (size_t)slot);
}

TEST(abi, frame_holds_register_parameters)
{
    FrontEnd *fe = front_end_new();
    IrFunc *fn = func_of(fe, "int f(int a, int b, double c) { return a + b; }", "f");
    REQUIRE(fn != NULL);
    Frame fr;
    frame_layout(fn, &fr, fe->ctx->arena);

    const FrameSlot *a = param_slot(&fr, fn, 0);
    const FrameSlot *b = param_slot(&fr, fn, 1);
    const FrameSlot *c = param_slot(&fr, fn, 2);
    CHECK(a->in_regs);
    CHECK_EQ(a->nregs, 1);
    CHECK_EQ(a->regs[0], RDI);
    CHECK(b->in_regs);
    CHECK_EQ(b->regs[0], RSI);
    CHECK(c->in_regs);
    CHECK_EQ(c->cls[0], CLS_SSE);
    CHECK_EQ(c->regs[0], XMM0);
    /* register parameters live below %rbp */
    CHECK(a->offset < 0);
    CHECK(b->offset < 0);
    CHECK(c->offset < 0);
    CHECK(!fr.has_ret_ptr);
    CHECK_EQ(fr.frame_size % 16, 0);
    front_end_free(fe);
}

TEST(abi, frame_places_overflow_arguments_on_the_stack)
{
    FrontEnd *fe = front_end_new();
    IrFunc *fn = func_of(fe, "int f(int a, int b, int c, int d, int e, int g, int h, int i)"
                             " { return a; }",
                         "f");
    REQUIRE(fn != NULL);
    Frame fr;
    frame_layout(fn, &fr, fe->ctx->arena);
    for (size_t k = 0; k < 6; k++)
        CHECK(param_slot(&fr, fn, k)->in_regs);
    const FrameSlot *h = param_slot(&fr, fn, 6);
    const FrameSlot *i = param_slot(&fr, fn, 7);
    CHECK(!h->in_regs);
    CHECK(!i->in_regs);
    CHECK_EQ(h->offset, 16);
    CHECK_EQ(i->offset, 24);
    CHECK_EQ(fr.stack_args, 16);
    CHECK_EQ(fr.va_nint, 6);
    front_end_free(fe);
}

TEST(abi, frame_reserves_the_hidden_return_pointer)
{
    FrontEnd *fe = front_end_new();
    IrFunc *fn = func_of(fe, "struct Big { int a[6]; };\n"
                             "struct Big f(int x) { struct Big b; b.a[0] = x; return b; }",
                         "f");
    REQUIRE(fn != NULL);
    Frame fr;
    frame_layout(fn, &fr, fe->ctx->arena);
    CHECK(fr.has_ret_ptr);
    CHECK(fr.ret_in_memory);
    CHECK(fr.ret_ptr_off < 0);
    /* the hidden pointer takes %rdi, so the first parameter arrives in %rsi */
    CHECK_EQ(param_slot(&fr, fn, 0)->regs[0], RSI);
    front_end_free(fe);
}

TEST(abi, frame_returns_small_aggregates_in_registers)
{
    FrontEnd *fe = front_end_new();
    IrFunc *fn = func_of(fe, "struct P { int x, y; };\nstruct P f(int a) { struct P p; return p; }",
                         "f");
    REQUIRE(fn != NULL);
    Frame fr;
    frame_layout(fn, &fr, fe->ctx->arena);
    CHECK(!fr.has_ret_ptr);
    CHECK(fr.ret_in_regs);
    CHECK_EQ(fr.ret_nclasses, 1);
    CHECK_EQ(fr.ret_cls[0], CLS_INTEGER);
    front_end_free(fe);
}

TEST(abi, frame_reserves_the_variadic_save_area)
{
    FrontEnd *fe = front_end_new();
    IrFunc *fn = func_of(fe, "int f(int a, ...) { return a; }", "f");
    REQUIRE(fn != NULL);
    Frame fr;
    frame_layout(fn, &fr, fe->ctx->arena);
    CHECK(fr.is_variadic);
    CHECK(fr.reg_save_off < 0);
    CHECK_EQ(fr.va_nint, 1);
    CHECK_EQ(fr.va_nsse, 0);
    CHECK(fr.va_stack_off >= 16);
    front_end_free(fe);
}

TEST(abi, frame_offsets_do_not_overlap)
{
    FrontEnd *fe = front_end_new();
    IrFunc *fn = func_of(fe, "int f(int a) { char c; double d; int e[4]; short s; return a; }",
                         "f");
    REQUIRE(fn != NULL);
    Frame fr;
    frame_layout(fn, &fr, fe->ctx->arena);
    /* every local lies below %rbp and inside the frame */
    for (size_t i = 0; i < vec_len(&fr.slots); i++) {
        const FrameSlot *fs = &vec_get(&fr.slots, FrameSlot, i);
        if (fs->is_param && fs->offset > 0)
            continue;
        CHECK(fs->offset < 0);
        CHECK(fs->offset + (int64_t)fs->size <= 0);
        CHECK(-fs->offset <= fr.frame_size);
    }
    front_end_free(fe);
}

void register_abi_tests(TestRegistry *r)
{
    TEST_ADD(r, abi, scalars);
    TEST_ADD(r, abi, small_aggregates);
    TEST_ADD(r, abi, large_and_empty_aggregates_are_passed_in_memory);
    TEST_ADD(r, abi, arrays_and_unions);
    TEST_ADD(r, abi, frame_holds_register_parameters);
    TEST_ADD(r, abi, frame_places_overflow_arguments_on_the_stack);
    TEST_ADD(r, abi, frame_reserves_the_hidden_return_pointer);
    TEST_ADD(r, abi, frame_returns_small_aggregates_in_registers);
    TEST_ADD(r, abi, frame_reserves_the_variadic_save_area);
    TEST_ADD(r, abi, frame_offsets_do_not_overlap);
}
