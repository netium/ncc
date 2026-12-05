#include "testlib/test.h"

#include <string.h>

#include "ast/type.h"
#include "util/arena.h"

static Arena *g_arena;

static Type *rec_of(TypeKind kind, Field *fields)
{
    Record *rec = (Record *)arena_alloc(g_arena, sizeof(Record), 8);
    rec->is_union = kind == TY_UNION;
    rec->complete = true;
    rec->fields = fields;
    ty_layout_record(rec, g_arena);
    return ty_record(g_arena, kind, rec);
}

static Field *field(const char *name, Type *t, unsigned bit_width, bool is_bitfield)
{
    Field *f = (Field *)arena_alloc(g_arena, sizeof(Field), 8);
    f->name = name;
    f->type = t;
    f->is_bitfield = is_bitfield;
    f->bit_width = bit_width;
    return f;
}

static Field *chain(Field *head, Field *next)
{
    Field *f = head;
    while (f->next)
        f = f->next;
    f->next = next;
    return head;
}

static void setup(void)
{
    g_arena = arena_create(0);
}

static void teardown(void)
{
    arena_destroy(g_arena);
    g_arena = NULL;
}

TEST(types, basic_sizes_and_alignments)
{
    setup();
    CHECK_EQ(ty_size(ty_basic(TY_VOID)), 0);
    CHECK_EQ(ty_size(ty_basic(TY_BOOL)), 1);
    CHECK_EQ(ty_size(ty_basic(TY_CHAR)), 1);
    CHECK_EQ(ty_size(ty_basic(TY_SCHAR)), 1);
    CHECK_EQ(ty_size(ty_basic(TY_UCHAR)), 1);
    CHECK_EQ(ty_size(ty_basic(TY_SHORT)), 2);
    CHECK_EQ(ty_size(ty_basic(TY_USHORT)), 2);
    CHECK_EQ(ty_size(ty_basic(TY_INT)), 4);
    CHECK_EQ(ty_size(ty_basic(TY_UINT)), 4);
    CHECK_EQ(ty_size(ty_basic(TY_LONG)), 8);
    CHECK_EQ(ty_size(ty_basic(TY_ULONG)), 8);
    CHECK_EQ(ty_size(ty_basic(TY_LLONG)), 8);
    CHECK_EQ(ty_size(ty_basic(TY_ULLONG)), 8);
    CHECK_EQ(ty_size(ty_basic(TY_FLOAT)), 4);
    CHECK_EQ(ty_size(ty_basic(TY_DOUBLE)), 8);
    CHECK_EQ(ty_size(ty_basic(TY_LDOUBLE)), 8); /* mapped to double */
    CHECK_EQ(ty_align(ty_basic(TY_INT)), 4);
    CHECK_EQ(ty_align(ty_basic(TY_DOUBLE)), 8);
    CHECK_EQ(ty_align(ty_basic(TY_CHAR)), 1);
    teardown();
}

TEST(types, predicates)
{
    setup();
    CHECK(ty_is_integer(ty_basic(TY_INT)));
    CHECK(ty_is_integer(ty_basic(TY_BOOL)));
    CHECK(!ty_is_integer(ty_basic(TY_FLOAT)));
    CHECK(ty_is_floating(ty_basic(TY_DOUBLE)));
    CHECK(ty_is_arithmetic(ty_basic(TY_CHAR)));
    CHECK(ty_is_scalar(ty_basic(TY_INT)));
    CHECK(!ty_is_scalar(ty_basic(TY_VOID)));
    CHECK(ty_is_signed(ty_basic(TY_CHAR)));
    CHECK(!ty_is_signed(ty_basic(TY_UCHAR)));
    CHECK(ty_rank(ty_basic(TY_INT)) > ty_rank(ty_basic(TY_SHORT)));
    CHECK(ty_rank(ty_basic(TY_LLONG)) > ty_rank(ty_basic(TY_LONG)));
    CHECK(ty_rank(ty_basic(TY_INT)) > ty_rank(ty_basic(TY_CHAR)));
    CHECK(!ty_is_complete(ty_basic(TY_VOID)));
    CHECK(ty_is_complete(ty_basic(TY_INT)));
    teardown();
}

