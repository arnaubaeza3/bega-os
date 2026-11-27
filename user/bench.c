// Mide cuánto cuesta una llamada al sistema (ida y vuelta al kernel).
#include "bega.h"
int main(void) {
    enum { N = 100000 };
    char buf[24];
    u64 t0 = bega_time();
    for (int i = 0; i < N; i++) bega_time();
    u64 t1 = bega_time();
    u64 per10 = (t1 - t0) * 10 / N;
    print("  [bench] llamada al sistema (ida y vuelta): ");
    print(fmt_int(buf + sizeof buf, (i64)(per10 / 10)));
    print("."); print(fmt_int(buf + sizeof buf, (i64)(per10 % 10)));
    print(" ns de media en 100.000 llamadas\n");
    return 0;
}
