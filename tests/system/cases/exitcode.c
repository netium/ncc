/* A program whose exit status is checked by the runner. */
#include <stdio.h>
#include <stdlib.h>

int main(void)
{
    printf("exiting\n");
    fflush(stdout);
    exit(7);
}
