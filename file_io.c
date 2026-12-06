#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <string.h>
#include <time.h>
#include <sys/mman.h>
#include <sys/sendfile.h>
#include <errno.h>

#define BUFFER_SIZE 65536
#define TRIALS 10
#define MB (1024UL * 1024UL)

const char *source = "testfiles/input.bin";
const char *destination = "testfiles/output.bin";

void fail(const char *message)
{
    perror(message);
    exit(EXIT_FAILURE);
}

double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

void write_all(int fd, const char *buf, size_t n)
{
    while (n > 0) {
        ssize_t written = write(fd, buf, n);

        if (written < 0 && errno == EINTR)
            continue;

        if (written <= 0)
            fail("write");

        buf += written;
        n -= written;
    }
}

void create_file(size_t size)
{
    int fd = open(source,
        O_WRONLY | O_CREAT | O_TRUNC, 0644);

    if (fd < 0)
        fail("create file");

    char buffer[BUFFER_SIZE];
    memset(buffer, 'A', sizeof(buffer));

    while (size > 0) {
        size_t chunk = size < sizeof(buffer)
            ? size : sizeof(buffer);

        write_all(fd, buffer, chunk);
        size -= chunk;
    }

    if (fsync(fd) < 0)
        fail("fsync");

    close(fd);
}

void unbuffered_io(void)
{
    int in = open(source, O_RDONLY);
    int out = open(destination,
        O_WRONLY | O_CREAT | O_TRUNC, 0644);

    if (in < 0 || out < 0)
        fail("open");

    char buffer[BUFFER_SIZE];
    ssize_t n;

    while ((n = read(in, buffer,
                     sizeof(buffer))) > 0)
        write_all(out, buffer, n);

    if (n < 0)
        fail("read");

    close(in);
    if (close(out) < 0)
        fail("close");
}

void buffered_io(void)
{
    FILE *in = fopen(source, "rb");
    FILE *out = fopen(destination, "wb");

    if (!in || !out)
        fail("fopen");

    char buffer[BUFFER_SIZE];
    size_t n;

    while ((n = fread(buffer, 1,
                      sizeof(buffer), in)) > 0) {
        if (fwrite(buffer, 1, n, out) != n)
            fail("fwrite");
    }

    if (ferror(in))
        fail("fread");

    fclose(in);
    if (fclose(out) != 0)
        fail("fclose");
}

void mapped_io(size_t size)
{
    int in = open(source, O_RDONLY);
    int out = open(destination,
        O_RDWR | O_CREAT | O_TRUNC, 0644);

    if (in < 0 || out < 0)
        fail("open");

    if (ftruncate(out, size) < 0)
        fail("ftruncate");

    void *src = mmap(NULL, size, PROT_READ,
                     MAP_PRIVATE, in, 0);

    void *dst = mmap(NULL, size,
                     PROT_READ | PROT_WRITE,
                     MAP_SHARED, out, 0);

    if (src == MAP_FAILED || dst == MAP_FAILED)
        fail("mmap");

    memcpy(dst, src, size);

    munmap(src, size);
    munmap(dst, size);

    close(in);
    if (close(out) < 0)
        fail("close");
}

void zero_copy_io(size_t size)
{
    int in = open(source, O_RDONLY);
    int out = open(destination,
        O_WRONLY | O_CREAT | O_TRUNC, 0644);

    if (in < 0 || out < 0)
        fail("open");

    off_t offset = 0;

    while ((size_t)offset < size) {
        ssize_t n = sendfile(out, in, &offset,
                            size - offset);

        if (n < 0 && errno == EINTR)
            continue;

        if (n <= 0)
            fail("sendfile");
    }

    close(in);
    if (close(out) < 0)
        fail("close");
}

void run_method(int method, size_t size)
{
    switch (method) {
        case 0: unbuffered_io(); break;
        case 1: buffered_io(); break;
        case 2: mapped_io(size); break;
        case 3: zero_copy_io(size); break;
    }
}

int main(void)
{
    int sizes[] = {1, 10, 50, 100};

    const char *methods[] = {
        "read_write",
        "fread_fwrite",
        "mmap",
        "sendfile"
    };

    FILE *csv = fopen(
        "results/file_io_results.csv", "w");

    if (!csv)
        fail("results file");

    fprintf(csv,
        "method,size_mib,trial,time_ms\n");

    printf("FILE I/O PERFORMANCE BENCHMARK\n");
    printf("10 trials per method and file size\n\n");

    for (int s = 0; s < 4; s++) {
        size_t size = sizes[s] * MB;

        create_file(size);

        printf("Testing %d MiB file...\n", sizes[s]);

        for (int m = 0; m < 4; m++)
            run_method(m, size);

        for (int t = 0; t < TRIALS; t++) {
            for (int k = 0; k < 4; k++) {
                int m = (k + t) % 4;

                double start = now();
                run_method(m, size);
                double elapsed =
                    (now() - start) * 1000;

                fprintf(csv, "%s,%d,%d,%.6f\n",
                    methods[m], sizes[s],
                    t + 1, elapsed);

                printf("%-14s %3d MiB "
                       "Trial %2d: %.4f ms\n",
                    methods[m], sizes[s],
                    t + 1, elapsed);
            }
        }

        fflush(csv);
    }

    fclose(csv);

    printf("\nBenchmark completed successfully.\n");
    printf("Results saved to:\n");
    printf("results/file_io_results.csv\n");

    return 0;
}