TEST(types, pointers_and_arrays)
{
    setup();
    Type *pi = ty_pointer(g_arena, ty_basic(TY_INT));
    CHECK(ty_is_pointer(pi));
    CHECK_EQ(ty_size(pi), 8);
    CHECK(ty_is_complete(pi));
    Type *a3 = ty_array(g_arena, ty_basic(TY_INT), 3);
    CHECK(ty_is_array(a3));
    CHECK_EQ(ty_size(a3), 12);
    CHECK_EQ(ty_align(a3), 4);
    Type *ainc = ty_array(g_arena, ty_basic(TY_INT), 0);
    CHECK(!ty_is_complete(ainc));
    Type *aa = ty_array(g_arena, a3, 2);
    CHECK_EQ(ty_size(aa), 24);
    CHECK(ty_compatible(a3, ty_array(g_arena, ty_basic(TY_INT), 3)));
    CHECK(ty_compatible(a3, ainc));
    CHECK(!ty_compatible(a3, ty_array(g_arena, ty_basic(TY_INT), 4)));
    teardown();
}

TEST(types, qualifiers)
{
    setup();
    Type *ci = ty_qualified(g_arena, ty_basic(TY_INT), Q_CONST);
    CHECK(ty_quals(ci) == Q_CONST);
    CHECK(!ty_compatible(ci, ty_basic(TY_INT)));
    CHECK(ty_compatible(ci, ty_qualified(g_arena, ty_basic(TY_INT), Q_CONST)));
    CHECK(ty_unqual(g_arena, ci) == ty_basic(TY_INT));
    /* The qualifiers of an array are those of its element. */
    Type *ca = ty_array(g_arena, ci, 4);
    CHECK(ty_quals(ca) == Q_CONST);
    teardown();
}

TEST(types, struct_layout)
{
    setup();
    Type *t1 = rec_of(TY_STRUCT, field("a", ty_basic(TY_INT), 0, false));
    CHECK_EQ(t1->rec->size, 4);
    CHECK_EQ(t1->rec->align, 4);
    CHECK_EQ(t1->rec->fields->offset, 0);

    Field *f2 = field("a", ty_basic(TY_CHAR), 0, false);
    f2 = chain(f2, field("b", ty_basic(TY_INT), 0, false));
    f2 = chain(f2, field("c", ty_basic(TY_CHAR), 0, false));
    Type *t2 = rec_of(TY_STRUCT, f2);
    CHECK_EQ(t2->rec->fields->offset, 0);
    CHECK_EQ(t2->rec->fields->next->offset, 4);
    CHECK_EQ(t2->rec->fields->next->next->offset, 8);
    CHECK_EQ(t2->rec->size, 12);
    CHECK_EQ(t2->rec->align, 4);

    Field *f3 = field("d", ty_basic(TY_DOUBLE), 0, false);
    f3 = chain(f3, field("c", ty_basic(TY_CHAR), 0, false));
    Type *t3 = rec_of(TY_STRUCT, f3);
    CHECK_EQ(t3->rec->fields->next->offset, 8);
    CHECK_EQ(t3->rec->size, 16);
    CHECK_EQ(t3->rec->align, 8);

    /* An empty trailing member still rounds the size up. */
    Field *f4 = field("a", ty_basic(TY_INT), 0, false);
    f4 = chain(f4, field("b", ty_basic(TY_CHAR), 0, false));
    Type *t4 = rec_of(TY_STRUCT, f4);
    CHECK_EQ(t4->rec->size, 8);
    teardown();
}

TEST(types, nested_struct_layout)
{
    setup();
    Type *inner = rec_of(TY_STRUCT, field("x", ty_basic(TY_INT), 0, false));
    Field *f = field("a", ty_basic(TY_CHAR), 0, false);
    f = chain(f, field("s", inner, 0, false));
    f = chain(f, field("b", ty_basic(TY_CHAR), 0, false));
    Type *outer = rec_of(TY_STRUCT, f);
    CHECK_EQ(outer->rec->fields->next->offset, 4);
    CHECK_EQ(outer->rec->fields->next->next->offset, 8);
    CHECK_EQ(outer->rec->size, 12);
    teardown();
}

