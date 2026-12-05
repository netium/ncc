/* Objects with static storage duration, initialisers and strings. */
int g_int = 42;
int g_tentative;
static int g_static = 7;
const char *g_string = "ncc";
char g_array[6] = "abc";
int g_table[5] = { 1, 2, 3 };
int g_matrix[2][3] = { { 1, 2, 3 }, { 4, 5, 6 } };
int g_designated[6] = { [5] = 9, [1] = 4 };
double g_pi = 3.25;
struct Rec {
    int key;
    const char *name;
};
struct Rec g_rec = { 3, "three" };
struct Rec g_recs[2] = { { 1, "one" }, { 2, "two" } };
const int g_const = 5;
int *g_pointer = &g_int;
static const char g_message[] = "message";

int next_id(void)
{
    static int id = 100;
    return id++;
}

int main(void)
{
    int failures = 0;
    if (g_int != 42 || g_tentative != 0 || g_static != 7)
        failures++;
    if (g_array[0] != 'a' || g_array[3] != 0)
        failures++;
    if (g_table[0] != 1 || g_table[2] != 3 || g_table[4] != 0)
        failures++;
    if (g_matrix[0][2] != 3 || g_matrix[1][0] != 4)
        failures++;
    if (g_designated[1] != 4 || g_designated[5] != 9 || g_designated[0] != 0)
        failures++;
    if (g_pi != 3.25)
        failures++;
    if (g_rec.key != 3 || g_rec.name[0] != 't')
        failures++;
    if (g_recs[1].key != 2 || g_recs[1].name[1] != 'w')
        failures++;
    if (g_const != 5 || *g_pointer != 42)
        failures++;
    if (g_message[0] != 'm' || g_message[7] != 0)
        failures++;
    if (g_string[0] != 'n' || g_string[2] != 'c')
        failures++;
    if (next_id() != 100 || next_id() != 101 || next_id() != 102)
        failures++;
    return failures;
}
