#include <errno.h>
#include <limits.h>
#include <math.h>
#include <mpi.h>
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

/* MPI の実行準備と入出力 */
static int read_mpi_options(int argc, char **argv, int rank, int processes, int *n, int *check)
{
    if (!read_options(argc, argv, n, check) || *n % processes != 0) {
        if (rank == 0) {
            fprintf(stderr, "Usage: %s N [--check] (N must be positive and divisible by P=%d)\n",
                    argv[0], processes);
        }
        return 0;
    }
    return 1;
}

static double *allocate_mpi_matrix(int rows, int n, int rank, const char *name)
{
    double *matrix = allocate_matrix(rows, n);
    if (matrix == NULL) {
        fprintf(stderr, "Rank %d: could not allocate %s (%d x %d)\n", rank, name, rows, n);
        MPI_Abort(MPI_COMM_WORLD, EXIT_FAILURE);
        exit(EXIT_FAILURE);
    }
    return matrix;
}

static int report_mpi_result(int n, int rank, int processes, double elapsed,
                      int check, double local_error)
{
    double max_elapsed, max_error;
    MPI_Reduce(&elapsed, &max_elapsed, 1, MPI_DOUBLE, MPI_MAX, 0, MPI_COMM_WORLD);
    if (check) {
        MPI_Reduce(&local_error, &max_error, 1, MPI_DOUBLE, MPI_MAX, 0, MPI_COMM_WORLD);
    }
    if (rank == 0) {
        printf("N=%d P=%d seconds=%.9f\n", n, processes, max_elapsed);
        if (check) {
            return report_check(n, max_error);
        }
    }
    return EXIT_SUCCESS;
}

static void distribute_input(double *a, double *bt, int n, int rows,
                             int rank, int processes)
{
    const int a_tag = 0;
    const int bt_tag = 1;
    MPI_Request a_request, bt_request;

    if (rank == 0) {
        fill_a(a, 0, rows, n);
        fill_bt(bt, 0, n, n);
        if (processes == 1) {
            return;
        }
        double *send_a = allocate_mpi_matrix(rows, n, rank, "A send buffer");
        for (int peer = 1; peer < processes; peer++) {
            fill_a(send_a, peer * rows, rows, n);
            MPI_Isend(send_a, rows * n, MPI_DOUBLE, peer, a_tag, MPI_COMM_WORLD, &a_request);
            MPI_Isend(bt, n * n, MPI_DOUBLE, peer, bt_tag, MPI_COMM_WORLD, &bt_request);
            /* 次のランク用に送信バッファを書き換える前に通信を完了する。 */
            MPI_Wait(&a_request, MPI_STATUS_IGNORE);
            MPI_Wait(&bt_request, MPI_STATUS_IGNORE);
        }
        free(send_a);
    } else {
        MPI_Irecv(a, rows * n, MPI_DOUBLE, 0, a_tag, MPI_COMM_WORLD, &a_request);
        MPI_Irecv(bt, n * n, MPI_DOUBLE, 0, bt_tag, MPI_COMM_WORLD, &bt_request);
        MPI_Wait(&a_request, MPI_STATUS_IGNORE);
        MPI_Wait(&bt_request, MPI_STATUS_IGNORE);
    }
}

/* 課題2の実行手順 */
int main(int argc, char **argv)
{
    int rank, processes, n, check;
    MPI_Init(&argc, &argv);
    MPI_Comm_rank(MPI_COMM_WORLD, &rank);
    MPI_Comm_size(MPI_COMM_WORLD, &processes);

    if (!read_mpi_options(argc, argv, rank, processes, &n, &check)) {
        MPI_Finalize();
        return EXIT_FAILURE;
    }
    if (processes > 1 && n > INT_MAX / n) {
        if (rank == 0) {
            fprintf(stderr, "BT for N=%d exceeds the MPI message count limit\n", n);
        }
        MPI_Finalize();
        return EXIT_FAILURE;
    }

    int rows = n / processes;
    double *a = allocate_mpi_matrix(rows, n, rank, "A");
    double *bt = allocate_mpi_matrix(n, n, rank, "BT");
    double *c = allocate_mpi_matrix(rows, n, rank, "C");
    distribute_input(a, bt, n, rows, rank, processes);

    MPI_Barrier(MPI_COMM_WORLD);
    double start = MPI_Wtime();
    for (int i = 0; i < rows; i++) {
        multiply_row(a + (size_t)i * n, bt, c + (size_t)i * n, n, n);
    }
    double elapsed = MPI_Wtime() - start;

    double error = 0.0;
    if (check) {
        /* 受信した入力とは独立に、ランクが担当すべき入力を再生成する。 */
        fill_a(a, rank * rows, rows, n);
        fill_bt(bt, 0, n, n);
        error = compare_block(a, bt, c, rows, 0, n, n);
    }
    int result = report_mpi_result(n, rank, processes, elapsed, check, error);
    free(a);
    free(bt);
    free(c);
    MPI_Finalize();
    return result;
}
