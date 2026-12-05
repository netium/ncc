#include "testlib/test.h"

void register_system_tests(TestRegistry *r);

static void register_all(TestRegistry *r)
{
    register_system_tests(r);
}

int main(int argc, char **argv)
{
    return test_run_all(argc, argv, "system tests", register_all);
}
