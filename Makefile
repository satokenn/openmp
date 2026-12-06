CC = gcc
MPICC = mpicc
CFLAGS = -O2 -Wall -Wextra -std=c11
OMPFLAGS = -fopenmp
BUILD_DIR = build

.PHONY: all
all: $(BUILD_DIR)/task1_matmul_omp $(BUILD_DIR)/task2_matmul_mpi $(BUILD_DIR)/task3_matmul_mpi_ring \
     $(BUILD_DIR)/task4_jacobi_omp $(BUILD_DIR)/task5_jacobi_mpi

$(BUILD_DIR):
	mkdir -p "$@"

$(BUILD_DIR)/task1_matmul_omp: src/task1_matmul_omp.c | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(OMPFLAGS) $(LDFLAGS) $< -o "$@" -lm $(LDLIBS)

$(BUILD_DIR)/task2_matmul_mpi: src/task2_matmul_mpi.c | $(BUILD_DIR)
	$(MPICC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) $< -o "$@" -lm $(LDLIBS)

$(BUILD_DIR)/task3_matmul_mpi_ring: src/task3_matmul_mpi_ring.c | $(BUILD_DIR)
	$(MPICC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) $< -o "$@" -lm $(LDLIBS)

$(BUILD_DIR)/task4_jacobi_omp: src/task4_jacobi_omp.c | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(OMPFLAGS) $(LDFLAGS) $< -o "$@" -lm $(LDLIBS)

$(BUILD_DIR)/task5_jacobi_mpi: src/task5_jacobi_mpi.c | $(BUILD_DIR)
	$(MPICC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) $< -o "$@" -lm $(LDLIBS)
