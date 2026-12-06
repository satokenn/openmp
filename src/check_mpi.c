#include <mpi.h>
#include <stdio.h>

int main(int argc, char **argv)
{
    int rank, processes, hostname_length, sum;
    char hostname[MPI_MAX_PROCESSOR_NAME];

    MPI_Init(&argc, &argv);
    MPI_Comm_rank(MPI_COMM_WORLD, &rank);
    MPI_Comm_size(MPI_COMM_WORLD, &processes);
    MPI_Get_processor_name(hostname, &hostname_length);

    MPI_Allreduce(&rank, &sum, 1, MPI_INT, MPI_SUM, MPI_COMM_WORLD);
    printf("rank=%d sum=%d %.*s\n", rank, sum, hostname_length, hostname);

    MPI_Finalize();
    return processes == 8 && sum == 28 ? 0 : 1;
}
