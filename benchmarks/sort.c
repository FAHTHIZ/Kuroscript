#include <stdio.h>
#include <stdlib.h>
static int cmp(const void* a, const void* b) { long x = *(const long*)a, y = *(const long*)b; return (x > y) - (x < y); }
int main(void) {
    long seed = 42, n = 1000000;
    long* xs = malloc(sizeof(long) * (size_t)n);
    for (long i = 0; i < n; i++) { seed = (seed * 1103515245 + 12345) % 2147483648L; xs[i] = seed; }
    qsort(xs, (size_t)n, sizeof(long), cmp);
    printf("%ld %ld %ld\n", xs[0], xs[500000], xs[999999]);
    free(xs);
    return 0;
}
