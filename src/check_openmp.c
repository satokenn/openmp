#include <omp.h>
#include <stdio.h>

int main(void)
{
    int threads = 0;
    int sum = 0;

    #pragma omp parallel for reduction(+:sum)
    for (int i = 1; i <= 100; i++) {
        if (i == 1) {
            threads = omp_get_num_threads();
        }
        sum += i;
    }

    printf("threads=%d sum=%d\n", threads, sum);
    return threads == 8 && sum == 5050 ? 0 : 1;
}
