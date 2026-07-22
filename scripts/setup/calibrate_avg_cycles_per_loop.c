#define _GNU_SOURCE

/*
 * Calibrate the loop body used by Utils::delay_cycles().
 *
 * This intentionally uses the same AArch64 8x ADD + 8x SUB sequence as
 * benchmark/src/core/Utils.cpp. The printed value is suitable for
 * benchmark/config/hardware.yaml -> avg_cycles_per_loop.
 */

#include <errno.h>
#include <getopt.h>
#include <linux/perf_event.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#if !defined(__aarch64__)
#error "This calibration program measures the AArch64 delay_cycles() loop. Run it on an AArch64 target."
#endif

enum measurement_method { PERF_EVENT, TIME_BASED };
static int perf_fd = -1;
static volatile uint64_t sink;

static inline uint64_t monotonic_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

/* Must stay in sync with Utils::standard_code() for __aarch64__. */
static inline uint64_t standard_code_arm(uint64_t acc) {
    __asm__ volatile(
        "add %0, %0, #1\n\t" "add %0, %0, #1\n\t"
        "add %0, %0, #1\n\t" "add %0, %0, #1\n\t"
        "add %0, %0, #1\n\t" "add %0, %0, #1\n\t"
        "add %0, %0, #1\n\t" "add %0, %0, #1\n\t"
        "sub %0, %0, #1\n\t" "sub %0, %0, #1\n\t"
        "sub %0, %0, #1\n\t" "sub %0, %0, #1\n\t"
        "sub %0, %0, #1\n\t" "sub %0, %0, #1\n\t"
        "sub %0, %0, #1\n\t" "sub %0, %0, #1\n\t"
        : "+r"(acc) : :);
    return acc;
}

static inline void barriers(void) {
    __asm__ volatile("dsb sy" ::: "memory");
    __asm__ volatile("isb" ::: "memory");
}

static int open_perf_counter(void) {
    struct perf_event_attr attr;
    memset(&attr, 0, sizeof(attr));
    attr.type = PERF_TYPE_HARDWARE;
    attr.size = sizeof(attr);
    attr.config = PERF_COUNT_HW_CPU_CYCLES;
    attr.disabled = 1;
    attr.exclude_kernel = 1;
    attr.exclude_hv = 1;
    return (int)syscall(__NR_perf_event_open, &attr, 0, -1, -1, 0);
}

static uint64_t read_perf_counter(void) {
    uint64_t cycles = 0;
    return read(perf_fd, &cycles, sizeof(cycles)) == (ssize_t)sizeof(cycles) ? cycles : 0;
}

static int bind_to_core(int core) {
    cpu_set_t cpuset;
    CPU_ZERO(&cpuset);
    CPU_SET(core, &cpuset);
    return sched_setaffinity(0, sizeof(cpuset), &cpuset);
}

static int compare_doubles(const void *lhs, const void *rhs) {
    const double a = *(const double *)lhs;
    const double b = *(const double *)rhs;
    return (a > b) - (a < b);
}

static void usage(const char *program) {
    fprintf(stderr,
            "Usage: %s --core N [--loops N] [--samples N] [--trim N] [--cpu-freq-ghz F]\n"
            "  --core N           Pin calibration to logical CPU N (required)\n"
            "  --loops N          Loop iterations per sample (default: 100000000)\n"
            "  --samples N        Number of samples (default: 14)\n"
            "  --trim N           Discard N low and N high samples (default: 2)\n"
            "  --cpu-freq-ghz F   Needed only if perf_event_open is unavailable\n", program);
}

