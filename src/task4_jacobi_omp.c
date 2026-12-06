#include <errno.h>
#include <limits.h>
#include <math.h>
#include <omp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* 実行時の引数と配列の確保 */
static int read_options(int argc, char **argv, int *n, int *check)
{
    if (argc < 2 || argc > 3 || (argc == 3 && strcmp(argv[2], "--check") != 0)) {
        return 0;
    }

    char *end;
    errno = 0;
    long value = strtol(argv[1], &end, 10);
    if (errno != 0 || end == argv[1] || *end != '\0' || value < 1 || value > INT_MAX) {
        return 0;
    }

    *n = (int)value;
    *check = argc == 3;
    return 1;
}

static double *allocate_matrix(int rows, int n)
{
    if ((size_t)rows > SIZE_MAX / sizeof(double) / (size_t)n) {
        return NULL;
    }
    return malloc((size_t)rows * n * sizeof(double));
}

/* 連立方程式の生成、1成分の更新、停止条件 */
enum { JACOBI_MAX_ITERATIONS = 1000 };
static const double jacobi_tolerance = 1e-12;

static double fill_row(double *row, int i, int n)
{
    double b = 0.0;
    for (int j = 0; j < n; j++) {
        int pattern = (5 * (i % 17) + 3 * (j % 17)) % 17 - 8;
        row[j] = i == j ? 24.0 : (double)pattern / n;
        double exact = (j % 13 - 6) / 4.0;
        b += row[j] * exact;
    }
    return b;
}

static void fill_system(double *a, double *b, int first_row, int rows, int n)
{
    for (int i = 0; i < rows; i++) {
        b[i] = fill_row(a + (size_t)i * n, first_row + i, n);
    }
}

static double jacobi_update(const double *row, double b, const double *previous, int i, int n)
{
    double sum = 0.0;
    for (int j = 0; j < n; j++) {
        if (j != i) {
            sum += row[j] * previous[j];
        }
    }
    return (b - sum) / row[i];
}

static int report_jacobi(int n, int processes, double elapsed, int iterations, double max_update)
{
    printf("N=%d P=%d seconds=%.9f iterations=%d max_update=%.3e\n",
           n, processes, elapsed, iterations, max_update);
    if (max_update <= jacobi_tolerance) {
        return EXIT_SUCCESS;
    }

    fprintf(stderr, "Jacobi did not converge within %d iterations\n", iterations);
    return EXIT_FAILURE;
}

/* 逐次計算との比較と残差の確認 */
static int check_jacobi(const double *solution, int n, int iterations)
{
    double *row = allocate_matrix(1, n);
    double *previous = calloc((size_t)n, sizeof(double));
    double *next = allocate_matrix(1, n);
    if (!row || !previous || !next) {
        fprintf(stderr, "Could not allocate reference row and vectors for N=%d\n", n);
        free(row);
        free(previous);
        free(next);
        return EXIT_FAILURE;
    }

    double max_update = INFINITY;
    int serial_iterations = 0;
    while (serial_iterations < JACOBI_MAX_ITERATIONS && max_update > jacobi_tolerance) {
        max_update = 0.0;
        for (int i = 0; i < n; i++) {
            /* 逐次確認では A 全体を確保せず、各行をその場で生成する。 */
            double b = fill_row(row, i, n);
            next[i] = jacobi_update(row, b, previous, i, n);
            max_update = fmax(max_update, fabs(next[i] - previous[i]));
        }
        double *swap = previous;
        previous = next;
        next = swap;
        serial_iterations++;
    }

    double error = 0.0;
    double residual = 0.0;
    for (int i = 0; i < n; i++) {
        double b = fill_row(row, i, n);
        double ax = 0.0;
        for (int j = 0; j < n; j++) {
            ax += row[j] * solution[j];
        }
        double difference = fabs(solution[i] - previous[i]);
        double row_residual = fabs(ax - b);
        error = fmax(error, isfinite(difference) ? difference : INFINITY);
        residual = fmax(residual, isfinite(row_residual) ? row_residual : INFINITY);
    }
    free(row);
    free(previous);
    free(next);

    const double error_limit = 1e-11;
    const double residual_limit = 1e-10;
    int passed = max_update <= jacobi_tolerance && iterations == serial_iterations &&
                 error <= error_limit && residual <= residual_limit;
    printf("check=%s elements=%d serial_iterations=%d max_abs_error=%.3e error_limit=%.0e "
           "max_abs_residual=%.3e residual_limit=%.0e\n",
           passed ? "PASS" : "FAIL", n, serial_iterations, error, error_limit,
           residual, residual_limit);
    return passed ? EXIT_SUCCESS : EXIT_FAILURE;
}

/* 課題4の実行手順 */
int main(int argc, char **argv)
{
    int n, check;
    if (!read_options(argc, argv, &n, &check)) {
        fprintf(stderr, "Usage: %s N [--check] (N must be a positive integer)\n", argv[0]);
        return EXIT_FAILURE;
    }

    double *a = allocate_matrix(n, n);
    double *b = allocate_matrix(1, n);
    double *previous = calloc((size_t)n, sizeof(double));
    double *next = allocate_matrix(1, n);
    if (!a || !b || !previous || !next) {
        fprintf(stderr, "Could not allocate A, b and solution vectors for N=%d\n", n);
        free(a);
        free(b);
        free(previous);
        free(next);
        return EXIT_FAILURE;
    }
    fill_system(a, b, 0, n, n);

    omp_set_dynamic(0);
    int threads = 0;
    int iterations = 0;
    double max_update = INFINITY;
    double start = omp_get_wtime();
    while (iterations < JACOBI_MAX_ITERATIONS && max_update > jacobi_tolerance) {
        max_update = 0.0;
        #pragma omp parallel for schedule(static) reduction(max:max_update)
        for (int i = 0; i < n; i++) {
            if (i == 0 && iterations == 0) {
                threads = omp_get_num_threads();
            }
            next[i] = jacobi_update(a + (size_t)i * n, b[i], previous, i, n);
            max_update = fmax(max_update, fabs(next[i] - previous[i]));
        }
        /* 全成分の更新と最大値の集約が終わってから次の反復に進む。 */
        double *swap = previous;
        previous = next;
        next = swap;
        iterations++;
    }
    double elapsed = omp_get_wtime() - start;

    int status = report_jacobi(n, threads, elapsed, iterations, max_update);
    if (check && status == EXIT_SUCCESS) {
        status = check_jacobi(previous, n, iterations);
    }
    free(a);
    free(b);
    free(previous);
    free(next);
    return status;
}
