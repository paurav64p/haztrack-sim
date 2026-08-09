#include "app.h"
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv) {
    long steps = (argc > 1) ? atol(argv[1]) : -1;   /* -1 = run forever */
    setvbuf(stdout, NULL, _IOLBF, 0);
    app_init();
    for (long i = 0; steps < 0 || i < steps; i++) app_step();
    return 0;
}