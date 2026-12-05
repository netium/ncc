#include "testlib/test.h"

void register_arena_tests(TestRegistry *r);
void register_vec_tests(TestRegistry *r);
void register_strbuf_tests(TestRegistry *r);
void register_hashmap_tests(TestRegistry *r);
void register_intern_tests(TestRegistry *r);
void register_source_tests(TestRegistry *r);
void register_diag_tests(TestRegistry *r);
void register_lexer_tests(TestRegistry *r);
void register_cpp_macro_tests(TestRegistry *r);
void register_cpp_expr_tests(TestRegistry *r);
void register_cpp_directive_tests(TestRegistry *r);
void register_types_tests(TestRegistry *r);
void register_parser_tests(TestRegistry *r);
void register_sema_tests(TestRegistry *r);
void register_ir_tests(TestRegistry *r);
void register_ir_opt_tests(TestRegistry *r);
void register_abi_tests(TestRegistry *r);
void register_regalloc_tests(TestRegistry *r);
void register_codegen_tests(TestRegistry *r);

static void register_all(TestRegistry *r)
{
    register_arena_tests(r);
    register_vec_tests(r);
    register_strbuf_tests(r);
    register_hashmap_tests(r);
    register_intern_tests(r);
    register_source_tests(r);
    register_diag_tests(r);
    register_lexer_tests(r);
    register_cpp_macro_tests(r);
    register_cpp_expr_tests(r);
    register_cpp_directive_tests(r);
    register_types_tests(r);
    register_parser_tests(r);
    register_sema_tests(r);
    register_ir_tests(r);
    register_ir_opt_tests(r);
    register_abi_tests(r);
    register_regalloc_tests(r);
    register_codegen_tests(r);
}

int main(int argc, char **argv)
{
    return test_run_all(argc, argv, "unit tests", register_all);
}