int main(int argc, char **argv) {
    int core = -1, samples = 14, trim = 2;
    uint64_t loops = 100000000ULL;
    double cpu_freq_ghz = 0.0;
    static const struct option options[] = {
        {"core", required_argument, NULL, 'c'}, {"loops", required_argument, NULL, 'l'},
        {"samples", required_argument, NULL, 's'}, {"trim", required_argument, NULL, 't'},
        {"cpu-freq-ghz", required_argument, NULL, 'f'}, {"help", no_argument, NULL, 'h'},
        {NULL, 0, NULL, 0},
    };

    int option;
    while ((option = getopt_long(argc, argv, "c:l:s:t:f:h", options, NULL)) != -1) {
        switch (option) {
        case 'c': core = (int)strtol(optarg, NULL, 10); break;
        case 'l': loops = strtoull(optarg, NULL, 10); break;
        case 's': samples = (int)strtol(optarg, NULL, 10); break;
        case 't': trim = (int)strtol(optarg, NULL, 10); break;
        case 'f': cpu_freq_ghz = strtod(optarg, NULL); break;
        case 'h': usage(argv[0]); return EXIT_SUCCESS;
        default: usage(argv[0]); return EXIT_FAILURE;
        }
    }
    if (core < 0 || loops == 0 || samples < 3 || trim < 0 || samples <= trim * 2) {
        usage(argv[0]);
        return EXIT_FAILURE;
    }
    if (cpu_freq_ghz <= 0.0) {
        const char *value = getenv("CPU_FREQ_GHZ");
        if (value != NULL) cpu_freq_ghz = strtod(value, NULL);
    }
    if (bind_to_core(core) != 0) {
        perror("sched_setaffinity");
        return EXIT_FAILURE;
    }

    perf_fd = open_perf_counter();
    const enum measurement_method method = perf_fd >= 0 ? PERF_EVENT : TIME_BASED;
    if (method == TIME_BASED && cpu_freq_ghz <= 0.0) {
        fprintf(stderr, "perf_event_open failed (%s); supply --cpu-freq-ghz or CPU_FREQ_GHZ\n", strerror(errno));
        return EXIT_FAILURE;
    }
    printf("[calibrate] core=%d loops=%llu samples=%d trim=%d\n", core,
           (unsigned long long)loops, samples, trim);
    printf(method == PERF_EVENT
               ? "[calibrate] method=perf_event_open (hardware CPU-cycle counter)\n"
               : "[calibrate] method=CLOCK_MONOTONIC fallback at %.6f GHz\n", cpu_freq_ghz);

    double *results = calloc((size_t)samples, sizeof(*results));
    if (results == NULL) { perror("calloc"); return EXIT_FAILURE; }
    for (int sample = 0; sample < samples; sample++) {
        uint64_t acc = 1;
        barriers();
        uint64_t start;
        if (method == PERF_EVENT) {
            if (ioctl(perf_fd, PERF_EVENT_IOC_RESET, 0) != 0 || ioctl(perf_fd, PERF_EVENT_IOC_ENABLE, 0) != 0) {
                perror("perf counter setup"); free(results); close(perf_fd); return EXIT_FAILURE;
            }
            start = read_perf_counter();
        } else {
            start = monotonic_ns();
        }
        for (uint64_t i = 0; i < loops; i++) acc = standard_code_arm(acc);
        sink = acc;
        const uint64_t end = method == PERF_EVENT ? read_perf_counter() : monotonic_ns();
        if (method == PERF_EVENT) ioctl(perf_fd, PERF_EVENT_IOC_DISABLE, 0);
        barriers();
        if (end <= start) {
            fprintf(stderr, "Invalid measurement %d\n", sample + 1);
            free(results); if (perf_fd >= 0) close(perf_fd); return EXIT_FAILURE;
        }
        const double elapsed = (double)(end - start);
        results[sample] = (method == PERF_EVENT ? elapsed : elapsed * cpu_freq_ghz) / (double)loops;
        printf("[calibrate] sample %2d: %.6f cycles/loop\n", sample + 1, results[sample]);
    }
    qsort(results, (size_t)samples, sizeof(*results), compare_doubles);
    double sum = 0.0;
    for (int i = trim; i < samples - trim; i++) sum += results[i];
    const double average = sum / (double)(samples - 2 * trim);
    printf("[calibrate] result: %.6f cycles/loop (trimmed mean; %d samples retained)\n",
           average, samples - 2 * trim);
    printf("[calibrate] hardware.yaml: avg_cycles_per_loop: %.6f\n", average);
    free(results);
    if (perf_fd >= 0) close(perf_fd);
    return EXIT_SUCCESS;
}
