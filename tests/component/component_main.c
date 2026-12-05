#include "testlib/test.h"

void register_cpp_component_tests(TestRegistry *r);
void register_frontend_component_tests(TestRegistry *r);
void register_codegen_component_tests(TestRegistry *r);

static void register_all(TestRegistry *r)
{
    register_cpp_component_tests(r);
    register_frontend_component_tests(r);
    register_codegen_component_tests(r);
}

int main(int argc, char **argv)
{
    return test_run_all(argc, argv, "component tests", register_all);
}