TEST(types, bitfield_layout)
{
    setup();
    /* struct { char a; int b : 24; int c : 8; } -> 8 bytes */
    Field *f = field("a", ty_basic(TY_CHAR), 0, false);
    f = chain(f, field("b", ty_basic(TY_INT), 24, true));
    f = chain(f, field("c", ty_basic(TY_INT), 8, true));
    Type *t = rec_of(TY_STRUCT, f);
    CHECK_EQ(t->rec->fields->next->offset, 0);
    CHECK_EQ(t->rec->fields->next->bit_off, 8);
    CHECK_EQ(t->rec->fields->next->next->offset, 4);
    CHECK_EQ(t->rec->fields->next->next->bit_off, 0);
    CHECK_EQ(t->rec->size, 8);

    /* struct { int a : 3; char b; } -> 4 bytes */
    Field *g = field("a", ty_basic(TY_INT), 3, true);
    g = chain(g, field("b", ty_basic(TY_CHAR), 0, false));
    Type *t2 = rec_of(TY_STRUCT, g);
    CHECK_EQ(t2->rec->fields->next->offset, 1);
    CHECK_EQ(t2->rec->size, 4);

    /* A zero-width bit-field forces alignment to the next unit. */
    Field *h = field("a", ty_basic(TY_CHAR), 3, true);
    h = chain(h, field(NULL, ty_basic(TY_INT), 0, true));
    h = chain(h, field("b", ty_basic(TY_INT), 4, true));
    Type *t3 = rec_of(TY_STRUCT, h);
    CHECK_EQ(t3->rec->fields->next->next->offset, 4);
    CHECK_EQ(t3->rec->fields->next->next->bit_off, 0);
    CHECK_EQ(t3->rec->size, 8);

    /* A bit-field never straddles an alignment boundary of its type. */
    Field *k = field("a", ty_basic(TY_INT), 20, true);
    k = chain(k, field("b", ty_basic(TY_INT), 20, true));
    Type *t4 = rec_of(TY_STRUCT, k);
    CHECK_EQ(t4->rec->fields->next->offset, 4);
    CHECK_EQ(t4->rec->size, 8);
    teardown();
}

TEST(types, union_layout)
{
    setup();
    Field *f = field("i", ty_basic(TY_INT), 0, false);
    f = chain(f, field("d", ty_basic(TY_DOUBLE), 0, false));
    f = chain(f, field("c", ty_basic(TY_CHAR), 0, false));
    Type *u = rec_of(TY_UNION, f);
    CHECK_EQ(u->rec->size, 8);
    CHECK_EQ(u->rec->align, 8);
    CHECK_EQ(u->rec->fields->offset, 0);
    CHECK_EQ(u->rec->fields->next->offset, 0);
    CHECK_EQ(u->rec->fields->next->next->offset, 0);
    teardown();
}

TEST(types, flexible_array_member)
{
    setup();
    Field *f = field("n", ty_basic(TY_INT), 0, false);
    f = chain(f, field("data", ty_array(g_arena, ty_basic(TY_CHAR), 0), 0, false));
    Type *t = rec_of(TY_STRUCT, f);
    CHECK_EQ(t->rec->size, 4);
    CHECK_EQ(ty_field_find(t->rec, "data")->offset, 4);
    teardown();
}

TEST(types, field_lookup)
{
    setup();
    Field *f = field("a", ty_basic(TY_INT), 0, false);
    f = chain(f, field("b", ty_basic(TY_CHAR), 0, false));
    Type *t = rec_of(TY_STRUCT, f);
    CHECK(ty_field_find(t->rec, "a") != NULL);
    CHECK(ty_field_find(t->rec, "b") != NULL);
    CHECK(ty_field_find(t->rec, "c") == NULL);
    teardown();
}

TEST(types, function_compatibility)
{
    setup();
    Type *vi = ty_basic(TY_VOID);
    Type *f1 = ty_func(g_arena, vi, NULL, 0); /* unprototyped */
    Param *p = ty_param_append(g_arena, NULL, "a", ty_basic(TY_INT), SRC_LOC_NONE);
    Type *f2 = ty_func(g_arena, vi, p, FN_PROTOTYPE);
    Param *q = ty_param_append(g_arena, NULL, "a", ty_basic(TY_FLOAT), SRC_LOC_NONE);
    Type *f3 = ty_func(g_arena, vi, q, FN_PROTOTYPE);
    Param *r = ty_param_append(g_arena, NULL, "a", ty_basic(TY_INT), SRC_LOC_NONE);
    Type *f4 = ty_func(g_arena, vi, r, FN_PROTOTYPE | FN_VARIADIC);

    CHECK(ty_compatible(f1, f2));  /* unprototyped vs prototyped */
    CHECK(!ty_compatible(f2, f3)); /* int vs float parameter */
    CHECK(!ty_compatible(f1, f4)); /* variadic prototype vs unprototyped */
    CHECK(ty_compatible(f2, ty_func(g_arena, vi, ty_param_append(g_arena, NULL, NULL,
                                                               ty_basic(TY_INT), SRC_LOC_NONE),
                                    FN_PROTOTYPE)));
    teardown();
}

