/*
 * LEGACY test program for the abandoned libphase_hook_main.so prototype.
 *
 * Usage:
 *   gcc -o test_main_hook test_main_hook.c
 *   TASK_NAME=detection LD_PRELOAD=./libphase_hook_main.so ./test_main_hook
 */

#include <stdio.h>
#include <time.h>
#include <unistd.h>

int main(int argc, char **argv) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);

    printf("================================\n");
    printf("Main function started!\n");
    printf("Current time: %ld.%09ld\n", ts.tv_sec, ts.tv_nsec);
    printf("Args: %d\n", argc);
    for (int i = 0; i < argc; i++) {
        printf("  argv[%d]: %s\n", i, argv[i]);
    }
    printf("================================\n");

    printf("Doing some work...\n");
    sleep(1);

    printf("Test complete!\n");
    return 0;
}
