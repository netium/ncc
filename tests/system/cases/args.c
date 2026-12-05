/* Command line arguments and the exit status. */
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv)
{
    printf("argc %d\n", argc);
    for (int i = 0; i < argc; i++)
        printf("arg %d %s\n", i, argv[i]);
    return argc == 3 ? 0 : 1;
}
