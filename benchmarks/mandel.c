#include <stdio.h>
int main(void) {
    long inside = 0;
    for (int py = 0; py < 400; py++) for (int px = 0; px < 400; px++) {
        double cx = px / 200.0 - 1.5, cy = py / 200.0 - 1.0, x = 0, y = 0;
        int i = 0;
        while (i < 100 && x * x + y * y <= 4.0) { double t = x * x - y * y + cx; y = 2 * x * y + cy; x = t; i++; }
        if (i == 100) inside++;
    }
    printf("%ld\n", inside);
    return 0;
}
