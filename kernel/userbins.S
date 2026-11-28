// Bega OS — programas de usuario incluidos dentro de la imagen del kernel.
// (Hasta que Bega tenga disco, los programas viajan dentro del kernel.)
#define S(x) #x
#define XS(x) S(x)
#define BIN(name) \
    .global user_##name##_start; .global user_##name##_end; \
    .balign 16; user_##name##_start: .incbin XS(UDIR/name.elf); user_##name##_end:

.section .rodata
BIN(hola)
BIN(mudo)
BIN(intruso)
BIN(bench)
BIN(fpu)
BIN(privilegiado)
BIN(eco)
BIN(cliente)
BIN(teclas)
BIN(ui)
