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

/* 入力行列の生成と行列積 */
static void fill_a(double *a, int first_row, int rows, int n)
{
    for (int i = 0; i < rows; i++) {
        int row = (first_row + i) % 101;
        for (int k = 0; k < n; k++) {
            int inner = k % 101;
            a[(size_t)i * n + k] = ((17 * row + 13 * inner + row * inner) % 101 - 50) / 19.0;
        }
    }
}

static void fill_bt(double *bt, int first_col, int cols, int n)
{
    for (int j = 0; j < cols; j++) {
        int col = (first_col + j) % 103;
        for (int k = 0; k < n; k++) {
            int inner = k % 103;
            /* BT の行 j は、元の B の列 first_col + j に対応する。 */
            bt[(size_t)j * n + k] = ((11 * col + 7 * inner + col * inner) % 103 - 51) / 23.0;
        }
    }
}

static void multiply_row(const double *a_row, const double *bt, double *c_row,
                  int cols, int n)
{
    for (int j = 0; j < cols; j++) {
        const double *bt_row = bt + (size_t)j * n;
        double sum = 0.0;
        for (int k = 0; k < n; k++) {
            sum += a_row[k] * bt_row[k];
        }
        c_row[j] = sum;
    }
}

/* 逐次計算との比較 */
static double compare_block(const double *a, const double *bt, const double *c,
                     int rows, int first_col, int cols, int n)
{
    double max_error = 0.0;
    for (int i = 0; i < rows; i++) {
        for (int j = 0; j < cols; j++) {
            /* 逐次版は逆順に加算し、内積計算を独立に確認する。 */
            double expected = 0.0;
            for (int k = n - 1; k >= 0; k--) {
                expected += a[(size_t)i * n + k] * bt[(size_t)j * n + k];
            }
            double actual = c[(size_t)i * n + first_col + j];
            double error = fabs(actual - expected) / fmax(1.0, fabs(expected));
            if (!isfinite(error)) {
                error = INFINITY;
            }
            max_error = fmax(max_error, error);
        }
    }
    return max_error;
}

static int report_check(int n, double max_error)
{
    const double tolerance = 1e-12;
    int passed = max_error <= tolerance;
    printf("check=%s elements=%zu max_scaled_error=%.3e tolerance=%.0e\n",
           passed ? "PASS" : "FAIL", (size_t)n * n, max_error, tolerance);
    return passed ? EXIT_SUCCESS : EXIT_FAILURE;
}

/* 課題1の実行手順 */
int main(int argc, char **argv)
{
    int n, check;
    if (!read_options(argc, argv, &n, &check)) {
        fprintf(stderr, "Usage: %s N [--check] (N must be a positive integer)\n", argv[0]);
        return EXIT_FAILURE;
    }

    double *a = allocate_matrix(n, n);
    double *bt = allocate_matrix(n, n);
    double *c = allocate_matrix(n, n);
    if (!a || !bt || !c) {
        fprintf(stderr, "Could not allocate A, BT and C for N=%d\n", n);
        free(a);
        free(bt);
        free(c);
        return EXIT_FAILURE;
    }
    fill_a(a, 0, n, n);
    fill_bt(bt, 0, n, n);

    omp_set_dynamic(0);
    int threads = 0;
    double start = omp_get_wtime();
    /* 各スレッドは A と BT を読み、担当する C の行だけに書き込む。 */
    #pragma omp parallel for schedule(static)
    for (int i = 0; i < n; i++) {
        if (i == 0) {
            threads = omp_get_num_threads();
        }
        multiply_row(a + (size_t)i * n, bt, c + (size_t)i * n, n, n);
    }
    double elapsed = omp_get_wtime() - start;

    printf("N=%d P=%d seconds=%.9f\n", n, threads, elapsed);
    int result = EXIT_SUCCESS;
    if (check) {
        result = report_check(n, compare_block(a, bt, c, n, 0, n, n));
    }
    free(a);
    free(bt);
    free(c);
    return result;
}