TEST(types, composite_types)
{
    setup();
    Type *inc = ty_array(g_arena, ty_basic(TY_INT), 0);
    Type *full = ty_array(g_arena, ty_basic(TY_INT), 5);
    Type *comp = ty_composite(g_arena, inc, full);
    CHECK_EQ(comp->len, 5);

    Type *vi = ty_basic(TY_VOID);
    Type *unproto = ty_func(g_arena, vi, NULL, 0);
    Param *p = ty_param_append(g_arena, NULL, "a", ty_basic(TY_INT), SRC_LOC_NONE);
    Type *proto = ty_func(g_arena, vi, p, FN_PROTOTYPE);
    CHECK(ty_composite(g_arena, unproto, proto) == proto);
    CHECK(ty_composite(g_arena, proto, unproto) == proto);
    teardown();
}

TEST(types, printing)
{
    setup();
    CHECK_STR_EQ(ty_str(ty_basic(TY_INT), g_arena), "int");
    CHECK_STR_EQ(ty_str(ty_basic(TY_ULLONG), g_arena), "unsigned long long");
    CHECK_STR_EQ(ty_str(ty_pointer(g_arena, ty_basic(TY_CHAR)), g_arena), "char *");
    CHECK_STR_EQ(ty_str(ty_pointer(g_arena, ty_pointer(g_arena, ty_basic(TY_INT))),
                        g_arena),
                 "int **");
    CHECK_STR_EQ(ty_str(ty_array(g_arena, ty_basic(TY_INT), 3), g_arena), "int [3]");
    CHECK_STR_EQ(ty_str(ty_array(g_arena, ty_basic(TY_INT), 0), g_arena), "int []");
    CHECK_STR_EQ(ty_str(ty_pointer(g_arena, ty_array(g_arena, ty_basic(TY_INT), 3)),
                        g_arena),
                 "int (*)[3]");
    CHECK_STR_EQ(ty_str(ty_array(g_arena, ty_pointer(g_arena, ty_basic(TY_INT)), 3),
                        g_arena),
                 "int *[3]");
    Param *p = ty_param_append(g_arena, NULL, "a", ty_basic(TY_INT), SRC_LOC_NONE);
    Type *fn = ty_func(g_arena, ty_basic(TY_INT), p, FN_PROTOTYPE);
    CHECK_STR_EQ(ty_str(fn, g_arena), "int (int)");
    CHECK_STR_EQ(ty_str(ty_pointer(g_arena, fn), g_arena), "int (*)(int)");
    CHECK_STR_EQ(ty_str(ty_qualified(g_arena, ty_basic(TY_INT), Q_CONST), g_arena),
                 "const int");
    CHECK_STR_EQ(ty_str(ty_qualified(g_arena, ty_pointer(g_arena, ty_basic(TY_CHAR)),
                                     Q_CONST),
                        g_arena),
                 "char * const");
    Type *rec = rec_of(TY_STRUCT, field("a", ty_basic(TY_INT), 0, false));
    rec->rec->tag = "S";
    CHECK_STR_EQ(ty_str(rec, g_arena), "struct S");
    teardown();
}

void register_types_tests(TestRegistry *r)
{
    TEST_ADD(r, types, basic_sizes_and_alignments);
    TEST_ADD(r, types, predicates);
    TEST_ADD(r, types, pointers_and_arrays);
    TEST_ADD(r, types, qualifiers);
    TEST_ADD(r, types, struct_layout);
    TEST_ADD(r, types, nested_struct_layout);
    TEST_ADD(r, types, bitfield_layout);
    TEST_ADD(r, types, union_layout);
    TEST_ADD(r, types, flexible_array_member);
    TEST_ADD(r, types, field_lookup);
    TEST_ADD(r, types, function_compatibility);
    TEST_ADD(r, types, composite_types);
    TEST_ADD(r, types, printing);
}
