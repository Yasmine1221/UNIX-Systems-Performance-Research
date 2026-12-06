#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <spawn.h>
#include <sys/wait.h>
#include <time.h>
#include <errno.h>

#define TRIALS 10
#define REPEATS 50
#define MB (1024UL * 1024UL)

extern char **environ;

char *const args[] = {"/bin/true", NULL};

double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

void run_process(int method)
{
    pid_t pid;
    int status;

    if (method == 0) {
        pid = fork();

        if (pid == 0) {
            execve("/bin/true", args, environ);
            _exit(127);
        }
    }
    else if (method == 1) {
        pid = vfork();

        if (pid == 0) {
            execve("/bin/true", args, environ);
            _exit(127);
        }
    }
    else {
        int rc = posix_spawn(&pid, "/bin/true",
                             NULL, NULL, args, environ);

        if (rc != 0) {
            errno = rc;
            perror("posix_spawn");
            exit(EXIT_FAILURE);
        }
    }

    if (pid < 0) {
        perror("process creation");
        exit(EXIT_FAILURE);
    }

    while (waitpid(pid, &status, 0) < 0) {
        if (errno == EINTR)
            continue;

        perror("waitpid");
        exit(EXIT_FAILURE);
    }

    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        fprintf(stderr, "Child process failed\n");
        exit(EXIT_FAILURE);
    }
}

int main(void)
{
    int sizes[] = {0, 16, 32, 64};

    const char *methods[] = {
        "fork_exec",
        "vfork_exec",
        "posix_spawn"
    };

    FILE *csv = fopen(
        "results/process_results.csv", "w");

    if (!csv) {
        perror("results file");
        return 1;
    }

    fprintf(csv,
        "method,memory_mib,trial,time_ms\n");

    printf("PROCESS CREATION BENCHMARK\n");
    printf("10 trials, 50 processes per trial\n\n");

    for (int s = 0; s < 4; s++) {
        size_t bytes = sizes[s] * MB;
        volatile unsigned char *memory = NULL;

        if (bytes > 0) {
            memory = malloc(bytes);

            if (!memory) {
                perror("malloc");
                return 1;
            }

            for (size_t i = 0; i < bytes; i += 4096)
                memory[i] = 1;
        }

        printf("Parent memory: %d MiB\n", sizes[s]);

        for (int m = 0; m < 3; m++)
            run_process(m);

        for (int t = 0; t < TRIALS; t++) {
            for (int k = 0; k < 3; k++) {
                int m = (k + t) % 3;

                double start = now();

                for (int r = 0; r < REPEATS; r++)
                    run_process(m);

                double elapsed =
                    (now() - start) * 1000 / REPEATS;

                fprintf(csv, "%s,%d,%d,%.6f\n",
                    methods[m], sizes[s],
                    t + 1, elapsed);

                printf("%-14s %2d MiB "
                       "Trial %2d: %.4f ms\n",
                    methods[m], sizes[s],
                    t + 1, elapsed);
            }
        }

        free((void *)memory);
        fflush(csv);
    }

    fclose(csv);

    printf("\nBenchmark completed successfully.\n");
    printf("Results saved to:\n");
    printf("results/process_results.csv\n");

    return 0;
}
