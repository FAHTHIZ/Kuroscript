#include <stdio.h>
#include <stdlib.h>
int main(void) {
    long n = 5000000, count = 0;
    char* c = calloc((size_t)n + 1, 1);
    for (long i = 2; i <= n; i++) if (!c[i]) { count++; for (long j = i * i; j <= n; j += i) c[j] = 1; }
    printf("%ld\n", count);
    free(c);
    return 0;
}
