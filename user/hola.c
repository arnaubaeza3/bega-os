// Un programa normal: escribe por la consola (tiene permiso) y duerme.
#include "bega.h"
int main(void) {
    char buf[24];
    for (int i = 1; i <= 3; i++) {
        print("  [hola] Hola desde MODO USUARIO, aislado del kernel. Vuelta ");
        print(fmt_int(buf + sizeof buf, i));
        print("\n");
        bega_sleep(300);
    }
    return 0;
}
