// Un programa SIN ningún handle. Intenta escribir en pantalla... y no
// puede: para él la consola no existe. Ni siquiera puede quejarse.
#include "bega.h"
int main(void) {
    return (int)print("Si lees esto, el modelo de permisos ha fallado\n");
}
