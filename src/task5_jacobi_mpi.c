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

static void exchange_solution(double *previous, const double *next, int rows,
                              int rank, int processes, MPI_Request *receives,
                              MPI_Request *sends)
{
    memcpy(previous + (size_t)rank * rows, next, (size_t)rows * sizeof(double));
    for (int peer = 0; peer < processes; peer++) {
        if (peer != rank) {
            MPI_Irecv(previous + (size_t)peer * rows, rows, MPI_DOUBLE, peer, 0,
                      MPI_COMM_WORLD, &receives[peer]);
            MPI_Isend(next, rows, MPI_DOUBLE, peer, 0, MPI_COMM_WORLD, &sends[peer]);
        }
    }
    /* 受信した成分の参照と次の送信バッファの書き換えは、通信完了後に行う。 */
    for (int peer = 0; peer < processes; peer++) {
        if (peer != rank) {
            MPI_Wait(&receives[peer], MPI_STATUS_IGNORE);
            MPI_Wait(&sends[peer], MPI_STATUS_IGNORE);
        }
    }
}

/* 課題5の実行手順 */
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

    int rows = n / processes;
    int first_row = rank * rows;
    double *a = allocate_mpi_matrix(rows, n, rank, "A");
    double *b = allocate_mpi_matrix(1, rows, rank, "b");
    double *previous = allocate_mpi_matrix(1, n, rank, "previous solution");
    double *next = allocate_mpi_matrix(1, rows, rank, "local update");
    MPI_Request *receives = calloc((size_t)processes, sizeof(*receives));
    MPI_Request *sends = calloc((size_t)processes, sizeof(*sends));
    if (!receives || !sends) {
        fprintf(stderr, "Rank %d: could not allocate MPI requests for P=%d\n", rank, processes);
        MPI_Abort(MPI_COMM_WORLD, EXIT_FAILURE);
        return EXIT_FAILURE;
    }
    fill_system(a, b, first_row, rows, n);
    for (int i = 0; i < n; i++) {
        previous[i] = 0.0;
    }

    int iterations = 0;
    double max_update;
    MPI_Barrier(MPI_COMM_WORLD);
    double start = MPI_Wtime();
    for (;;) {
        double local_update = 0.0;
        for (int i = 0; i < rows; i++) {
            int row = first_row + i;
            next[i] = jacobi_update(a + (size_t)i * n, b[i], previous, row, n);
            local_update = fmax(local_update, fabs(next[i] - previous[row]));
        }
        MPI_Allreduce(&local_update, &max_update, 1, MPI_DOUBLE, MPI_MAX, MPI_COMM_WORLD);
        iterations++;
        if (max_update <= jacobi_tolerance || iterations == JACOBI_MAX_ITERATIONS) {
            break;
        }
        exchange_solution(previous, next, rows, rank, processes, receives, sends);
    }
    double elapsed = MPI_Wtime() - start;

    double max_elapsed;
    MPI_Reduce(&elapsed, &max_elapsed, 1, MPI_DOUBLE, MPI_MAX, 0, MPI_COMM_WORLD);
    int converged = max_update <= jacobi_tolerance;
    int status = converged ? EXIT_SUCCESS : EXIT_FAILURE;
    if (rank == 0) {
        status = report_jacobi(n, processes, max_elapsed, iterations, max_update);
    }
    if (check && converged) {
        /* 最後の更新はランク0の逐次確認用に、計測を終えてから集める。 */
        MPI_Gather(next, rows, MPI_DOUBLE, previous, rows, MPI_DOUBLE, 0, MPI_COMM_WORLD);
        if (rank == 0) {
            status = check_jacobi(previous, n, iterations);
        }
        MPI_Bcast(&status, 1, MPI_INT, 0, MPI_COMM_WORLD);
    }
    free(a);
    free(b);
    free(previous);
    free(next);
    free(receives);
    free(sends);
    MPI_Finalize();
    return status;
}
