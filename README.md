<p align="center">
  <img src="docs/img/banner.png" alt="Bega OS: un sistema operativo hecho desde cero" width="100%">
</p>

<p align="center">
  <a href="https://github.com/arnaubaeza3/bega-os/releases/latest"><img src="https://img.shields.io/github/v/release/arnaubaeza3/bega-os?label=versi%C3%B3n&color=2a5aa8&style=for-the-badge" alt="Última versión"></a>
  <img src="https://img.shields.io/badge/x86__64%20%C2%B7%20ARM64-0b0b0c?style=for-the-badge" alt="x86_64 y ARM64">
  <img src="https://img.shields.io/badge/escrito%20en-C-555?style=for-the-badge" alt="Escrito en C">
  <img src="https://img.shields.io/badge/hecho%20desde-cero-c2410c?style=for-the-badge" alt="Hecho desde cero">
</p>

<p align="center">
  <b><a href="https://github.com/arnaubaeza3/bega-os/releases/latest">⬇️ Descargar la última versión</a></b> ·
  <a href="#probarlo-ya">Probarlo en 2 minutos</a> ·
  <a href="#capturas">Capturas</a> ·
  <a href="#bega-os-20-de-un-vistazo">Qué trae</a>
</p>

# Bega OS

**Creado por Arnau.**

Sistema operativo propio, escrito desde cero en C. Una sola imagen (`bega.iso`) arranca en:

| Plataforma | Cómo arranca |
|---|---|
| PC x86_64 antiguo (BIOS) | Limine BIOS |
| PC x86_64 moderno (UEFI) | `EFI/BOOT/BOOTX64.EFI` |
| Máquina ARM64 con UEFI (servidores, placas, VMs) | `EFI/BOOT/BOOTAA64.EFI` |
| Cualquier VM: VirtualBox, VMware, QEMU, UTM, Parallels | según su CPU |

No arranca nativo en Macs con Apple Silicon: Apple no documenta su hardware.

---

## Capturas

Todas son de Bega de verdad, arrancado en una máquina virtual.

<table>
<tr>
<td width="50%"><img src="docs/img/escritorio.png" alt="Escritorio con la Terminal y el Monitor"><br><b>Escritorio</b>: ventanas encajadas a media pantalla; la Terminal con tuberías (<code>ls | contar</code>) y el Monitor de cada núcleo.</td>
<td width="50%"><img src="docs/img/navegador.png" alt="Bega Web"><br><b>Bega Web</b>: el navegador propio (HTML, CSS, JavaScript y TLS 1.3 hechos a mano), con modo lectura, índice y resumen.</td>
</tr>
<tr>
<td><img src="docs/img/mei.png" alt="Mei, el asistente"><br><b>Mei</b>: el asistente que funciona sin internet. Hace cuentas y conversiones, da el tiempo y recuerda cosas de ti.</td>
<td><img src="docs/img/buscador.png" alt="Buscador"><br><b>Buscador</b> (Ctrl+Espacio): tus apps recientes, archivos, cuentas y preguntas a Mei.</td>
</tr>
<tr>
<td><img src="docs/img/apps.png" alt="Calculadora y Solitario"><br><b>Apps</b>: Calculadora con historial y Solitario de la Tienda. Arriba, un aviso de Mei con su cuenta atrás.</td>
<td><img src="docs/img/tema-claro.png" alt="Tema claro"><br><b>Tema claro</b>, fondo dinámico que sigue al cielo, Ajustes y Notas.</td>
</tr>
<tr>
<td><img src="docs/img/clic-derecho.png" alt="Menú del clic derecho"><br><b>Clic derecho</b> en una ventana: minimizar, pantalla completa, mitades y cerrar.</td>
<td><img src="docs/img/bloqueo.png" alt="Pantalla de bloqueo"><br><b>Pantalla de bloqueo</b> con los avisos que llegaron mientras no estabas.</td>
</tr>
</table>

---

## Bega OS 2.0 de un vistazo

La **2.0** remata el camino que empezó la 1.0: un sistema que se usa a diario, con un navegador capaz de abrir la web de verdad, un asistente con otra cara, animaciones con física y todo lo que hace falta para no perder nada. Todo sigue hecho a mano, sin código de Linux, Windows ni navegadores de otros.

**Lo nuevo desde la 1.0**
- **Un navegador como los grandes.** Bega Web ejecuta **WebAssembly** (intérprete propio), módulos de JavaScript e import maps, **WebSocket** con TLS, web components con shadow DOM y un **canvas 2D** propio casi idéntico al de Chrome. CSS moderno: `@layer`, `@scope`, `:is()/:where()`, `light-dark()`, grid con áreas y líneas con nombre, `backdrop-filter`. YouTube con controles propios, Notion, Wikipedia, GitHub o el Campus Virtual se ven casi como en Chrome. El motor web va en su propio hilo, así que la pantalla nunca se congela.
- **Mei, con otra cara.** Una esfera de luz que respira y late al pensar, respuestas cortas y grandes, entiende muletillas y números con letra, y si no sabe algo lo busca en la web. Instala apps, cambia el tema o el brillo y hace copias de seguridad.
- **Todo se mueve mejor.** Física de muelle en ventanas, Dock, maximizar y escritorios; pantalla de entrada nueva con fondo de cristal y reloj grande; interfaz a 144 Hz; fundido suave al cambiar de tema.
- **Tienda nueva** con Destacado, Juegos, Herramientas y De serie; las apps de serie se pueden quitar. Juegos y apps nuevas: **Tres en raya** (no pierde nunca) y **Pizarra**.
- **Claro de día, oscuro de noche.** Tema automático por horas; las webs lo siguen (`prefers-color-scheme`).
- **Centro de control nuevo**: red, no molestar, sonido, luz nocturna, **brillo** y volumen; avisos **agrupados** por app.
- **Copias de seguridad**: una al día, hasta 7, con recuperar un archivo suelto o volver a como estaba todo (guardando antes una copia del estado actual).
- **Arranque rápido y sesión que vuelve**: la interfaz arranca hasta 4 veces antes y tus ventanas reaparecen donde las dejaste.
- **Más sólido**: renderizador, motor JavaScript y WebAssembly revisados con AddressSanitizer; prueba de horas de navegación con la memoria estable.
- Al actualizar, Bega te enseña sus **Novedades** (o pídeselas a Mei: «¿qué hay de nuevo?»).

**El sistema por dentro**
- Micronúcleo propio en C para **x86_64 y ARM64**: memoria virtual de 4 niveles, multinúcleo con colas por núcleo y robo de trabajo, sin tick, **hilos** por proceso.
- Todo es un **objeto con permisos** (capabilities): cada app ve solo lo que le dieron; el botón «permisos» de cada ventana lo enseña.
- Drivers propios: teclado y ratón (PS/2, USB xHCI, virtio), disco NVMe, sonido HD Audio, red Intel e1000e.
- **Pila de red propia**: DHCP, DNS, TCP y **TLS 1.3** con criptografía hecha desde cero y comprobación de la cadena de certificados hasta las raíces de Mozilla.
- BegaFS en disco con dos copias que se alternan (si se va la luz a mitad, la otra sigue intacta) y copias de seguridad con suma de comprobación.
- Protecciones: NX, WP, canario de pila, pilas con guarda, heap verificado; si la interfaz se cae, se vuelve a levantar sola sin perder tus archivos.

**Las apps**
Bega Web, Mei, Archivos, Fotos, Notas, Editor, Terminal (con tuberías), Música, Agenda, Reloj, Calculadora, Monitor, Ajustes, Copias y la Tienda (Tres en raya, Pizarra, Serpiente, 2048, Buscaminas, Bloques y Solitario).

**Lo que aún no hace** (para ser honestos)
- No tiene IPv6 ni Wi-Fi; la red es por cable (Intel e1000e) o la de la máquina virtual.
- Los subtítulos de YouTube y algunas fuentes web (woff2) y filtros CSS aún no están.
- Las copias de seguridad van al mismo disco: protegen de borrar algo sin querer, no de que se rompa el disco.
- No arranca nativo en Macs con Apple Silicon (sí en máquina virtual).

---

## Qué es Bega (y qué no es)

Bega **no es Linux ni Windows**, ni una copia de ninguno. No lleva código de ellos y tiene un diseño propio:

| | Linux / Unix | Windows | **Bega** |
|---|---|---|---|
| Idea central | "Todo es un fichero" | Registro + handles | **Todo es un objeto con permisos** |
| API | POSIX (`fork`, `open`...) | Win32 | **Llamadas propias, pocas y claras** |
| Drivers | Dentro del kernel | Dentro del kernel | **Fuera, como programas (micronúcleo)** |
| Seguridad | Usuarios y permisos rwx | ACLs | **Capabilities: si no te dieron el permiso, el objeto no existe para ti** |

Las ideas vienen de sistemas de investigación (seL4, Fuchsia, la familia L4), combinadas a nuestra manera.

## Probarlo ya

**Descarga:** la imagen está en la pestaña **Releases** del repositorio, comprimida como `bega-2.0.iso.xz` (descomprímela con doble clic en Mac, o con 7-Zip en Windows).

**En tu Mac, la forma fácil:** abre UTM → *Crear nueva VM* → *Virtualizar* → *Otro* → elige `bega.iso` como imagen de arranque → arrancar. Como tu Mac es ARM64, arrancará la versión ARM a velocidad nativa. Contraseña: `bega`. Pon 2 GB de memoria y 4 núcleos en la VM.

**En un PC real:** graba `bega.iso` en un USB con [balenaEtcher](https://etcher.balena.io), arranca desde el USB y desactiva *Secure Boot* en la BIOS.

**Compilar tú mismo (macOS):**
```sh
brew install llvm lld xorriso qemu
make            # genera build/bega.iso
make run-mac    # ARM64 acelerado por hardware en tu M4 (4 núcleos, teclado y tableta virtio)
make run-x86    # emula un PC (más lento, pero funciona)
make TEST=1     # pruebas de seguridad: 1 doble free, 2 pila, 3 buffer, 4 puntero basura
```

---

## Cómo está organizado

```
kernel/          código común a todas las CPU (lo importante)
  kmain.c        punto de entrada: pide cosas al bootloader y arranca
  console.c      pinta texto en la pantalla píxel a píxel
  lib.c          kprintf, memcpy... (en un kernel no hay libc)
  font.c         fuente 8x16 generada por tools/psf2c.py
  limine.h       protocolo de arranque Limine
  panic.c        pánico, backtrace y canario de pila
  pmm.c          memoria física: qué páginas de RAM están libres
  vmm.c          memoria virtual: tablas de páginas (común a x86 y ARM)
  heap.c         kmalloc/kfree: memoria dinámica del kernel
  sched.c        planificador multinúcleo: colas por núcleo, robo de trabajo, sin tick
  smp.c          arranque de los demás núcleos
  proc.c         procesos, cargador ELF, objetos y llamadas al sistema
  ipc.c          canales, mensajes con permisos y memoria compartida (VMO)
  input.c        eventos de teclado/ratón, entregados por un canal
  pci.c          bus PCI Express (ECAM, vía ACPI MCFG)
  virtio_input.c teclado/ratón/tableta de máquinas virtuales (QEMU, UTM...)
  userbins.S     programas de usuario incluidos en la imagen
user/            PROGRAMAS DE USUARIO (se compilan aparte, como ELF)
  bega.h         la "libc" de Bega: llamadas al sistema propias
  hola.c, mudo.c, intruso.c, bench.c, fpu.c, privilegiado.c, eco.c, cliente.c, teclas.c
  acpi.c         lector de tablas ACPI (describen el hardware)
arch/x86_64/     lo específico de Intel/AMD
  entry.S        entrada (_start) y cambio de contexto
  cpu.c          GDT, IDT, APIC local, calibración, puerto serie
  paging.c       formato de las entradas de página x86
  ps2.c          teclado y ratón PS/2 + IOAPIC
  isr.S          entradas de interrupción en ensamblador
arch/aarch64/    lo específico de ARM64
  entry.S        entrada (_start) y cambio de contexto
  gic.c          GICv2/v3 (vía ACPI) y Generic Timer
  cpu.c          vectores, lectura de ESR
  paging.c       formato de las entradas de página ARM (MAIR, AF...)
  vectors.S      tabla de vectores de excepción
linker.ld        dónde se coloca cada parte del kernel en memoria
limine.conf      menú de arranque
vendor/limine/   binarios del bootloader Limine (licencia BSD)
```

**Por qué es universal:** el kernel solo habla con la CPU a través de las funciones `arch_*` de `bega.h`. Portar Bega a otra arquitectura, por ejemplo RISC-V, consiste en escribir esas funciones en `arch/riscv64/`. Limine ya trae el arranque para RISC-V.

---

## Diario de aprendizaje

### Etapa 1 — Arranque ✅
**Qué pasa al encender:**
1. El firmware (BIOS o UEFI) busca algo arrancable y carga **Limine**.
2. Limine lee `limine.conf`, sustituye `${ARCH}` por la CPU real (`x86-64` o `aarch64`) y carga el kernel adecuado.
3. Limine activa el modo de 64 bits y la paginación, y coloca Bega en la **mitad alta** de la memoria (`0xffffffff80000000`). Así la mitad baja quedará libre para los programas.
4. Antes de saltar a `kmain`, rellena las **peticiones** que dejamos en la sección `.limine_requests`: pantalla, mapa de memoria e información del bootloader.
5. Bega pinta en el **framebuffer**, una zona de RAM donde cada píxel es un número `0xRRGGBB`.

**Optimizaciones ya aplicadas:**
- `-O2 -flto`: el compilador optimiza el kernel entero de una vez, no fichero a fichero.
- `--gc-sections`: el enlazador elimina las funciones que nadie usa. Resultado: el kernel ocupa unos 14 KB.
- **Sin FPU/SIMD dentro del kernel** (`-mno-sse`, `-mgeneral-regs-only`): en cada cambio de tarea hay menos registros que guardar, así que los cambios de contexto serán más rápidos.
- `memcpy` copia de 8 en 8 bytes cuando puede, y el dibujado de letras está desenrollado (8 píxeles sin bucle).
- La CPU, en reposo, ejecuta `hlt`/`wfi`: consumo casi cero en vez de un bucle infinito.

### Etapa 2 — Excepciones e interrupciones ✅
**La idea:** la CPU puede dejar lo que está haciendo y saltar a otro código por dos motivos:
- **Excepción:** el propio programa provoca algo raro (dividir por cero, leer memoria que no existe, una instrucción inválida).
- **Interrupción:** el hardware avisa (el reloj ha hecho tic, se ha pulsado una tecla...).

En los dos casos la CPU consulta una **tabla** que le dice adónde saltar. Si no hay tabla, la CPU se reinicia en bucle (en x86 se llama *triple fault*).

**En x86_64:**
- **GDT:** tabla de segmentos. En 64 bits casi no se usan, pero es obligatoria.
- **IDT:** 256 entradas, una por tipo de interrupción, con la dirección del código que la atiende.
- **`isr.S`:** guarda los 15 registros, llama a C y los restaura con `iretq`. El código interrumpido no se entera.
- **PIC:** se remapea a los vectores 32-47. Por defecto usa los mismos números que las excepciones y no se distinguiría un tic del reloj de un error grave.
- **PIT:** el reloj a 100 Hz. Cada tic suma 1 y una vez por segundo se actualiza el *uptime* de arriba a la derecha.

**En ARM64:** no hay IDT; hay una tabla de **código** de 16 entradas (4 tipos × 4 orígenes), y `VBAR_EL1` apunta a ella. El motivo de la excepción viene en el registro `ESR_EL1`.

**Dos fallos reales que salieron por el camino (y su lección):**
1. **x86: la GDT no puede ser de solo lectura.** Al cargar un segmento, la CPU **escribe** en su descriptor el bit *accessed*. La declaré `const`, acabó en memoria de solo lectura y el kernel moría antes de imprimir nada. Lo vi con `qemu -d int` (fallo de página en una dirección de `.rodata`).
2. **ARM: las excepciones usan otra pila.** ARM tiene dos punteros de pila en el kernel (SP_EL0 y SP_EL1). Limine nos deja corriendo sobre SP_EL0, pero las excepciones **siempre** usan SP_EL1, que apuntaba a cualquier sitio. Resultado: excepción dentro de la excepción. Lo bonito es que la propia pantalla de pánico de Bega fue la que mostró el fallo. Solución: una pila de 16 KB solo para excepciones.

**Optimizaciones:**
- `sti; hlt` / `wfi` al estar ocioso: el núcleo duerme hasta el siguiente tic, en vez de estar al 100%.
- El manejador del reloj es mínimo: suma 1 y solo pinta una vez por segundo. Lo que se hace dentro de una interrupción tiene que ser cortísimo.
- La GDT lleva ya el bit *accessed* puesto: la CPU se ahorra esa escritura.

**Pendiente:** el reloj en ARM. Avisa a través del **GIC** (controlador de interrupciones), y para hablar con él hay que mapearlo en memoria. Eso es la etapa 3.

### Etapa 3 — Memoria ✅
La memoria tiene tres capas, cada una construida sobre la anterior:

**1. Memoria física (`pmm.c`).** La RAM se divide en páginas de 4 KiB, y un **bitmap** guarda 1 bit por página (1 = ocupada). Con 16 GiB de RAM el bitmap ocupa solo 512 KiB.
- *Técnica:* se busca de 64 en 64. Si una palabra de 64 bits no está llena, `__builtin_ctzll` encuentra el hueco en **una sola instrucción** de CPU.
- *Técnica:* "next fit": se empieza a buscar donde acabó la última vez.
- *Técnica:* al arrancar, las zonas libres se marcan de 64 en 64 páginas. Medido: **5 veces más rápido** que hacerlo página a página.

**2. Memoria virtual (`vmm.c`).** Cada programa (y el kernel) ve direcciones *virtuales*, y la CPU las traduce a físicas bajando por **4 tablas** de 512 entradas: 9 bits de índice por nivel y 12 de desplazamiento.
- *Lo bonito:* x86_64 y ARM64 usan **exactamente el mismo esquema**; solo cambia cómo se escribe cada entrada. Por eso el recorrido es un único fichero común y la parte de cada CPU (`arch/*/paging.c`) son 50 líneas.
- *Técnica:* el **TLB** es la caché de traducciones de la CPU. Al cambiar una entrada hay que invalidarla (`invlpg` en x86, `tlbi` en ARM) o la CPU seguiría usando la traducción vieja.
- *Técnica:* las páginas del kernel son **globales**: cuando haya varios procesos, cambiar de uno a otro no vaciará esas traducciones.
- *Seguridad, W^X:* una página o se puede escribir o se puede ejecutar, nunca las dos cosas a la vez (bits NX / PXN). Esto frena muchos ataques de inyección de código.
- *Diferencia de ARM:* el tipo de memoria (con caché o sin caché) no va en la entrada; va un índice a la tabla `MAIR_EL1`. Además hay que poner el *Access Flag*, o la CPU da fallo al primer acceso.

**3. Heap del kernel (`heap.c`): `kmalloc` / `kfree`.** Es un asignador *slab* con 8 tamaños fijos (16 a 2048 bytes). Cada tamaño tiene sus páginas, partidas en trozos iguales, y una lista de libres. Pedir o liberar memoria consiste en sacar o meter el primero de la lista: **O(1)**, sin buscar.
- *Técnica:* sin cabecera por objeto. El tamaño se guarda una vez al principio de la página, y la página se encuentra con `ptr & ~0xFFF`.
- *Técnica:* LIFO. Lo último que se libera es lo primero que se reutiliza, porque sigue en la caché de la CPU.

**Pruebas al arrancar:** se mapea una página a mano, se escribe por la dirección virtual y se lee por la física. Después, 10.000 `kmalloc` + `kfree` medidos. En ARM sale ~9 ticks por `kmalloc` (unos 150 ns). En PC, las cifras en ciclos dentro de QEMU emulado salen infladas: en hardware real son mucho menores.

**Pendiente (a propósito):** de momento el slab no devuelve las páginas vacías a la RAM. Se hará cuando haya procesos que lo justifiquen.

### Etapa 4 — Multitarea ✅
**Qué es una tarea:** un trozo de código con **su propia pila**. Para "congelar" una tarea basta con guardar dónde estaba su pila; para reanudarla, se vuelve a ella. Eso es todo el cambio de contexto.

**Cambio de contexto (`entry.S`):** `arch_switch` guarda solo los registros que la ABI obliga a conservar (6 en x86, 12 en ARM), cambia el puntero de pila y hace `ret`. El resto de registros ya los guardó el compilador, porque `arch_switch` es una llamada a función normal. Cuantos menos registros, más rápido.

**Planificador O(1) (`sched.c`):**
- 32 prioridades, cada una con su cola, y un **mapa de 32 bits** que dice qué colas tienen tareas.
- La siguiente tarea es `__builtin_ctz(mapa)`: una instrucción, haya 3 tareas o 3.000.
- Dentro de la misma prioridad, turnos de 10 ms. Si despierta una tarea más importante, se le da la CPU **en el acto** (expropiación).

**Sin tick (tickless):** la técnica estrella de esta etapa. Un SO clásico interrumpe la CPU 100 o 1000 veces por segundo para ver si toca cambiar de tarea, aunque no haya nada que hacer. Bega calcula **cuándo** hace falta la próxima interrupción (fin de un turno, o la tarea dormida que antes despierta) y programa el reloj solo para ese momento. **Medido: con el sistema en reposo, 1 interrupción por segundo** (la del monitor de arriba a la derecha). Para una CPU, menos interrupciones significa más tiempo dormida y más batería.

**Relojes de cada CPU:**
- **x86:** el **APIC local**, el temporizador propio de cada núcleo (listo para multinúcleo). Su frecuencia varía según la máquina, así que al arrancar se **calibra** durante 10 ms contra el PIT, que sí tiene frecuencia fija. A la vez se calibra el TSC (contador de ciclos), que hace de reloj en nanosegundos.
- **ARM:** el **Generic Timer**, que ya funciona "a una vez" de serie, y el **GIC** (controlador de interrupciones), en sus versiones 2 y 3. La dirección del GIC no es fija: se lee de la tabla **ACPI MADT**, así que funciona en cualquier máquina ARM con UEFI.
- *Técnica:* pasar de ticks a nanosegundos con multiplicación de 128 bits y desplazamiento, **sin dividir**. La división es de las operaciones más lentas de la CPU.

**Cambios de diseño por el camino:**
- **Pila propia desde el primer instante (`_start`).** Antes Bega usaba la que dejaba Limine. En ARM, además, ahora el kernel trabaja siempre en `SP_EL1`, y así cada tarea atiende sus interrupciones en su propia pila.
- **El "recibido" (EOI) se envía antes de cambiar de tarea.** Si no, el controlador bloquearía las siguientes interrupciones mientras corre la otra tarea.

**Qué se ve al arrancar:**
1. Benchmark: 40.000 cambios de contexto medidos.
2. Dos tareas de cálculo que nunca ceden la CPU avanzan **a la vez**: eso es la multitarea preventiva.
3. Monitor: una tarea que duerme 1 s, pinta el estado y vuelve a dormir sin gastar CPU.

> **Sobre las cifras:** dentro de QEMU *emulado* (sin aceleración) cada instrucción se traduce por software y los tiempos salen inflados 10-50 veces. Para cifras reales, `make run-mac` en tu Mac (con aceleración por hardware) o arrancar desde un USB en un PC.

### Etapa 5 — Multinúcleo + auditoría completa ✅

#### Multinúcleo
- **Arranque de los núcleos:** Limine deja los núcleos secundarios aparcados. Bega les da una pila (con guarda) y les escribe la dirección donde empezar. Cada núcleo carga sus tablas, sus protecciones y su reloj, y se pone a trabajar.
- **Datos por núcleo** (`struct cpu`): cada núcleo llega a los suyos en **una instrucción** (registro `GS` en x86, `TPIDR_EL1` en ARM). La estructura va alineada a 64 bytes (una línea de caché) para que dos núcleos no se estorben (*false sharing*).
- **Spinlocks de ticket:** como la máquina de números de la carnicería. Son justos: ningún núcleo espera para siempre.
- **Una cola de tareas por núcleo.** Los núcleos casi nunca compiten por un cerrojo, así que el sistema escala.
- **Robo de trabajo:** un núcleo sin nada que hacer le quita una tarea al más cargado antes de dormirse.
- **IPIs** (interrupciones entre núcleos): para despertar a un núcleo dormido cuando le llega trabajo, y para pararlos todos en un pánico.
- **TLB shootdown (x86):** al quitar un mapeo, hay que pedir a los demás núcleos que borren su copia de la traducción. En ARM no hace falta, porque `tlbi ...is` lo hace por hardware en todos.
- **Una condición de carrera evitada por diseño:** la tarea que deja la CPU no se vuelve a encolar hasta que el cambio de contexto ha terminado. Si no, otro núcleo podría robarla y ejecutarla mientras aún se guardan sus registros.

**Medido** (QEMU, máquina de pruebas con 2 núcleos físicos):
| | 1 tarea | 1 tarea por núcleo | Rendimiento |
|---|---|---|---|
| x86, 2 núcleos | 124 ms | 122 ms | **2,0x** |
| ARM, 2 núcleos | 103 ms | 107 ms | **1,9x** |

Con 4 núcleos virtuales sobre 2 físicos el límite lo pone la máquina de pruebas, no Bega. En tu Mac (`make run-mac`) se ve el escalado real.

#### Auditoría de rendimiento
| Qué se revisó | Problema | Solución | Resultado |
|---|---|---|---|
| Reloj | Cada cambio de tarea escribía en el hardware del reloj (caro, y más en una VM) | **Reprogramación perezosa:** si ya va a saltar antes, no se toca | Cambio de contexto en ARM **unas 10 veces más rápido** (9 µs → 0,6-0,9 µs, emulado) |
| `kmalloc` | Con varios núcleos haría falta un cerrojo global | **Listas libres por núcleo:** el camino normal no usa cerrojos | Sin contención entre núcleos |
| Clase del slab | Bucle para buscar el tamaño | `clz` (1 instrucción) | O(1) real |
| `memcpy`/`memset` | Bucle byte a byte | `rep movsb/stosb` (x86) y 16 bytes por vuelta (ARM) | Lo usa también el compilador por su cuenta |
| Consola | El scroll **leía** la memoria de vídeo (10-100x más lenta que escribir) | Copia del texto en RAM: el scroll solo **escribe** | Scroll mucho más rápido en hardware real |
| `kprintf` | Un cerrojo por carácter, y letras mezcladas entre núcleos | Un cerrojo por línea | Líneas limpias y menos sobrecarga |

#### Auditoría de seguridad
| Protección | Contra qué | Probado con |
|---|---|---|
| **Canario de pila aleatorio** (`-fstack-protector-strong`, semilla RDRAND/RNDR) | Desbordamientos de buffer que sobrescriben la dirección de retorno | `make TEST=3` → pánico "stack canary" ✅ |
| **Pilas con página de guarda** | Desbordamiento de pila que machaca memoria vecina en silencio | `make TEST=2` → pánico claro en x86 y en ARM ✅ |
| **Pila de emergencia** (IST en x86; comprobación del bit 14 de SP en los vectores de ARM) | Que un fallo de pila se convierta en un reinicio o en un bucle de fallos | Incluido en TEST=2 ✅ |
| **Detección de doble liberación** | Una de las vulnerabilidades más explotadas en los kernels | `make TEST=1` ✅ |
| **Validación de punteros en `kfree`** | Liberar un puntero que no es del heap o está desalineado | `make TEST=4` → se detiene (fallo de página) ✅ |
| **W^X** (NX/PXN) + **WXN** en ARM | Inyectar y ejecutar código en memoria de datos | En ARM lo impone el propio hardware |
| **SMEP, SMAP, UMIP** (x86) / **PAN** (ARM) | Que el kernel ejecute o lea memoria de programas por error (base de muchos exploits) | Se activan si la CPU los soporta (lo muestra al arrancar) |
| **CR0.WP** | Que el kernel escriba en páginas de solo lectura | Activado |
| **TSS sin permisos de puertos** | Acceso directo de programas al hardware | Preparado para la etapa 6 |
| **Tamaños de `kmalloc` limitados** | Desbordamiento de enteros al calcular páginas | `> 1 GiB` se rechaza |
| **Pánico multinúcleo** | Que los demás núcleos sigan funcionando con el sistema corrupto | IPI que los para todos |
| **Backtrace en el pánico** | No saber dónde estaba el fallo | Frame pointers (coste < 1%) |

#### Limitaciones conocidas (honestas)
- Un puntero basura en `kfree` se detiene con un fallo de página genérico, no con un mensaje propio.
- El slab no devuelve a la RAM las páginas vacías.
- Todavía sin **KASLR** (dirección del kernel aleatoria en cada arranque).
- En x86 se calibra el reloj contra el PIT (lo tienen prácticamente todos los PCs) y se usa xAPIC: más de 255 núcleos no está soportado.
- En ARM aún no hay salida por el puerto serie (falta leer la tabla ACPI SPCR).

### Etapa 6 — Modo usuario, objetos y permisos ✅
Hasta aquí todo corría **dentro** del kernel. Ahora hay **programas**: código que corre en el nivel de privilegio más bajo de la CPU (ring 3 en x86, EL0 en ARM) y que solo puede pedir cosas al kernel.

**Espacio de direcciones propio.** Cada proceso tiene sus tablas de páginas. Su mitad baja es suya y la mitad alta es la del kernel, marcada como "solo supervisor": el programa no puede ni leerla.
- *x86:* las dos mitades cuelgan de la misma raíz (CR3). Por eso Bega crea al arrancar las 256 tablas del kernel: todos los procesos comparten esos punteros y un mapeo nuevo del kernel aparece en todos a la vez.
- *ARM:* son dos registros separados (TTBR1 para el kernel, TTBR0 para el proceso), y cada proceso lleva un **ASID**, una etiqueta en el TLB. *Técnica:* cambiar de proceso **no vacía el TLB**.
- *x86:* las páginas del kernel son **globales**, así que al cambiar de proceso (CR3) el kernel no pierde sus traducciones.

**Llamadas al sistema propias** (nada de POSIX): `exit`, `write`, `sleep`, `yield`, `time`, `mem_alloc`, `handle_dup`, `handle_close`.
- *x86:* instrucción `syscall`, la entrada rápida. No pasa por la IDT, a diferencia del antiguo `int 0x80`. Va con `swapgs` para recuperar los datos del núcleo.
- *ARM:* instrucción `svc`.
- *Seguridad:* al volver al programa se **ponen a cero** los registros que no devuelven nada. Si no, se filtrarían valores (direcciones incluidas) del kernel.

**Objetos y permisos (capabilities): el modelo propio de Bega.**
- Un programa solo tiene una **tabla de handles**. Cada handle apunta a un objeto (la consola, un bloque de memoria con cuota...) con unos **permisos** concretos.
- No hay nombres globales (rutas, ids...) con los que pedir otra cosa: **lo que no está en tu tabla, no existe para ti**.
- `handle_dup` crea una copia con **iguales o menos** permisos. Nunca más (*atenuación*).
- Los objetos llevan **contador de referencias**: se liberan cuando nadie los tiene.

**Nunca fiarse de un programa:**
- Cada puntero que llega en una syscall se comprueba **página a página**: tiene que ser memoria de usuario y estar mapeada. Si no, `E_FAULT`.
- Además, el kernel solo toca memoria de usuario con **SMAP/PAN** abiertos durante esa copia concreta.
- El cargador ELF valida cada cabecera y segmento, y rechaza segmentos que sean escribibles y ejecutables a la vez.
- La memoria que se da a un programa llega **a cero**: nunca contiene restos de otro.
- La FPU está **prohibida a los programas** hasta que Bega guarde sus registros entre procesos. Si no, uno podría leer restos de los cálculos de otro.

**Aislamiento:** si un programa hace algo ilegal, el kernel **lo mata solo a él** y el sistema sigue.

**Lo que se ve al arrancar:**
| Programa | Handles que recibe | Qué pasa |
|---|---|---|
| `hola` | consola | Escribe 3 veces y termina bien |
| `mudo` | **ninguno** | Intenta escribir: `E_BADHANDLE`. Para él la pantalla no existe |
| `intruso` | consola + 64 KiB de memoria | Copia sin permiso → `E_DENIED` · ampliar permisos → `E_DENIED` · handle inventado → `E_BADHANDLE` · pasarse de cuota → `E_QUOTA` · pedir al kernel que imprima su memoria → `E_FAULT` · leerla directamente → **eliminado** |
| `fpu` | consola | Usa la FPU → **eliminado** |
| `privilegiado` | consola | Intenta apagar las interrupciones → **eliminado** |
| `bench` | consola | Mide una llamada al sistema: ~170-290 ns en x86 emulado |

**Pendiente / ideas:** PCID en x86 (el equivalente de los ASID), guardar los registros de FPU entre procesos (con la técnica *lazy*), y un disco, para que los programas no tengan que viajar dentro del kernel.

### Etapa 7 — Comunicación entre programas (IPC) ✅
**Canales:** un objeto con dos extremos; lo que se envía por uno se recibe por el otro. Cada extremo es un objeto con sus permisos (leer, escribir, transferir).

**Los permisos viajan en los mensajes.** Un mensaje puede llevar handles, que se **mueven**: desaparecen de la tabla del que envía y aparecen en la del que recibe. Es la **única** forma de dar acceso a algo en Bega, y por eso la seguridad es fácil de auditar. Para poder enviarse, un handle necesita el permiso `R_XFER`. En las pruebas, el propio sistema bloqueó un envío al que yo había olvidado dar ese permiso.

**Memoria compartida (VMO):** bloques de páginas que varios procesos pueden mapear a la vez. La interfaz gráfica los usará para que las apps y el compositor compartan imágenes **sin copiar ni un píxel**. La creación cuenta contra la cuota de memoria del proceso, y cada mapeo mantiene viva su propia referencia al VMO (así se evita un *use-after-free* si el programa cierra el handle con el VMO aún mapeado).

**Técnicas de rendimiento:**
- **Traspaso directo** (estilo L4/seL4). Si el servidor ya espera cuando el cliente llama, la CPU salta del uno al otro **sin pasar por las colas del planificador**. Medido: los 20.000 `call` del benchmark se resolvieron con traspaso directo.
- **Tablas de excepciones** para copiar memoria de usuario. Antes se validaba cada puntero recorriendo las tablas de páginas con un cerrojo global. Ahora se copia directamente; si la dirección es mala, el fallo de página lo captura y la syscall devuelve `E_FAULT`. Es lo mismo que hace Linux: sin recorrer tablas y sin cerrojos.

**Bloquear y despertar entre núcleos sin carreras:** una tarea que se está bloqueando en un núcleo puede ser despertada a la vez desde otro. Si el segundo la encolara mientras el primero aún guarda sus registros, un tercer núcleo podría ejecutarla con la pila a medias. Para evitarlo, cada tarea lleva la marca `on_cpu`. Mientras está activa, el despertar se **difiere** y lo completa el propio núcleo al terminar el cambio.

**Lo que se ve al arrancar:** `eco` (sin permiso de pantalla) y `cliente` unidos por un canal.
1. El cliente llama y el servidor responde en mayúsculas.
2. Benchmark de 20.000 llamadas de ida y vuelta.
3. El cliente pasa a `eco` una copia de su permiso de consola **dentro de un mensaje**, y `eco` empieza a escribir.
4. El cliente comparte un VMO y `eco` lee su contenido sin ninguna copia.
5. Al terminar el cliente, `eco` recibe `E_CLOSED` y acaba limpio.

### Etapa 8 — Teclado y ratón ✅
**La entrada también es un objeto con permisos.** Los drivers entregan los eventos por un **canal** normal, y solo los recibe el programa que tiene el handle. Ningún otro programa puede espiar el teclado: el típico *keylogger* no tiene cómo pedirlo.

**Formato estándar:** los mismos códigos de tecla que Linux y virtio. Curiosidad: el "set 1" del teclado PS/2 coincide con los códigos de Linux para casi todas las teclas, así que la traducción es casi gratis.

**Drivers:**
- **PS/2 (x86):** teclado y ratón, con **interrupciones reales** a través del **IOAPIC**. Su dirección y sus excepciones de cableado se leen de la tabla ACPI MADT. Funciona en casi cualquier PC, porque la BIOS/UEFI emula PS/2 con los dispositivos USB.
- **PCI Express:** el bus de casi todos los dispositivos. Su configuración (ECAM) se encuentra con la tabla ACPI MCFG, en x86 y en ARM igual.
- **virtio-input:** el teclado, ratón y tableta de las máquinas virtuales (QEMU, **UTM en Mac**, la nube). El driver se comunica con el dispositivo por *virtqueues*, anillos en memoria compartida. De momento revisa la cola 100 veces por segundo y duerme entre medias; las interrupciones MSI llegarán más adelante.

**Un fallo encontrado en las pruebas:** el driver virtio abandonaba al leer una capacidad PCI (la de tipo 5) que no apunta a memoria. Lo detecté con mensajes de depuración en x86 y lo corregí.

**Probado** pulsando teclas y moviendo el ratón desde el monitor de QEMU: PS/2 en x86, y virtio (teclado y tableta) en x86 y ARM.

### Etapa 9 — Interfaz gráfica propia: inicio, login, escritorio y Mei ✅
**Al arrancar ya no ves texto: ves Bega.** Pantalla de carga con barra de progreso → **login** con reloj y fecha → **escritorio**. El modo texto con todas las pruebas sigue en el menú de arranque: *"Bega OS (modo detallado y pruebas)"*.

**Lenguaje de diseño propio** (inspirado en la limpieza de macOS, pero no es una copia):
- **La Isla:** en lugar de un Dock y una barra de menús, una única "píldora" de cristal abajo con el logo, las apps, el uso de **cada núcleo** en directo, la RAM y la hora. Todo lo importante, en un solo sitio.
- **Fondo "aurora"** y efecto **cristal** (fondo desenfocado detrás de los paneles).
- **Ventanas** con los controles a la derecha (– ×) y una etiqueta **"llaves"**: te enseña exactamente qué permisos (handles) tiene esa app. La seguridad de Bega, visible.
- **Lanzador** (Ctrl+Espacio o la tecla Super): busca apps, comandos (Bloquear, Reiniciar, Apagar) o pregúntale a Mei.

**El login "entrega las llaves":** la interfaz arranca **sin** permiso para leer el sistema ni para apagarlo. Solo cuando la contraseña es correcta, el **llavero** del núcleo le envía esos dos handles por un canal. Sin login, esas capacidades no existen para ella.
- La contraseña **nunca** se guarda: solo su huella (SHA-256 con sal y 20.000 iteraciones). La comparación es en tiempo constante y cada fallo seguido **duplica la espera** (0,5 s, 1 s, 2 s… hasta 8 s): adivinarla por fuerza bruta es inviable.
- Contraseña por defecto: `bega`. Para cambiarla: `make BEGA_PASSWORD=tu_clave BEGA_USER=TuNombre`. El archivo generado (`build/credentials.h`) no se sube a GitHub.

**Apps incluidas:** Terminal (comandos propios: `ayuda`, `info`, `cpu`, `memoria`, `hora`, `procesos`, `permisos`, `abrir`, `mei`…), Monitor (uso por núcleo, historial de 60 s, memoria), **Mei** y Acerca de.

**Mei, el asistente:** funciona **en tu equipo y sin internet**, así que nada de lo que le preguntas sale de él. Entiende frases en español buscando la intención: *"¿qué hora es?"*, *"¿cuánta memoria queda?"*, *"abre el monitor"*, *"cierra el monitor"*, *"¿cuánto es 12 por 7?"*, *"apaga"* (pide confirmación)… y responde con datos reales del sistema. Siendo honestos: no es un modelo de lenguaje como ChatGPT (eso necesita gigas de memoria y una GPU). Es la base sobre la que crecerá.

**Optimizaciones del dibujo:**
- Todo se pinta en un búfer en RAM y solo se copia a la pantalla **la zona que cambia**.
- El cursor va directamente sobre la pantalla: moverlo repinta 2 rectángulos minúsculos.
- El fondo y su versión desenfocada se calculan **una vez**: el cristal no cuesta nada por fotograma.
- La memoria de vídeo se mapea en modo **write-combining** (PAT en x86, MAIR en ARM): las escrituras se agrupan y copiar a la pantalla es mucho más rápido.
- Esquinas redondeadas con antialiasing mediante una tabla de cobertura precalculada.

**Fallos encontrados en las pruebas:** (1) la interfaz borraba la respuesta del llavero *antes* de leerla, y el login siempre fallaba; (2) con un núcleo sin tick, un núcleo dormido no actualizaba su tiempo ocioso hasta despertar, y el Monitor marcaba 100 % en núcleos parados. Ahora se suma también el sueño en curso.

**Probado** en x86 (BIOS) y ARM64 (UEFI), con 4 núcleos: login, contraseña incorrecta (sacudida y espera), lanzador, ventanas, Terminal, Monitor y Mei.

### Versión 0.10 — Funciona en tu Mac: USB, programas fuera del núcleo y Mei ✅
**Probado en un Mac M4 real (UTM)** y salieron dos fallos que el emulador no veía:
- **"Pila desalineada":** los chips ARM reales exigen que la pila de cada programa esté alineada a 16 bytes. Ahora lo está, y el núcleo activa esa comprobación también en el emulador para que no vuelva a colarse.
- **Teclado y ratón muertos:** UTM conecta el teclado y el ratón por **USB**, no por virtio. Bega tiene ahora un **driver USB xHCI** propio (el controlador USB de cualquier ordenador moderno), con teclado, ratón y tableta. Habla con el controlador por anillos de mensajes en memoria con un bit de "ciclo" (sin cerrojos) y traduce los informes HID a los mismos códigos de tecla que el resto del sistema.

**Programas fuera del núcleo:** antes los programas iban metidos dentro del núcleo. Ahora el cargador trae del disco un **paquete** (`bega-<arquitectura>.pkg`) y el núcleo lo valida antes de usarlo (cabecera, límites de cada programa y el ELF). El núcleo pasa a ocupar ~90 KiB y se pueden cambiar los programas sin recompilarlo.

**Un fallo de seguridad sutil, corregido:** con el núcleo algo más grande, el cargador dejaba *escribible* parte del código, y la protección W^X del procesador lo volvía no ejecutable. Ahora el núcleo fija **él mismo** los permisos de su memoria: código = solo lectura y ejecutable; datos de solo lectura = ni escribir ni ejecutar.

**Mei** (antes Brisa), el asistente:
- **Avisos:** *"avísame en 10 minutos de sacar la pizza"* → cuenta atrás en el escritorio y notificación al terminar. *"¿cuánto falta?"*, *"cancela los avisos"*.
- **Notas:** *"apunta comprar pan"*, *"mis notas"*, *"borra las notas"*.
- **Entiende erratas:** *"memroia"* → memoria (una letra cambiada, de más, de menos o dos cambiadas de orden).
- *"repite"*, saludo según la hora al entrar, y más ayuda en *"¿qué sabes hacer?"*.

**Escritorio:**
- **Widget** de cristal con la hora en grande, la fecha y lo próximo de Mei (aviso o nota).
- Notificaciones de Mei con su icono.
- **Atajos:** Ctrl+M (Mei), Ctrl+T (Terminal), Ctrl+W (cerrar ventana), Ctrl+Tab (cambiar de ventana), Ctrl+Espacio (lanzador).

### Versión 0.11 — Estilo "Grafito" ✅
Un rediseño completo para que Bega se vea **elegante y sobrio**:
- **Tipografía de verdad:** antes el texto usaba una letra de consola (Terminus), cuadrada y monoespaciada. Ahora usa **Inter**, una tipografía moderna y libre, con **antialiasing**: cada letra se guarda como un mapa de opacidad y se mezcla con el fondo píxel a píxel. La hora del login va en Inter Display Light, fina y grande. La Terminal usa DejaVu Sans Mono. Las letras se generan al compilar con `tools/ttf2aa.py`; Bega no necesita un motor de fuentes dentro.
- **Paleta Grafito:** gris carbón con un único tono claro. Sin degradados de colores ni auroras: el fondo es casi liso, con una luz muy suave arriba.
- **Iconos monocromos**, dibujados por código: gris con el trazo claro, o invertido para el botón de Bega.
- **Ventanas y paneles lisos** con un filo de 1 px y una sombra suave. Los botones de minimizar y cerrar son solo un trazo.
- **Login minimalista:** hora grande, avatar, campo de contraseña y nada más.
- **Mei** habla con tildes y signos de apertura (¿?, ¡!, «»).

| Login | Mei | Monitor |
|---|---|---|
| ![login](docs/login.png) | ![mei](docs/mei.png) | ![monitor](docs/monitor.png) |

### Versión 0.12 — VMware Fusion en Mac ✅
Probado por Arnau en **VMware Fusion** (Mac M4): arrancaba bien en 4 núcleos, pero sin teclado, sin ratón y sin hora. Tres arreglos:
- **PCI completo:** VMware (y los PC reales) ponen el USB detrás de *puentes* PCI, en buses con números altos. Antes Bega solo miraba los 4 primeros buses. Ahora recorre el árbol siguiendo los puentes y mapea cada bus solo cuando lo usa (1 MiB cada uno, en lugar de 256 MiB de golpe).
- **Ratones y touchpads de cualquier tipo:** Bega lee el *report descriptor* HID de cada ratón USB (como Linux y Windows) para saber qué bits son los botones, la X, la Y y la rueda, y si la posición es relativa (ratón) o absoluta (touchpad de una máquina virtual). Admite informes con identificador y valores con signo.
- **La hora en cualquier máquina:** si no conoce el reloj del hardware, usa la hora que da el firmware (UEFI/BIOS) al arrancar.

### Versión 0.13 — Alta resolución ✅
- Arranca a **1920×1200**, con la misma proporción que la pantalla de un Mac (antes, la resolución mínima del firmware). Si una máquina no la admite, el cargador elige otra automáticamente.
- **Hora correcta en VMware/Parallels:** el reloj del firmware UEFI ya da la hora local, así que no se le suma la zona horaria.
- **Login:** el campo de contraseña se puede clicar y muestra un cursor de texto, la flecha sirve para entrar y, mientras la contraseña sea la de fábrica, el login la recuerda.

### Versión 0.14 — Hubs USB y diagnóstico ✅
- **Hubs USB:** en VMware el teclado virtual cuelga de un *hub* USB virtual. Bega ahora enciende los puertos del hub, resetea los que tienen algo y enumera cada dispositivo, indicando al controlador xHCI la **ruta** (el puerto de cada hub, 4 bits por nivel) y, para dispositivos USB1 detrás de un hub USB2, su **traductor de transacciones**.
- **Diagnóstico sin teclado:** el Monitor (se abre con el ratón desde la barra) muestra los controladores y dispositivos USB detectados: fabricante:modelo, clase de cada interfaz y qué ha reconocido Bega (teclado, ratón, tableta, hub).

### Versión 0.15 — Animaciones a 60 fps y menú del sistema ✅
- **Animaciones:** las ventanas aparecen subiendo y fundiéndose, y al cerrar o minimizar bajan y se desvanecen. El buscador, los avisos (que entran deslizándose desde la derecha), el menú del sistema y la entrada al escritorio también se animan. Curva *ease-out* cúbica, como en macOS/iOS.
- **60 fps sin gastar CPU en reposo:** mientras hay alguna animación, la interfaz dibuja un fotograma cada 16 ms; cuando no, duerme hasta el siguiente evento. Para eso el núcleo tiene ahora **recepción sin espera** en los canales (`bega_recv_now`, que devuelve `E_AGAIN` si no hay mensajes).
- **Fundidos baratos:** solo se redibuja la zona que cambia. Se guarda lo que hay debajo, se dibuja el elemento encima y se mezclan ambos con la opacidad del momento.
- **Menú del sistema** (botón B): Acerca de, Bloquear (Ctrl+L), Reposo, Reiniciar y Apagar, con resaltado al pasar el ratón. El Reposo apaga la pantalla y bloquea la sesión hasta que pulses una tecla; todavía no es una suspensión real del hardware.
- **Barra:** los iconos se elevan al pasar el ratón y muestran el nombre de la app.
- La etiqueta y el panel de **permisos** se ajustan al texto (antes se cortaban), y los avisos crecen según su contenido.

### Versión 0.16 — Red propia y navegador «Bega Web» ✅
- **Driver de red Intel e1000/e1000e:** la tarjeta que emulan VMware, QEMU y VirtualBox (y muchos PC reales). Bega reinicia la tarjeta, lee su dirección MAC y le prepara dos **anillos de descriptores** en memoria: la tarjeta deja ahí lo que recibe y recoge lo que hay que enviar, sin pasar por la CPU (DMA).
- **Pila TCP/IP escrita desde cero:** Ethernet, **ARP** (qué MAC tiene cada IP), **IPv4**, **ICMP** (responde a ping), **UDP**, **DHCP** (pide una IP al router al arrancar), **DNS** (traduce nombres a IP, con caché) y **TCP** (conexiones fiables: números de secuencia, confirmaciones, ventana de recepción y **reenvío** de lo que se pierde).
- **Permiso de red:** solo un programa con el objeto `NET` puede usar la red. Todas las llamadas son *no bloqueantes* (devuelven «aún no» en vez de esperar), así la interfaz sigue a 60 fps mientras descarga. Todo lo que llega de la red se trata como hostil: cada longitud se comprueba antes de usarla.
- **Bega Web**, el navegador propio: barra de direcciones (o palabras para buscar), HTTP/1.1 con redirecciones y transferencia por trozos (*chunked*), y un lector de HTML que entiende títulos, párrafos, negritas, cursivas, listas, enlaces, tablas sencillas, texto preformateado, entidades (`&aacute;`…) y UTF-8. Ignora scripts y estilos. Rueda/flechas para desplazarse, Retroceso para volver, y el buscador de **FrogFind** funciona dentro de la página.
- **Honestidad:** todavía no hay **HTTPS** (cifrado TLS), así que las webs que lo exigen muestran un aviso con la opción de leerlas a través de FrogFind. Tampoco hay imágenes, CSS ni JavaScript. El Monitor muestra la tarjeta y la IP.
- **VMware Fusion:** si no aparece la red, en Configuración > Adaptador de red elige NAT y, con la VM apagada, pon `ethernet0.virtualDev = "e1000e"` en el archivo `.vmx`.

### Versión 0.17 — HTTPS propio, navegador renovado, widgets y fluidez ✅
- **TLS 1.3 escrito desde cero** (`user/ui/tls.c`): acuerdo de claves **X25519**, cifrado **ChaCha20-Poly1305**, huellas **SHA-256**, **HMAC** y **HKDF**. Bega Web ya abre webs `https://` como Wikipedia, DuckDuckGo o la portada de Google. Las primitivas se comprobaron contra una biblioteca de referencia y el saludo completo contra OpenSSL. **Límite honesto:** todavía no se verifica la cadena de certificados, así que la conexión va cifrada pero no se garantiza la identidad del servidor (no uses Bega Web para contraseñas).
- **Aleatoriedad para las claves:** el núcleo mezcla con SHA-256 la entropía del hardware, el reloj de alta resolución y la llegada de paquetes (`NET_RANDOM`).
- **Bega Web renovado:** inicio propio con saludo, búsqueda grande y accesos directos; **modo Lectura** (solo el contenido principal, sin menús ni barras laterales); **índice** de apartados para saltar dentro de la página; tiempo de lectura; candado de seguridad; dominio destacado en la barra; atrás, adelante, recargar y parar; título de la página en la ventana.
- **Búsqueda:** las palabras sueltas se buscan en DuckDuckGo. La búsqueda de Google ya solo da resultados con JavaScript, así que Bega Web hace la misma búsqueda en DuckDuckGo y lo avisa.
- **Widgets en el escritorio:** *Tiempo* (de donde estás, por la red propia), *Calendario* del mes, *Sistema* (procesador con su último minuto, memoria, red y fotogramas por segundo) y *Mei* (avisos con cuenta atrás y notas; clic para abrir Mei).
- **Fluidez:** como mucho un fotograma cada 16 ms y los eventos del touchpad se agrupan; hasta 8 zonas de redibujo separadas (antes el reloj y la barra obligaban a repintar media pantalla cada segundo); sombras calculadas solo en el borde (antes, ~13 capas semitransparentes del tamaño de la ventana por fotograma); el navegador solo dibuja lo que se ve.

### Versión 0.18 — Fluidez en Mac (ARM) ✅
- **Causa del lag en VMware Fusion:** en ARM la memoria de la pantalla se mapeaba como memoria de *dispositivo*: cada píxel era una escritura suelta que esperaba al bus. Ahora se mapea como **write-combining** (Normal sin caché, como hace Linux): las escrituras se agrupan en ráfagas. Si el cargador no deja ese tipo preparado, Bega lo añade en una ranura libre del registro MAIR de cada núcleo.
- **Copias y rellenos de 64 bits**, 8 píxeles por vuelta, en lugar de píxel a píxel.
- **Medidor en el Monitor:** fotogramas por segundo y el coste del fotograma más lento, separado en *dibujar* y *copiar a la pantalla*. El widget Sistema muestra los fps reales mientras algo se mueve.

### Versión 0.19 — Imágenes en Bega Web ✅
- **Decodificadores propios** (`user/ui/img.c`): **PNG** (todos los tipos de color, 1–16 bits, paleta y transparencia), **JPEG** *baseline* (Huffman, IDCT, YCbCr y submuestreo) y **GIF** (LZW, primer fotograma). Debajo, un descompresor **DEFLATE/zlib/gzip** escrito desde cero. Comprobados píxel a píxel contra una biblioteca de referencia.
- **Descargas en segundo plano** (`user/ui/fetch.c`): dos a la vez, por HTTP o HTTPS, con redirecciones, trozos y gzip, sin bloquear la interfaz.
- Las imágenes se reducen al ancho de la columna con un promediado suave, la página se recoloca a medida que llegan sin perder la posición, y las transparencias oscuras (logos negros) se ponen sobre fondo claro para que se vean. Se ignoran los píxeles espía (1×1). Aún no: WebP, SVG y JPEG progresivo.

### Versión 0.20 — Las páginas con su propio diseño (CSS) ✅
- **CSS propio** (`user/ui/css.c`): hojas `<style>`, hojas externas (`<link rel="stylesheet">`, descargadas en segundo plano) y el atributo `style=""`. Selectores de etiqueta, clase, id, combinados y descendientes; `@media` de escritorio. Propiedades: `display:none`, `visibility`, `color`, `background`, `font-size`, `font-weight`, `font-style` y `text-align`, con prioridades como en los navegadores (especificidad, orden, `!important`, `style=""`).
- **Dos modos:** *Original* (por defecto: colores, fondos, tamaños y centrado de la página; la portada de Google ya se ve como Google) y *Lectura* (tema oscuro y solo el contenido principal), con un botón para cambiar.
- Los menús desplegables que las webs abren con JavaScript se mantienen cerrados.

### Versión 0.21 — Abrir más webs ✅
- **AES-128-GCM** en TLS 1.3 (además de ChaCha20-Poly1305): AES y GHASH propios, comprobados contra una biblioteca de referencia y contra un servidor OpenSSL que solo acepta AES. Así abren los servidores que no admiten ChaCha20.
- **Páginas comprimidas (gzip):** se piden comprimidas y se descomprimen con el `inflate` propio; las webs grandes llegan varias veces antes.
- **Cookies** por dominio (solo en memoria, se borran al apagar), con la regla de seguridad de que una web no puede poner cookies a otra.
- **Formularios completos:** se envían también los campos ocultos, y los formularios `POST` mandan sus datos en el cuerpo de la petición.

### Versión 0.22 — JavaScript propio: BegaScript ✅
- **Intérprete de JavaScript escrito desde cero** (`user/ui/js.c`): analizador léxico, árbol sintáctico y evaluador. Entiende `var/let/const`, funciones (también anónimas y flecha) con clausuras, `if/else`, `while`, `do`, `for`, `for...of/in`, `switch`, `try/catch/finally`, `throw`, objetos, arrays, plantillas `` `${}` ``, operadores, `typeof`, `new Date()` y una librería básica (console, Math, JSON.stringify, métodos de cadenas y arrays, Object.keys...).
- **En Bega Web:** se ejecutan los `<script>` de la página en orden. `document.write` escribe en su sitio, `getElementById(...).innerHTML/textContent` cambia la página y `document.title` el título. La barra muestra cuántos scripts se ejecutaron (p. ej. «JS 2/10»).
- **En la Terminal:** `js <código>` evalúa JavaScript al momento (p. ej. `js [1,2,3].map(x => x*10)`).
- **Límites honestos:** los números son enteros (los programas aún no pueden usar la coma flotante), no hay clases, prototipos, eventos ni temporizadores reales, los scripts externos (`src=`) no se descargan todavía y hay un tope de pasos para que un bucle infinito no congele la interfaz. Webs como YouTube, Gmail o los resultados de Google necesitan un motor completo (años de trabajo); para esas, Bega Web sigue ofreciendo alternativas.

### Versión 0.23 — Navegar más cómodo: resumen de Mei y desplazamiento suave ✅
- **Botón «Resumen»** en Bega Web: Mei lee la página y elige las 4 frases más importantes (puntúa cada frase por las palabras clave que más se repiten en el texto, sin contar palabras vacías ni referencias tipo [6]) y las muestra en un panel, en su orden original. Todo en el propio equipo, sin enviar nada a ningún servidor.
- **Desplazamiento suave a 60 fps** con la rueda, las flechas, Av Pág / Re Pág y la barra espaciadora: la página se desliza hasta su destino frenando al final, en vez de saltar.
- Las webs que esconden elementos con el atributo HTML `hidden` (avisos, menús plegados de GitHub, etc.) ya no los muestran.
- Las listas con elementos vacíos ya no dibujan viñetas montadas.

### Versión 0.24 — Los resultados de búsqueda ya se abren ✅
- Los buscadores no enlazan directamente a la web: pasan por una página intermedia que salta con JavaScript (`duckduckgo.com/l/?uddg=...`, `google.com/url?q=...`). Bega Web ahora saca el destino real del enlace y va directo, así que al pulsar un resultado se abre la web.
- También sigue las redirecciones con `<meta http-equiv="refresh">`, que usan muchas webs antiguas y páginas de aviso.

### Versión 0.25 — Bega Buscar y YouTube en Bega ✅
- **Bega Buscar** (`user/ui/sites.c`): al buscar desde la barra, los resultados se muestran en una página propia de Bega, clara y con el estilo de los buscadores grandes (título, dirección y extracto), sin anuncios. Los resultados vienen de DuckDuckGo: Google bloquea desde 2025 a los navegadores que no ejecutan todo su JavaScript («Tu navegador ya no es compatible»).
- **YouTube en Bega:** YouTube manda una página vacía que monta con JavaScript; Bega lee los datos de vídeos que vienen dentro y dibuja su propia vista: buscar vídeos con miniatura, título, canal, visitas, fecha y duración, y la ficha de cada vídeo (título, canal, visitas, duración y descripción). Reproducir vídeo aún no (hace falta un decodificador de vídeo propio).
- Enlaces de Bing (`bing.com/ck/a`) también van directos a su destino.
- Arreglado: los enlaces de las listas no se podían pulsar en la mitad de arriba de la línea.

### Versión 0.26 — Terminal de verdad, archivos y apps nuevas ✅
- **BegaFS** (`user/ui/fs.c`): sistema de archivos con carpetas y archivos de texto (`/home/<usuario>` con Documentos, Descargas e Imágenes; `/sistema` de solo lectura). De momento vive en memoria y se borra al apagar: guardar en disco necesita un controlador de disco (siguiente etapa).
- **Terminal:** `ls [-l]`, `cd`, `pwd`, `arbol`, `mkdir`, `touch`, `cat`, `rm [-r]`, `mv`, `cp`, `eco texto > archivo` (y `>>`), `espacio`, `whoami`, `fecha`, `calc` (con decimales: `calc (12,5 + 3) * 2`, o escribir la cuenta directamente), `temporizador 5 min pizza`, `alarma 07:30 motivo`, `historial`; flechas ↑↓ para el historial y Tab para completar nombres. En `js`, también `print("hola")`.
- **Archivos:** navegar por las carpetas y ver el contenido de los archivos.
- **Ajustes:** fondo de pantalla (Grafito, Noche, Aurora, Atardecer, Bosque), widgets del escritorio, información del sistema y de la red, privacidad; bloquear, reiniciar y apagar.
- **Calculadora:** con decimales (coma fija de 6 decimales), teclado y ratón.
- **Reloj:** hora grande, cronómetro, temporizadores rápidos (1, 5, 10, 25 min) y la lista de avisos en marcha.

### Versión 0.27 — Disco de verdad y navegador más limpio ✅
- **Controlador NVMe propio** (`kernel/disk.c`): colas de envío y de terminados en memoria, timbres (doorbells), identificación del disco y lectura/escritura por DMA, sin interrupciones. Es el disco de VMware en los Mac con chip M y el de casi todos los SSD modernos.
- **Los archivos y los ajustes se guardan en el disco** y siguen ahí al reiniciar: BegaFS escribe sola cada segundo si algo cambió, en dos copias alternas (si se corta la luz a mitad, la otra copia sigue bien). Comandos `disco` y `guardar`.
- **Seguridad:** el núcleo solo deja escribir si el disco estaba vacío o ya es de Bega; un disco con otro sistema queda en solo lectura. Los programas solo ven el disco con un permiso (handle) de tipo DISK.
- **Terminal:** comodines `*` y `?` (`cat *`, `rm *.txt`, `ls doc*`, `cp *.txt Documentos`).
- **Wikipedia** con vista limpia: título, buscador y el artículo, sin menús ni textos sueltos.
- En todas las webs se esconden los textos solo para lectores de pantalla («Ir al contenido»…), lo marcado con `aria-hidden` y las imágenes que no se pueden dibujar (SVG); los cuadros de búsqueda muestran su texto de ejemplo (`placeholder`).
- La tecla ⌘/Super solo abre el buscador si se pulsa y se suelta sola: los atajos del Mac (⌘⇧4 para capturas) ya no lo abren.

### Versión 0.28 — JavaScript completo ✅
- **QuickJS** (de Fabrice Bellard y Charlie Gordon, licencia MIT) dentro de Bega Web y de la Terminal: JavaScript moderno completo (ES2023: clases, campos privados, promesas, async/await, generadores, expresiones regulares, JSON, Proxy, Map/Set, BigInt, números decimales de verdad...). Sustituye a BegaScript, que solo sabía enteros.
- **El DOM de Bega** (`user/qjs/dom.js`, escrito para Bega): analizador de HTML, `document` y elementos (`getElementById`, `querySelector(All)` con selectores CSS de verdad, `createElement`, `appendChild`, `innerHTML`, `textContent`, `classList`, `style`, `dataset`...), eventos con propagación, `setTimeout`/`setInterval`/`requestAnimationFrame`, `fetch` y `XMLHttpRequest` (por la red de Bega), `localStorage`, `URL`, `location`, `history`, `console`...
- **Cómo funciona en una página:** primero se dibuja el HTML tal cual llega; luego se ejecutan sus `<script>` en orden (los externos se descargan uno a uno). Cada vez que el JavaScript cambia la página, se vuelve a dibujar. Los botones y elementos con clic de JavaScript se pulsan como enlaces (con aspecto de botón). En la barra se ve «JS 10/10» (scripts ejecutados) y los errores, si los hay.
- **La FPU para los programas:** el núcleo guarda y repone los registros de coma flotante/SIMD de cada proceso en cada cambio de tarea (FXSAVE en x86, q0–q31 en ARM), así que los programas ya pueden usar decimales sin ver restos de otros.
- **Biblioteca C mínima de Bega** (`user/libc`): malloc/free, cadenas, printf, hora; las funciones matemáticas (sin, pow, log...) vienen de musl (MIT).
- Pila de los programas: 1 MiB. Las clases e ids de CSS ya distinguen mayúsculas (arreglaba colores equivocados en Google).
- **Límites honestos:** cada script tiene como mucho 3 s; el diseño de la página sigue siendo el motor de Bega (texto, imágenes, colores, cajas): aún no hay flexbox, grid ni posiciones absolutas, así que las webs-aplicación muy grandes (YouTube, Gmail) se ven a medias.

### Versión 0.29 — Bega Render: las webs como en Chrome, y Mei «Jarvis» ✅
- **Motor de páginas nuevo, escrito desde cero** (`user/ui/rnd_*.c`): HTML → árbol DOM → CSS → maquetación → dibujo.
  - **HTML5:** cierres implícitos, texto crudo en `<script>`/`<style>`, entidades, SVG; siempre hay `<html>`, `<head>` y `<body>`.
  - **CSS con cascada completa:** selectores con atributos, `:not()`, `:nth-child()`, `>`, `+`, `~`; `!important`; herencia; **variables** (`var(--x)`), `calc()`, `min()`, `max()`, `clamp()`, `@media`, `::before`/`::after` con `content`.
  - **Maquetación:** bloques con márgenes, relleno y bordes; líneas con línea base; elementos en línea con fondo; inline-block; **flotantes** que rodean al texto; **flexbox** (crecer/encoger, envolver, justificar, alinear, `gap`, `order`); **grid** (`fr`, `minmax`, `repeat(auto-fill)`, áreas con nombre); **tablas**; `position` relativa, absoluta y fija; `transform: translate()`; `aspect-ratio`; listas con viñetas y números.
  - **Dibujo:** letras **TrueType a cualquier tamaño** (stb_truetype, dominio público, con fuentes Liberation, SIL OFL), esquinas redondeadas, sombras, degradados, imágenes de fondo (también *sprites*), `object-fit`, `opacity`, `z-index` e **iconos SVG** (trazados, círculos, `<use>`...).
- **Imágenes:** JPEG (también progresivos), PNG, GIF y BMP con stb_image (dominio público); se guardan a tamaño real y se escalan al dibujar.
- **Más rápido:** 6 descargas a la vez y **conexiones reaprovechadas** (keep-alive): no se repite el saludo TLS con cada imagen. Las direcciones largas de las hojas de estilo ya caben (Wikipedia).
- **Formularios de las páginas:** campos de texto, botones de envío, desplegables; Intro envía el formulario con todos sus campos (GET o POST).
- Comparado lado a lado con Chrome en Google, Wikipedia y webs de recetas: prácticamente igual. La vista limpia de Wikipedia ya no hace falta.
- **Mei con interfaz tipo «Jarvis»:** núcleo de anillos animados que gira más rápido cuando piensa, datos del sistema (CPU, RAM, hora) alrededor, respuestas que se escriben solas y ecualizador al teclear.
- **Bega Buscar** con diseño nuevo (barra redondeada, resultados como en un buscador moderno).
- **Límites honestos:** sin `@font-face` (las fuentes web se sustituyen por sus genéricas), sin vídeo ni sonido todavía, `:hover` aún no cambia nada, y los vídeos de YouTube no se reproducen (YouTube los protege para que solo los abra su propio reproductor).

### Versión 0.30 — Vídeo ✅
- **Reproductor de vídeo MP4** en Bega Web: lector de MP4 propio (`user/ext/video.c`: cajas moov/trak/stbl, tiempos y posiciones de cada fotograma) + decodificador **H.264** h264bsd (en versiones anteriores; desde la 1.1 el decodificador es propio, `user/ext/avc*.c`).
- Las etiquetas `<video>` de las páginas se pulsan para reproducir, pausar y volver a empezar; barra de progreso roja abajo. Abrir un `.mp4` directamente lo reproduce a pantalla completa en la ventana.
- Descarga de hasta 96 MB por vídeo, con su propio tiempo de espera (4 minutos).
- **Límites honestos:** sin sonido todavía (llega en la 0.31); solo H.264 *Baseline* (el perfil de muchos vídeos sencillos y de móvil). Los vídeos Main/High, WebM/VP9 y el streaming por fragmentos (YouTube, Netflix) aún no; Bega avisa de por qué no puede.

### Versión 0.31 — Sonido ✅
- **Controlador Intel High Definition Audio propio** (`kernel/audio.c`): colas CORB/RIRB para hablar con el códec, búsqueda en su grafo de una salida (auriculares, altavoz o línea) hasta un DAC, amplificadores sin silencio, y un flujo DMA en anillo de 64 KiB a 48 o 44,1 kHz, 16 bits estéreo. Es el sonido de casi todos los PC, de QEMU y de VMware.
- Llamada al sistema `SYS_AUDIO` (información, empezar, escribir, parar, volumen); solo la interfaz tiene el permiso.
- **Sonido de bienvenida** al entrar en el escritorio.
- **MP3** con minimp3 (dominio público): abrir un `.mp3` en Bega Web muestra un reproductor; las etiquetas `<audio controls>` de las páginas también suenan (reproducir, pausa, volver a empezar, tiempo y barra de progreso).
- **Límites honestos:** los vídeos MP4 siguen sin sonido (su audio va en AAC, que aún no decodifica); no hay control de volumen en Ajustes todavía.

### Versión 0.32 — Pestañas, historial y marcadores ✅
- **Pestañas** en la barra de título de Bega Web, como en Chrome: hasta 10, cada una con su historial (atrás/adelante) y su posición. Botón **+**, **×** en cada pestaña, Ctrl+T (nueva), Ctrl+W (cerrar), Ctrl+Tab (siguiente). Las pestañas de detrás "duermen" (no gastan memoria) y se recargan al volver, en el mismo punto.
- **Historial** (Ctrl+H, `bega:historial`): las páginas visitadas, de la más reciente a la más antigua, sin repetidas; se guarda en tu carpeta (`.historial-web`) y sobrevive a los reinicios.
- **Marcadores** (Ctrl+D guarda o quita la página; Ctrl+B o `bega:marcadores` los lista), guardados en `.marcadores-web`.

### Versión 0.33 — Páginas más vivas: :hover, cajas con scroll y formularios completos ✅
- **`:hover` de verdad**: al pasar el ratón, Bega Render vuelve a calcular los estilos de lo que hay debajo (botones y menús que cambian de color como en Chrome). Solo se hace si la página tiene reglas `:hover`.
- **Cajas con su propio desplazamiento** (`overflow: auto/scroll`): la rueda mueve la caja que hay debajo del ratón y, cuando llega al final, la página.
- **Rueda del ratón PS/2** (protocolo IntelliMouse): antes solo funcionaba con ratones USB.
- **Formularios completos**: las casillas se marcan y desmarcan, los botones de opción se excluyen entre sí, y los `<select>` abren un **desplegable** propio para elegir; todo se envía con el formulario y `:checked` lo refleja.
- **Pendiente:** las transiciones/animaciones CSS (los cambios son instantáneos).

### Versión 0.34 — Más JavaScript: POST, cookies y localStorage ✅
- `fetch()` y `XMLHttpRequest` envían ya **cualquier método** (POST, PUT, DELETE...) con su **cuerpo y cabeceras** (JSON, formularios); las redirecciones tras un POST pasan a GET como en Chrome.
- **Cookies de verdad**: un solo bote para la página, sus imágenes, sus hojas de estilo y su JavaScript (`document.cookie` lee y escribe en él). Las cookies con caducidad se **guardan en tu carpeta** (`.datos-web/cookies`) y sobreviven a los reinicios; las de sesión se olvidan al apagar. `Max-Age=0` las borra.
- **`localStorage` persistente**, uno por web, guardado en `.datos-web` (hasta 512 KB por web); `sessionStorage` sigue siendo de la sesión.

### Versión 0.35 — Descargas y visor de imágenes ✅
- **Descargas**: lo que Bega Web no muestra (zip, pdf, programas, `Content-Disposition: attachment`...) se guarda en la carpeta **Descargas**, con el nombre que da la web y sin pisar otro archivo ("foto (2).png"). Aviso abajo a la izquierda, como en Chrome, con lo que lleva bajado. Hasta 64 MB por archivo.
- **Visor de imágenes**: abrir una imagen directamente la muestra centrada sobre fondo oscuro.
- **Más espacio en BegaFS**: en discos de 256 MiB o más, cada copia del sistema de archivos pasa de 8 a 96 MiB (y la memoria para archivos, de 4 a 96 MiB), para que quepan las descargas.

### Versión 0.36 — Las letras de cada web (@font-face) ✅
- **`@font-face`**: Bega Render baja las fuentes que declara la página (TTF, OTF y **WOFF**, que se descomprime tabla a tabla con zlib) y escribe con ellas: titulares en Poppins, textos en Lora, iconos de Font Awesome... Se elige la variante (negrita/cursiva) que mejor encaja.
- Las direcciones `url()` dentro de una hoja de estilo ya se resuelven **respecto a la hoja** (`../fonts/x.woff`), también para las imágenes de fondo.
- **Pendiente:** WOFF2 (necesita Brotli: si la web solo ofrece WOFF2 se usa la letra de Bega) y los emoji en color.

### Versión 0.37 — Ventanas encajadas y escritorios virtuales ✅
- **Encajar ventanas** (como Windows y macOS): arrastra una ventana al borde izquierdo o derecho y ocupa media pantalla; arriba, la pantalla entera. Mientras arrastras se ve dónde quedará. **Doble clic en la barra de título** maximiza o la devuelve a su tamaño, y al despegarla recupera su tamaño bajo el ratón.
- **4 escritorios virtuales**: Ctrl+Alt+← / → o Ctrl+Alt+1..4 para cambiar (aviso "Escritorio 2" en el centro); Ctrl+Alt+Mayús+← / → se lleva la ventana activa. Abrir una app desde el dock la trae al escritorio en el que estás.
- Atajos: Ctrl+Alt+↑ pantalla completa, Ctrl+Alt+↓ restaurar, Ctrl+Alt+A / D mitad izquierda / derecha.
- **Pendiente:** varias ventanas de la misma app (cada app sigue teniendo una).

### Versión 0.38 — Centro de control y notificaciones ✅
- **Centro de control** al pulsar el reloj del dock: **No molestar**, sonido activado/silenciado, **volumen** con barra deslizante (lo aplica el controlador HD Audio), cambiar de escritorio y mostrar u ocultar los widgets. Los ajustes se guardan.
- **Centro de notificaciones**: las últimas 24 (Mei, temporizadores, descargas completadas, bienvenida...) con "hace 3 min"; punto en el reloj cuando hay alguna sin ver; "Borrar todo". Con No molestar, se guardan pero no saltan avisos (luna junto al reloj).

### Versión 0.39 — Varios usuarios ✅
- **Usuarios nuevos** en Ajustes ▸ Usuarios (hasta 9): nombre y contraseña, autorizado con la contraseña del administrador (el usuario de fábrica). También se pueden borrar.
- **El llavero del núcleo** comprueba a todos: guarda de cada usuario una **sal aleatoria y la huella** de su contraseña (la misma derivación lenta que la del administrador), nunca la contraseña. La interfaz guarda esas huellas en el disco (`/.usuarios`) y se las devuelve al llavero en cada arranque, **antes** del primer login (después ya no acepta más).
- **Pantalla de entrada** con los usuarios para elegir (flechas o clic) y **carpeta personal propia** para cada uno (`/home/<nombre>` con Documentos, Descargas e Imágenes). Al cambiar de usuario se cierran las ventanas del anterior.

### Versión 0.40 — Capturas de pantalla y fotos ✅
- **Capturas**: tecla **Impr Pant** o **Ctrl+Mayús+S** guarda la pantalla entera como PNG en **Imágenes** ("Captura 01.38.05.png") y avisa. Codificador PNG propio (`user/ui/png.c`): filtro *Sub* por fila y deflate con rachas, ~440 KB una captura de 1920×1200.
- **Fotos en Archivos**: al elegir una imagen (PNG, JPEG, GIF, BMP) se ve encajada en el panel, con su tamaño en píxeles.
- Archivos se abre en tu carpeta personal.
- *Cambio de orden:* la verificación de certificados TLS e IPv6 (antes previstas para la 0.40) necesitan más trabajo para hacerse con seguridad; pasan al final de la lista.

### Versión 0.41 — Tema claro y color de acento ✅
- **Tema claro u oscuro** en Ajustes ▸ Apariencia: toda la interfaz (ventanas, dock, widgets, Bega Web, Archivos, Ajustes...) cambia al momento. Los colores de la interfaz pasan a ser una paleta (`ui_pal`) en lugar de constantes.
- **Color de acento** (gris, azul, violeta, verde, naranja o rosa): avisos del reloj, vista previa al encajar ventanas, enlaces de "Borrar todo"...
- Se guarda con los demás ajustes.

### Versión 0.42 — Editor de texto y código ✅
- **Nueva app Editor** (`user/ui/editor.c`, icono `</>` en el dock): números de línea, línea actual resaltada, **colores de sintaxis** para C, JavaScript y Python (palabras clave, cadenas, comentarios, números), sangría automática al pulsar Intro (y un nivel más tras `{` o `:`), Tab = 4 espacios, UTF-8, clic para colocar el cursor, rueda, Inicio/Fin/RePág/AvPág.
- **Ctrl+S guarda**; un archivo nuevo va a Documentos. La barra de abajo dice línea, columna, lenguaje y si hay cambios sin guardar.
- En **Archivos**, el botón "Abrir en Editor" abre el archivo de texto elegido.

### Versión 0.43 — App Música ✅
- **Nueva app Música** (`user/ui/music.c`): busca tus MP3 en tu carpeta personal (Música, Descargas y subcarpetas), los lista y los reproduce con el controlador de sonido de Bega: anterior / reproducir-pausa / siguiente, tiempo y barra de progreso, y pasa sola a la siguiente canción.
- Las carpetas personales nuevas traen ya la carpeta **Música**.
- En Bega Web, un MP3 que la web manda **como descarga** (`Content-Disposition: attachment`) se guarda en Descargas en vez de reproducirse, y aparece en Música.

### Versión 0.44 — Agenda (y Mei la conoce) ✅
- **Nueva app Agenda** (`user/ui/calendar.c`): calendario del mes (semana de lunes a domingo, hoy marcado, puntito en los días con citas), lista de citas del día elegido, **nueva cita** con hora y título (Tab cambia de campo, Intro guarda; "1030" o "10:30"), y borrar con ×. Se guarda en tu carpeta (`.agenda`).
- **Aviso a la hora de cada cita** en el centro de notificaciones.
- **Mei**: «¿qué tengo hoy?» o «mi agenda» te lee las citas del día.

### Versión 0.45 — Mei 2 ✅
- **Mei manda sobre el sistema**: «sube/baja el volumen», «volumen al 40», «silencia»; «activa no molestar»; «modo claro/oscuro»; «haz una captura».
- **Música por voz**: «pon música», «pausa», «siguiente».
- **Agenda por voz**: «añade a la agenda mañana a las 10 y media dentista» (hoy, mañana, pasado mañana; «de la tarde»).
- **Internet**: «busca recetas de lentejas» abre Bega Web con la búsqueda; «abre wikipedia org» abre la web.
- Abre **todas** las apps por su nombre (Archivos, Ajustes, Editor, Música, Agenda...). Las notas («apunta...») ahora se guardan en tu carpeta (`.mei-notas`).

### Versión 0.46 — Tienda de apps y juegos ✅
- **Nueva app Tienda** (`user/ui/games.c`): catálogo con icono, descripción y tamaño; **Instalar**, **Abrir** y **Desinstalar**. Lo instalado aparece en el dock y en el lanzador, y se recuerda en el disco.
- **Tres juegos** para instalar: **Serpiente** (flechas, espacio pausa, se acelera al crecer), **2048** (flechas, récord guardado) y **Buscaminas** (9×9, 10 minas; la primera casilla nunca es mina; banderas con el botón o la tecla F; cronómetro).
- **Mei**: «abre la tienda», «instala el buscaminas».

### Versión 0.47 — Pestañas en la Terminal ✅
- **Hasta 6 pestañas** en la Terminal, cada una con su carpeta, su historial y su salida. La pestaña muestra la carpeta en la que estás.
- **Ctrl+T** abre otra, **Ctrl+W** la cierra, **Ctrl+Tab** pasa a la siguiente; o con el ratón: clic en la pestaña, × para cerrar y + para abrir.
- **Rueda del ratón** para volver a ver lo que ya ha salido de la pantalla.

### Versión 0.48 — Rendimiento ✅
- **No pintar lo que no se ve**: si una ventana tapa por completo la zona que hay que redibujar, Bega ya no pinta el fondo, los widgets ni las ventanas de debajo. Escribir o desplazarte dentro de una ventana cuesta solo esa ventana.
- **Ventanas fuera de la zona**: las que no tocan el trozo a redibujar ni se miran (antes se calculaba su sombra y su marco).
- **Efecto cristal más rápido** (dock, widgets, menús): las filas sin esquina se copian de golpe en vez de píxel a píxel.
- **Contador de fps honesto**: el Monitor cuenta solo los fotogramas que pintan algo; con todo quieto marca 1 fps (el reloj), no 60.
- Arreglado: el nombre que sale al pasar el ratón por el dock se colocaba mal cuando había juegos sin instalar.

### Versión 0.49 — Estabilidad: el guardián ✅
- **Si la interfaz se cae, Bega se levanta sola.** El núcleo sigue vivo cuando un programa falla (eso ya era así); ahora además un **guardián** del núcleo ve que la interfaz ha muerto y la **vuelve a arrancar** en la pantalla de inicio, con el aviso «Bega se ha recuperado de un fallo. Tus archivos están a salvo.»
- Por seguridad la sesión **no se hereda**: hay que volver a poner la contraseña. Los usuarios extra siguen ahí (el llavero confirma los que ya conocía).
- Si falla 4 veces en un minuto, deja de insistir (para no entrar en bucle).
- La memoria de la interfaz caída se libera entera (tras relanzarla, el Monitor marca lo mismo que al arrancar).
- Para probarlo: en la Terminal, `simular-fallo`.

### Versión 0.50 — Identidad de las webs (1.ª parte) ✅
- **Bega Web lee el certificado** que presenta cada web (`user/ui/x509.c`, lector de X.509/DER escrito desde cero): para qué nombres vale (incluidos comodines `*.dominio` y direcciones IP), quién lo emitió y entre qué fechas es válido.
- **Si el certificado es de otra web, no la abre**: «Este certificado no es de esta web» (posible suplantación). También para imágenes, estilos y scripts que la página pide a otros servidores.
- **Si ha caducado** (o aún no vale), tampoco: «Certificado caducado». Solo se comprueba cuando Bega conoce la hora real.
- **Clic en el candado**: de quién es el certificado, quién lo emitió y hasta cuándo vale.
- Probado contra un servidor TLS 1.3 propio con tres certificados: bueno, caducado y de otro nombre.
- **Límite honesto**: aún no se comprueba la firma de la cadena hasta una raíz de confianza (RSA/ECDSA). Es lo siguiente.

### Versión 0.51 — Portapapeles ✅
- **Copiar y pegar en todo Bega**: Ctrl+C, Ctrl+X y Ctrl+V con un portapapeles común. Lo que copias en una app se pega en otra: Editor, Terminal, Bega Web (dirección y formularios), Mei, Agenda y el lanzador.
- **Qué copia cada app**: el Editor, lo seleccionado (o la línea entera si no hay nada); la Terminal, lo que estás escribiendo o la última línea; Bega Web, la dirección de la página; Mei, su última respuesta.
- **Selección en el Editor**: Mayús + flechas (también Inicio/Fin y Re Pág/Av Pág) y Ctrl+A para todo. Escribir o borrar sustituye lo seleccionado.
- Un aviso corto confirma «Copiado» o «Cortado» con el principio del texto.

### Versión 0.52 — El lanzador busca en todo ✅
- **Tus archivos en el lanzador** (Ctrl+Espacio o la tecla Bega): al escribir dos letras o más salen también los archivos y carpetas de tu carpeta cuyo nombre coincide (hasta 4), con la carpeta en la que están.
- **Al elegir uno**: si es texto o código se abre en el Editor; si es una imagen, una canción u otra cosa, se abre Archivos con él seleccionado y su vista previa.
- **Cuentas al momento**: escribe «12*7» o «(3+4)/2» y el resultado aparece directamente, sin pulsar Intro.

### Versión 0.53 — Tu foto de fondo ✅
- **«Usar como fondo»** en Archivos, junto a la vista previa de cualquier imagen (PNG, JPEG, GIF o BMP): esa foto pasa a ser el fondo del escritorio y de la pantalla de inicio.
- Se ajusta a la pantalla **llenándola sin deformarse** (recorta lo que sobra, centrada) y se oscurece un poco para que el reloj y los widgets se lean bien.
- Se guarda una copia en tu carpeta (`.fondo`), así que sigue ahí aunque borres o muevas la original. En Ajustes puedes volver a los fondos de Bega cuando quieras.

### Versión 0.54 — Bloqueo automático ✅
- **Ajustes → Escritorio → «Bloquear la pantalla si no la usas»**: Nunca, 5, 15 o 30 minutos. Pasado ese tiempo sin tocar teclado ni ratón, Bega vuelve a la pantalla de inicio con el aviso «Bloqueada por inactividad»; tus ventanas siguen abiertas al volver a entrar.
- Si hay música sonando, no se bloquea.
- **Mei**: «bloquea la pantalla» la bloquea ya; «bloquea tras 10 minutos» cambia el tiempo.
- Se recuerda en el disco con el resto de ajustes.

### Versión 0.55 — Bloques ✅
- **Nuevo juego en la Tienda: Bloques**, las piezas que caen. Siete piezas con sus giros (y un pequeño empujón si giras pegado a la pared), sombra que marca dónde caerá, pieza siguiente, puntos por líneas (más si haces varias de golpe), niveles cada 10 líneas que aceleran la caída y récord guardado.
- Flechas para mover, girar y bajar; espacio para soltarla de golpe; P para pausar.
- La Tienda es más alta para que se vean todas las apps, y Mei entiende «instala los bloques» (artículos como «los», «las», «una»).

### Versión 0.56 — Luz nocturna ✅
- **Luz nocturna**: tonos más cálidos (menos azul) en toda la pantalla, para usar Bega de noche sin cansar la vista.
- Nuevo botón en el **Centro de control** que pasa por Desactivada → Activada → **Automática** (se enciende sola de 21:00 a 7:00). Se recuerda en el disco.
- Otro botón nuevo, **Captura**, guarda la pantalla en Imágenes.
- **Mei**: «activa la luz nocturna», «luz nocturna automática», «quita la luz nocturna».
- Cómo va por dentro: el filtro se aplica al pintar cada zona que cambia, así que no cuesta nada cuando la pantalla está quieta.

### Versión 0.57 — Archivos más completo ✅
- **Nueva carpeta**, **Renombrar** (o F2) y **Eliminar** (o Supr) con botones en la barra de Archivos. Eliminar pide confirmación («¿Seguro?») y lo lleva a la **Papelera**; lo que borras dentro de la Papelera se va del todo.
- **Las carpetas se eligen con un clic y se abren con el segundo**, así también se pueden renombrar o eliminar. Al elegir una carpeta se ve cuántos elementos tiene.
- **Tamaños legibles**: 93 B, 120 KB, 3,4 MB. Retroceso sube a la carpeta de arriba.
- La ventana es algo más ancha y la ruta se recorta si no cabe.

### Versión 0.58 — Editor: deshacer y buscar ✅
- **Ctrl+Z deshace** en el Editor: escribir, borrar, pegar y cortar. Las letras seguidas cuentan como una sola palabra, así que deshacer va palabra a palabra (hasta 256 pasos).
- **Ctrl+F busca** sin distinguir mayúsculas: escribe lo que buscas, Intro salta a la siguiente coincidencia (y vuelve al principio al llegar al final) y la deja seleccionada. Si tenías algo seleccionado, se busca eso. Esc cierra la búsqueda.
- La barra de abajo recuerda los atajos: Ctrl+S, Ctrl+Z y Ctrl+F.

### Versión 0.59 — El tiempo de tu ciudad ✅
- **Elige tu ciudad**: dile a Mei «mi ciudad es Bilbao» (o «vivo en…», «el tiempo en…») y el widget del tiempo pasa a mostrar esa ciudad. Se guarda en tu carpeta (`.ciudad`). Antes el servicio adivinaba la ciudad por la red y a veces se equivocaba de país.
- **Mei sabe el tiempo**: «¿qué tiempo hace?» te dice temperatura, cielo, sensación térmica y humedad; «¿llueve?» o «¿cojo paraguas?» además te dice si hace falta.
- Admite nombres con espacios y acentos (se envían bien codificados).

### Versión 0.60 — Bienvenida ✅
- **Una guía de 6 pasos la primera vez que entras** (`user/ui/welcome.c`): qué es Bega, el lanzador y Mei, ventanas y escritorios, Bega Web, tus cosas y los ajustes, con los atajos de teclado más útiles. Flechas, Intro o los botones para avanzar; Esc para cerrarla.
- Solo sale una vez por usuario (se apunta en tu carpeta, `.bienvenida`); después la puedes abrir cuando quieras desde el lanzador escribiendo «Bienvenida». No ocupa sitio en el dock.

### Versión 0.61 — Mei: avisos a una hora y resumen del día ✅
- **Avisos a una hora concreta**: «recuérdame a las 18 30 llamar al banco», «avísame a las 7 y media», «a las 9 de la noche...». Si la hora ya ha pasado hoy, es para mañana.
- **Resumen del día**: «resumen», «¿qué hay hoy?» o «mi día» junta la fecha, el tiempo de tu ciudad, tus citas de hoy, el próximo aviso y cuántas notas tienes.
- Las respuestas de Mei pueden ser más largas (hasta 320 caracteres) para que el resumen quepa entero.

### Versión 0.62 — Música: aleatorio, repetir y saltar ✅
- **Aleatorio** y **Repetir** (todo / una canción) con botones en Música; Mei: «modo aleatorio».
- **Clic en la barra de progreso** para saltar a ese punto de la canción. Con el teclado: espacio pausa o sigue, flechas izquierda y derecha saltan 10 segundos, arriba y abajo cambian de canción.
- **El lanzador ya no distingue tildes**: «musica» encuentra Música y «imagenes» la carpeta Imágenes.

### Versión 0.63 — Captura de una zona ✅
- **Ctrl+Mayús+A**: la pantalla se oscurece y arrastras un rectángulo con el ratón; al soltar, solo esa zona se guarda en Imágenes como PNG. Esc cancela.
- También con Mei: «haz una captura de una zona».
- La captura sale limpia, sin el oscurecido ni el rectángulo de selección. La de pantalla completa (Impr Pant, Ctrl+Mayús+S o el Centro de control) sigue igual.

### Versión 0.64 — Agenda: citas que se repiten ✅
- **Citas semanales**: al crear una cita, el botón «Cada semana» la repite cada 7 días (clases, entreno, turnos...). Sale en el calendario y en la lista de cada día con la marca «cada semana», y Bega te avisa todas las semanas.
- **Mei**: «añade a la agenda mañana a las 10 gimnasio cada semana» y «¿qué tengo mañana?».
- Se guardan en el mismo archivo de siempre (`.agenda`) con un «*» delante del título; las citas antiguas siguen funcionando igual.

### Versión 0.65 — Terminal: buscar dentro de los archivos ✅
- **`buscar <texto> [carpeta]`** (o `grep`): busca en todos los archivos de texto de la carpeta y sus subcarpetas, sin distinguir mayúsculas, y dice en qué archivo y en qué línea aparece (hasta 40 resultados).
- **`contar <archivo>`** (o `wc`): líneas, palabras y bytes.
- **`primeras <archivo> [n]`** y **`ultimas <archivo> [n]`** (o `head` / `tail`): las primeras o las últimas líneas (10 si no dices cuántas).
- `ayuda` los muestra.

### Versión 0.66 — Terminal: ordenar y repetir órdenes ✅

- `ordenar <archivo>` muestra las líneas en orden alfabético (sin distinguir mayúsculas); `ordenar <archivo> -r` al revés.
- `!!` repite la última orden y `!N` la número N de `historial`, como en las terminales de siempre.
- La ayuda de la Terminal recoge los dos.

### Versión 0.67 — Calculadora con historial ✅

- La Calculadora tiene **historial**: las 12 últimas cuentas a la derecha; un clic recupera ese resultado.
- **Retroceso** borra la última cifra (antes lo borraba todo); Esc o la tecla C limpian.
- **Ctrl+C** copia el número de la pantalla para pegarlo en cualquier sitio.

### Versión 0.68 — Reloj: vueltas y alarmas ✅

- **Cronómetro con vueltas**: «Vuelta» guarda el parcial y el total (hasta 20). Teclado: Espacio empieza/para, V marca vuelta, R reinicia.
- **Nueva alarma sin escribir**: selector de hora y minutos con − / + y botón «Poner».
- **Avisos y alarmas** en una columna propia, con el tiempo que falta y una × para cancelarlos.
- El Reloj es más ancho (860×560) para que quepa todo.

### Versión 0.69 — Notas ✅

- App nueva **Notas**: notas rápidas que se guardan solas, cada una como archivo en `~/Notas`.
- La primera línea es el título (en grande) y da nombre a la nota en la lista; las más recientes arriba.
- **Buscar** filtra las notas por lo que contienen; **Borrar** pide confirmación con un segundo clic.
- Ctrl+C copia la nota entera. Se abre desde el dock, el lanzador, `abrir notas` en la Terminal o «abre notas» a Mei.

### Versión 0.70 — Archivos: copiar, pegar y ordenar ✅

- **Copiar, cortar y pegar archivos y carpetas** con Ctrl+C, Ctrl+X y Ctrl+V. Si el nombre ya existe, se pega como «nombre (copia).ext».
- **Ordenar**: un botón cambia entre por nombre, por tamaño y recientes (las carpetas siempre van primero).
- **Teclado**: flechas para elegir, Intro para entrar en una carpeta o abrir el archivo en el Editor y Retroceso para subir.
- Arreglo: copiar una carpeta dentro de sí misma ya no se queda colgado; ahora avisa.

### Versión 0.71 — Editor: reemplazar, ir a línea y más ✅

- **Reemplazar** (Ctrl+H): escribe qué buscar, Tab y por qué cambiarlo. Intro reemplaza uno y salta al siguiente; Mayús+Intro los reemplaza todos.
- **Ir a la línea** (Ctrl+G) y **duplicar la línea** (Ctrl+D).
- Los paréntesis, corchetes, llaves y comillas **se cierran solos**; si escribes el de cierre, salta el que ya está.
- Terminal: `editar <archivo>` (o `nano`) lo abre en el Editor, y lo crea si no existe.

### Versión 0.72 — Monitor: núcleos y apps abiertas ✅

- **Gráfica por núcleo**: cada núcleo muestra ahora su uso de los últimos 60 segundos, no solo el valor de ahora.
- **Apps abiertas**: una columna nueva con las ventanas abiertas (de delante hacia atrás) y un botón **Cerrar** en cada una. Sirve de administrador de tareas.
- El Monitor es más ancho (960×600). Su permiso dice ahora lo que hace de verdad: leer el estado y cerrar ventanas que tú elijas.

### Versión 0.73 — Música: favoritas ✅

- **Favoritas**: pulsa la estrella de una canción para guardarla. La pestaña «Favoritas» es tu lista de reproducción, y siguiente, aleatorio y repetir funcionan dentro de ella. Se guardan en `~/.favoritas`.
- Pestañas «Todas (n)» y «Favoritas (n)» con el número de canciones.
- Terminal: `abrir` acepta ya el nombre de cualquier app, sin tildes ni mayúsculas (`abrir musica`, `abrir agenda`, `abrir notas`...).

### Versión 0.74 — Agenda: semana y avisos previos ✅

- **Vista de semana**: «Mes» y «Semana» abajo. La semana enseña de lunes a domingo con las citas de cada día; las flechas avanzan de 7 en 7 días.
- **Aviso antes de cada cita**: por defecto, 10 minutos antes («Dentro de 10 min: Dentista»), además del aviso a la hora. El botón cambia entre solo a la hora, 5, 10, 15, 30 o 60 minutos.
- Por dentro: ajustes con nombre en `~/.ajustes` (`clave=número`), para guardar opciones nuevas sin gastar los 8 huecos fijos.

### Versión 0.75 — Ajustes: almacenamiento ✅

- Pestaña nueva **Almacenamiento** en Ajustes:
  - Cuánto ocupas de los 4096 KB, con una barra que se vuelve roja cuando falta poco.
  - Qué ocupa cada carpeta de tu carpeta personal, de mayor a menor, con barras.
  - **Vaciar Papelera** (pide confirmación con un segundo clic) y **Guardar ahora** en el disco.

### Versión 0.76 — Firmas digitales: RSA y ECDSA ✅

- **Criptografía nueva** (`pki.c`), escrita desde cero:
  - SHA-384 y SHA-512.
  - Números grandes de hasta 4096 bits con multiplicación de Montgomery.
  - **RSA** (PKCS#1 v1.5 y PSS) y **ECDSA** en las curvas P-256 y P-384.
- **TLS 1.3 comprueba ya el CertificateVerify**: el servidor tiene que firmar el saludo con la clave de su certificado. Si no puede, Bega no abre la web («el servidor no demuestra tener la clave de su certificado»). Así un certificado copiado ya no sirve para hacerse pasar por otra web.
- `x509_parse` lee la parte firmada, la firma, la clave pública (RSA o EC) y si el certificado es de una autoridad; `x509_signed_by` comprueba si un certificado firmó a otro. Es la base para la cadena de la 0.77.
- Probado en el host con 30 firmas generadas por OpenSSL (RSA 2048/3072/4096 con PKCS#1 y PSS, SHA-256/384/512, y ECDSA P-256 y P-384). También probado con firmas alteradas, para comprobar que no da falsos positivos. En Bega, contra servidores con clave RSA-PSS y ECDSA y contra webs reales.

### Versión 0.77 — Cadena de certificados ✅

- **Comprobación de la cadena**: Bega guarda toda la cadena que manda el servidor (hasta 4 certificados) y comprueba tres cosas:
  - que cada certificado esté **firmado de verdad por el siguiente**;
  - que los de en medio sean **autoridades** (CA);
  - que **todos estén en sus fechas**.
- Si algo no cuadra, la web no se abre: aparece «La cadena de certificados no cuadra» con el motivo. Lo mismo vale para las descargas y las imágenes.
- El candado enseña ahora la cadena comprobada (web ← intermedia ← ...).
- Probado con una intermedia falsa: mismo nombre que la buena pero otra clave. Bega la rechaza y la buena sigue funcionando.

### Versión 0.78 — Raíces de confianza ✅

- **Autoridades raíz de confianza** incluidas en el sistema (`roots.c`): las del almacén de Mozilla con claves RSA o EC P-256/P-384, como ISRG (Let's Encrypt), Google Trust Services, DigiCert, GlobalSign, Amazon, Sectigo y Microsoft. *(Corregido en la 0.79: la lista de la 0.78 incluía por error 4 certificados del equipo donde se compiló, que no son raíces públicas. Usa la 0.79 o posterior.)*
- La cadena se sigue **hasta una raíz**. Lo que el servidor mande de más por encima (raíces viejas, firmas cruzadas caducadas) no cuenta, para no romper webs bien configuradas.
- **Raíces propias**: los certificados (.crt, .der o .pem) que pongas en `~/.raices` cuentan como de confianza. Sirve para tu propia autoridad o para pruebas.
- **Candado de tres colores**:
  - verde: verificada por una raíz;
  - ámbar: cifrada, pero sin verificar;
  - rojo: sin cifrar.
  Al pulsarlo dice quién la verifica.
- Probado con una raíz de pruebas en `~/.raices` (cadena web ← intermedia P-384 ← raíz RSA).
- La interfaz se enlaza sin símbolos de depuración (`-s`): la imagen ocupa unos 280 KB menos.

### Versión 0.79 — Aviso de web sin verificar y panel del certificado ✅

- **Aviso antes de abrir una web sin verificar**: si ninguna autoridad raíz respalda el certificado, Bega Web enseña «No se puede verificar esta web» con el motivo. Desde ahí puedes volver o pulsar «Continuar de todos modos (no recomendado)», que vale para esa web hasta apagar.
- **Panel del certificado**: al pulsar el candado sale un panel con:
  - para qué web es y quién lo emitió;
  - las fechas de validez;
  - el tipo de clave (p. ej. ECDSA P-256 o RSA 2048) y si la firma del saludo está comprobada;
  - la cadena completa y la raíz que la respalda.
- **Corrección importante**: la lista de raíces de la 0.78 incluía por error 4 certificados del equipo donde se compiló, que no son raíces públicas. Ahora `roots.c` sale solo del almacén de Mozilla: 116 raíces.
- La imagen ocupa unos 500 KB menos: interfaz sin símbolos y QuickJS compilado para ocupar poco.
- El título de la pestaña ya no se queda con el de la página anterior cuando la nueva no tiene título.

### Resumen de 0.61 a 0.80

- **Seguridad de la web, hecha desde cero**:
  - criptografía propia: SHA-384/512, números grandes, RSA (PKCS#1 y PSS) y ECDSA (P-256 y P-384);
  - TLS 1.3 comprueba el **CertificateVerify** y la **cadena completa** hasta una de las **116 raíces de Mozilla** (o las tuyas en `~/.raices`);
  - candado de colores, panel del certificado y página de aviso para las webs sin verificar.
- **Apps nuevas o renovadas**:
  - **Notas** (app nueva);
  - **Calculadora** con historial;
  - **Reloj** con vueltas y alarmas;
  - **Monitor** con gráfica por núcleo y apps abiertas;
  - **Música** con favoritas;
  - **Agenda** con vista de semana y avisos previos;
  - **Archivos** con copiar, pegar y ordenar;
  - **Editor** con reemplazar, ir a línea y cierre automático de paréntesis.
- **Terminal**: `buscar`, `contar`, `primeras`/`ultimas`, `ordenar`, `editar`, `!!` / `!N` y `abrir` por nombre.
- **Mei**: «a las HH:MM», resumen del día, «¿qué tengo mañana?» y citas cada semana.
- **Sistema**:
  - captura de una zona;
  - Ajustes → Almacenamiento (qué ocupa cada carpeta y vaciar la Papelera);
  - ajustes con nombre en `~/.ajustes`;
  - imagen unos 500 KB más pequeña.

### Versión 0.80 — Privacidad: certificados de las webs ✅

- **Ajustes → Privacidad → Certificados de las webs**: cuántas autoridades raíz hay (116 de serie, más las tuyas de `~/.raices`), qué webs has abierto sin verificar en esta sesión y un botón para **olvidarlas**: la próxima vez volverá a salir el aviso.
- README: resumen de todo lo que trajeron las versiones 0.61 a 0.80.

### Versión 0.81 — Bega Web: buscar en la página ✅

- **Buscar en la página** (Ctrl+F) en Bega Web:
  - escribe y la página salta a la primera coincidencia, resaltada en amarillo;
  - Intro va a la siguiente y Mayús+Intro a la anterior, dando la vuelta al llegar al final;
  - dice cuántas veces aparece y Esc cierra.
- La búsqueda no distingue mayúsculas y se cierra sola al cambiar de página.

### Versión 0.82 — Selector de ventanas (Alt+Tab) ✅

- **Selector de ventanas**: con **Alt+Tab** (o Ctrl+Tab si la app no lo usa para sus pestañas) aparece en el centro una tira con los iconos grandes de las ventanas abiertas, ordenadas de la última usada a la primera.
- Cada Tab avanza (Mayús+Tab retrocede); al soltar Alt se va a esa ventana, y si estaba minimizada vuelve. Esc cancela.
- La Bienvenida y Ajustes → Escritorio enseñan el atajo nuevo.

### Versión 0.83 — Mei: conversiones y porcentajes ✅

- **Mei convierte unidades**: «¿cuántas libras son 3 kilos?», «1,5 km en millas», «3 horas en minutos», «2 GB a MB». Entiende longitud, peso, volumen, tiempo, datos y temperatura («100 grados fahrenheit en celsius»).
- **Porcentajes**: «el 20 por ciento de 80» o «20% de 80». Antes el % se tomaba como resto de una división.
- Acepta decimales con coma o punto y responde con el formato español (1.234,5).

### Versión 0.84 — Papelera: restaurar ✅

- **Restaurar desde la Papelera**: al tirar algo, Bega apunta de qué carpeta venía (en `~/.papelera`). Dentro de la Papelera, el botón «Renombrar» pasa a ser **«Restaurar»** y devuelve lo elegido a su sitio.
- Si la carpeta de origen ya no existe, va a tu carpeta personal; si ya hay algo con ese nombre, se restaura como «nombre (restaurado)».
- Se quita sola la marca «(1234)» que se pone para no repetir nombres dentro de la Papelera.

### Versión 0.85 — Terminal: tuberías y redirección ✅

- **Tuberías en la Terminal**: la salida de una orden pasa por uno o varios filtros, como `ls | ordenar -r`, `cat notas.txt | buscar compra | contar` o `historial | ultimas 5`.
- Filtros: `ordenar [-r]`, `contar`, `buscar <texto>`, `primeras [n]` y `ultimas [n]` (también en inglés: sort, wc, grep, head, tail).
- **Redirección para cualquier orden**: `ls -l > lista.txt`, o `>>` para añadir al final.
- Dentro de una tubería, `ls` saca un nombre por línea.
- **Teclado**: Alt/Opción + tecla escribe los mismos símbolos que AltGr (en el Mac, Opción+1 es «|» y Opción+2 «@»).

### Versión 0.86 — Solitario ✅

- **Solitario** nuevo en la Tienda: el Klondike de siempre, robando de una en una, sobre un tapete verde con cartas y palos dibujados a mano.
- Un clic elige una carta (o una escalera) y otro clic la pone donde quieras. Si pulsas otra vez la misma carta, se va sola a su montón de palo.
- Cuenta los movimientos y te avisa al ganar con el tiempo que has tardado; N empieza otra partida.
- Se instala desde la Tienda o diciéndole a Mei «instala solitario». Tiene su propio icono.

### Versión 0.87 — Pantalla de bloqueo con avisos y música ✅

La pantalla de bloqueo ya no es solo una contraseña:

- **Notificaciones mientras no estabas**: si llega algo con el equipo bloqueado (un recordatorio de Mei, un aviso de la Agenda…), aparece abajo a la izquierda con la hora («ahora», «3 min»). Se ven las tres últimas y el total.
- **Música en la pantalla de bloqueo**: si hay una canción sonando o en pausa, una tarjeta con el nombre, la barra de progreso y los botones ⏯ y ⏭, sin tener que desbloquear.
- **La sesión sigue viva bloqueada**: antes, con el equipo bloqueado, los recordatorios de Mei, los avisos de la Agenda y el paso a la siguiente canción esperaban a que entraras. Ahora siguen funcionando.

### Versión 0.88 — Apps recientes en el buscador ✅

- **Apps recientes en el buscador**: al abrir el buscador (Ctrl+Espacio o la tecla de Bega) sin escribir nada, arriba salen las cinco últimas apps que has abierto, la más nueva primero, marcadas como «Reciente». Intro abre la primera: volver a lo de antes es Ctrl+Espacio, Intro.
- Se guardan por usuario en `~/.ajustes`, así que cada persona ve las suyas.

### Versión 0.89 — Fotos ✅

Nueva app **Fotos** (viene instalada, icono del marco con la montaña):

- **Cuadrícula** con todas las imágenes de tu carpeta personal (PNG, JPEG, GIF y BMP, hasta 4 carpetas de profundidad), las más nuevas primero. Las miniaturas se recortan al cuadrado y se van haciendo poco a poco sin bloquear la ventana.
- **Vista grande**: clic en una foto. Flechas ← → (o tocar los lados) para pasar, Esc para volver, nombre, posición y tamaño arriba.
- **Pase de fotos**: botón o tecla P, una cada 4 segundos.
- **Usar como fondo** y **Ver en Archivos** desde la propia foto.
- Mei la abre con «abre fotos» y la Terminal con `abrir fotos`.

### Versión 0.90 — Accesibilidad ✅

Nueva pestaña **Ajustes ▸ Accesibilidad**, con tres interruptores:

- **Alto contraste**: los textos secundarios y las pistas pasan a casi blanco (o casi negro en el tema claro) y los bordes se marcan más. Funciona con los dos temas y con cualquier color de acento.
- **Menos movimiento**: sin animaciones; el buscador, los menús y las ventanas aparecen al momento.
- **Cursor grande**: el puntero al doble de tamaño.

Se guardan por usuario en `~/.ajustes`. Mei también los cambia: «activa el alto contraste», «quita las animaciones», «pon el cursor grande».

### Versión 0.91 — Mei recuerda cosas de ti ✅

**Mei recuerda cosas de ti** (solo en tu equipo, en `~/.mei-recuerdos`, por usuario):

- «**Recuerda que** mi color favorito es el verde» → lo guarda (hasta 20 cosas; si se llena, se va la más vieja).
- «**¿Cuál es mi color favorito?**», «¿cómo se llama mi perro?» → busca en lo que le contaste y te lo dice.
- «**Llámame** Arni» → te saluda con ese nombre.
- «**¿Qué sabes de mí?**» → todo lo que tiene guardado.
- «**Olvida** lo del perro» u «olvida todo» → lo borra.

Además, el texto ya dibuja bien la tipografía que la fuente no tenía: los puntos suspensivos «…» salen como tres puntos (antes «?»), y las rayas y comillas tipográficas como «-», «'» y «"». Se nota en Mei, en Notas y en las webs.

### Versión 0.92 — Menú del clic derecho ✅

**Clic derecho** con menú, como en cualquier escritorio:

- **En el escritorio**: Nueva nota (abre Notas con una nota en blanco), Abrir Terminal, Captura de una zona, Buscar o preguntar a Mei, Cambiar el fondo y Bloquear.
- **En la barra de título de una ventana**: Minimizar, Pantalla completa (o volver), Mitad izquierda, Mitad derecha y Cerrar.
- Se resalta al pasar el ratón, se coloca solo para no salirse de la pantalla, y se cierra con Esc o con un clic fuera.

### Versión 0.93 — Bienvenida al día ✅

La guía de **Bienvenida** se pone al día con todo lo nuevo (ahora son 8 pasos):

- **Busca y pregunta**: apps recientes en el buscador y conversiones de unidades con Mei.
- **Mei te conoce** (paso nuevo): «recuerda que…», «¿qué sabes de mí?», «llámame…», «olvida todo».
- **Ventanas y escritorios**: Alt+Tab y el menú del clic derecho.
- **Navega por internet**: buscar en la página (Ctrl+F) y qué significa el candado verde ahora que Bega comprueba los certificados hasta una raíz de confianza.
- **Tus fotos y tus cosas**: la app Fotos, la Papelera que restaura y el Solitario.
- **A tu gusto**: Accesibilidad.
- **Para curiosos** (paso nuevo): tuberías en la Terminal, el Monitor por núcleos y la pantalla de bloqueo con avisos y música.

Se abre sola la primera vez que entras; luego, desde el buscador («Bienvenida») o con `abrir bienvenida` en la Terminal.

### Versión 0.94 — Archivos ocultos, escondidos ✅

Pulido de **archivos ocultos**:

- **Archivos** ya no enseña los archivos internos que empiezan por punto (`.ajustes`, `.bienvenida`, `.mei-recuerdos`, `.favoritas`…), que solo hacían ruido. **Ctrl+H** los enseña o los esconde, y el panel lateral lo recuerda.
- En la **Terminal**, `ls` también los esconde; `ls -a` los enseña y se puede combinar: `ls -la`.

### Versión 0.95 — Fondo dinámico ✅

Nuevo **fondo dinámico** (Ajustes ▸ Apariencia ▸ «Dinámico»): el resplandor del escritorio sigue al cielo a lo largo del día.

- **Noche** (hasta las 5:00 y desde las 21:30): azul índigo profundo.
- **Amanecer** (hacia las 7:00): tonos ámbar cálidos.
- **Día** (10:00 a 17:00): azul.
- **Atardecer** (hacia las 19:30): rosa y granate.
- Entre medias pasa de uno a otro poco a poco; se recalcula cada 10 minutos, también en la pantalla de inicio.

Mei también lo pone: «pon el fondo dinámico».

### Versión 0.96 — Pulido: Mei no te quita el foco ✅

Primera versión de **pulido** antes de la 1.0. He pasado una batería de pruebas (30 preguntas seguidas a Mei, abrir y cerrar las 15 apps desde el buscador, Alt+Tab, bloquear y volver a entrar) y un análisis del código con todos los avisos del compilador activados.

- **Mei ya no te quita el foco con la música**: antes, «pon música» o «siguiente» abrían la ventana de Música encima de Mei y lo siguiente que escribías se perdía. Ahora Música se abre detrás y Mei sigue delante; si no hay canciones, la ventana ni se queda abierta.
- **Arreglado un cierre de la interfaz** en Ajustes ▸ Apariencia (se leía fuera de la lista de fondos; lo encontré probando la 0.95 antes de publicarla y ya salió arreglado, pero lo dejo apuntado aquí).
- Tras las pruebas: ningún cierre inesperado en el registro del sistema.

### Versión 0.97 — Pulido: instalar con Mei ✅

Segunda versión de **pulido**. Esta vez he probado el **tema claro** en todas las apps y los **cinco juegos** de la Tienda (instalarlos con Mei, abrirlos desde el buscador y jugar un poco con el teclado).

- **Instalar con Mei ya no te saca de la conversación**: antes, «instala la serpiente» abría el juego encima de Mei y lo siguiente que escribías iba al juego (y movía la serpiente). Ahora se instala, aparece en el dock y Mei te dice «Dime "abre Serpiente" para jugar».
- Tema claro revisado en Ajustes, Archivos, Notas, Agenda y Reloj: todo legible.
- Ningún cierre inesperado en el registro tras las pruebas.

### Versión 0.98 — Pulido: instalar desde el buscador ✅

Tercera versión de **pulido**, a partir de un fallo de las pruebas de la 0.97:

- **El buscador ofrece instalar lo que aún no tienes**: si escribes «bloq» y Bloques no está instalado, el primer resultado es «**Instalar Bloques**» (marcado como «Tienda»); Intro lo instala, lo pone en el dock y lo abre. Funciona con los cinco juegos de la Tienda.
- Con eso se arregla una trampa: antes, al escribir el nombre de un juego sin instalar, el primer resultado podía ser «Bloquear la sesión», y con Intro se bloqueaba la pantalla por sorpresa. Ahora los comandos del sistema van detrás de las apps.

### Versión 0.99 — Candidata a 1.0 ✅

**Candidata a 1.0.** Última ronda de detalles visuales y una prueba completa (arranque, inicio de sesión, capturas, Fotos, Ajustes, buscador, bloqueo) sin ningún cierre inesperado.

- **Esquinas redondeadas** en las miniaturas de Fotos y en la muestra del fondo «Dinámico» de Ajustes (antes eran cuadradas y desentonaban con el resto). Hay una función nueva en la librería gráfica, `round_corners`, que redondea cualquier cosa ya pintada con un borde suavizado.
- Todo lo de la 0.87 a la 0.98, comprobado de nuevo en esta imagen.

### Versión 1.0 — Bega OS 1.0 ✅

**La primera versión completa.** Después de 99 versiones, Bega pasa a la 1.0: el sistema, el escritorio y las apps de arriba, todo probado junto en una misma imagen.

- Arriba del todo de este README hay un resumen nuevo, **«Bega OS 1.0 de un vistazo»**, con lo que hace, cómo está hecho y lo que aún no hace.
- La versión que enseñan la pantalla de inicio, «Acerca de Bega» y el arranque pasa a ser **1.0**.
- Esta imagen es la 0.99 confirmada: no hay cambios de código desde la candidata más allá del número de versión, para que la 1.0 sea exactamente lo que se probó.

### Resumen de 0.81 a 1.0

- **Navegador**: buscar en la página (Ctrl+F).
- **Escritorio**: Alt+Tab, menú del clic derecho, pantalla de bloqueo con avisos y música, buscador con apps recientes y con «Instalar…» para los juegos, fondo dinámico.
- **Apps nuevas**: Solitario y **Fotos**.
- **Mei**: conversiones de unidades y porcentajes, recuerda cosas de ti («recuerda que…», «¿qué sabes de mí?»), y ya no te quita el foco al poner música o instalar juegos.
- **Archivos**: Papelera que restaura, archivos ocultos escondidos (Ctrl+H, `ls -a`).
- **Terminal**: tuberías (`|`) y redirección (`>`, `>>`).
- **Accesibilidad**: alto contraste, menos movimiento y cursor grande.
- **Pulido**: guía de Bienvenida al día, tipografía «…» y comillas bien dibujadas, esquinas redondeadas, y una ronda de pruebas que cazó y arregló un cierre de la interfaz y dos sitios donde se perdía lo que escribías.

### Versión 1.0.1 — Arreglo: no quedan conexiones libres ✅

**Arreglo: «Sin conexión — No quedan conexiones libres»** al navegar un rato con Bega Web.

- **Por qué pasaba**: el núcleo solo admitía **8 conexiones** a la vez, y el navegador guardaba hasta **8 conexiones de reserva** abiertas para reutilizarlas (y no repetir el saludo cifrado con la misma web). Tras visitar unas cuantas webs, la reserva ocupaba todos los huecos y la siguiente página ya no podía conectar.
- **Ahora**:
  - el núcleo admite **32 conexiones**;
  - la reserva baja a 4 y, si hace falta un hueco, **suelta primero las conexiones de reserva** (las viejas o cortadas y, si no basta, la más antigua) y reintenta, en lugar de fallar;
  - si una conexión lleva más de 2 minutos sin que nadie la use (por ejemplo, porque la interfaz se cayó y se volvió a levantar), el núcleo la recupera cuando se llena.
- Probado: 15 webs seguidas en pestañas nuevas y la última (arnauserver.me) carga bien.

### Versión 1.0.2 — WebP, YouTube y maquetación ✅

**Imágenes WebP, YouTube y mejor maquetación en Bega Web.**

- **Imágenes WebP**: Bega ya lee el formato WebP (el que usan casi todas las webs modernas), con un decodificador escrito desde cero: con pérdida (VP8), sin pérdida (VP8L), con transparencia y el primer fotograma de los animados. Probado con más de 200 imágenes: sale idéntico píxel a píxel a la librería oficial. También vale para Fotos y el fondo de pantalla.
- **YouTube vuelve a abrir**: el certificado de Google trae más de 100 nombres y Bega solo miraba los 12 primeros, así que youtube.com salía como «certificado de otra web». Ahora se comprueban todos.
- **Vista de YouTube nueva**: barra con logo y buscador, temas, cuadrícula de miniaturas con duración, y ficha de cada vídeo con descripción. Sin anuncios ni rastreadores.
- **Carga más rápida**: las imágenes que se ven en pantalla se descargan primero; las de más abajo, después.
- **Maquetación más fiel a Chrome**:
  - rejillas de hasta 24 columnas (la portada de la BBC sale a 3 columnas, como debe);
  - `justify-items` y `justify-self` en rejillas;
  - esquinas redondeadas distintas en cada esquina (`border-radius: 0 40px 40px 0`);
  - los elementos posicionados se tratan como bloques (fondos de etiquetas encima de fotos);
  - los botones centran su texto en vertical;
  - arreglado el fondo con degradado que salía como barras naranjas en algunas webs;
  - `font`, `background`, `background-size`, `:is()/:not()` vacíos, tablas (`cellspacing`, `cellpadding`, `border-spacing`) y modo «quirks» de páginas antiguas.

### Versión 1.0.3 — Fotos y estilos en páginas largas ✅

**Las fotos de las páginas largas ya cargan todas, y más rápido.**

- **Fotos que no salían**: Bega guardaba cada foto a su tamaño original y tenía un límite de 200 MB por página. Una portada con 80 fotos de 1600×900 pasaba de 450 MB y las últimas se quedaban en blanco. Ahora cada foto se guarda al tamaño al que se ve en pantalla (reducida con media, sin dientes de sierra).
- **Descargas más ligeras**: si la web ofrece varias versiones de una foto (`srcset` y `sizes`), Bega baja la del tamaño justo en vez de la grande. En webs como arnauserver.me, unas 10 veces menos datos.
- **Estilos que se perdían**: si el servidor cortaba la conexión a mitad de un CSS, Bega lo daba por bueno y la parte final de la página salía sin estilo (enlaces azules, letra Times). Ahora una descarga incompleta cuenta como fallo y se reintenta: hasta 3 veces las hojas de estilo y 2 las imágenes.

### Versión 1.1 — Vídeo H.264 y audio AAC propios ✅

**Vídeo de verdad: decodificador H.264 completo y audio AAC, escritos desde cero.**

- **H.264 propio** (`user/ext/avc*.c`): perfiles Baseline, Main y High (CAVLC y CABAC, fotogramas B con modo direct espacial y temporal, transformada 8x8, matrices de escala, predicción ponderada explícita e implícita, varias rebanadas y hasta 16 referencias). Sustituye a h264bsd, que solo entendía Baseline, así que ya se ven casi todos los MP4 de la web, que suelen ser High.
  - Probado contra ffmpeg con 30 vídeos de x264 de todos los perfiles y opciones, hasta 1080p: idéntico píxel a píxel.
  - En 1080p va a unos 20 fotogramas por segundo en un solo núcleo, sin ensamblador.
- **Audio AAC propio** (`user/ext/aac.c`): AAC-LC con estéreo M/S y de intensidad, ruido (PNS), TNS y ventanas cortas. Idéntico a ffmpeg salvo redondeo (1/32768).
- **Los MP4 suenan**: el reproductor de Bega Web lee la pista de sonido, la decodifica y sincroniza las imágenes con el reloj de la tarjeta de sonido.
- **Lector de MP4 nuevo**: entiende también los MP4 por fragmentos (los del streaming), las listas de edición y el orden de presentación con fotogramas B. Es la base para Media Source Extensions, el siguiente paso hacia YouTube.

### Versión 1.2 — MSE: vídeo por streaming y el reproductor de YouTube ✅

- **Vídeo por streaming (MSE) propio**: `MediaSource`, `SourceBuffer` y `<video>` con su API completa (tiempo, pausa, saltos, esperas, eventos `playing`/`waiting`/`seeked`/`ended`...). Los trozos de MP4 que mete la página van al lector de MP4, al decodificador H.264 y al AAC de Bega; el sonido manda el reloj y la imagen espera si faltan datos. Cambios de calidad a mitad de vídeo y quitar lo ya visto (`remove`) incluidos.
- **Red binaria en JavaScript**: `fetch`/`XMLHttpRequest` reciben y envían bytes (`arrayBuffer`, `Blob`, `response.body`, cuerpos gzip o protobuf), con `Request`, `AbortController`/`AbortSignal`, `MessageChannel` y `postMessage`.
- **Scripts añadidos por la página** (`createElement('script')`): se descargan y se ejecutan, como hacen YouTube y muchas webs para cargar sus módulos.
- **Reproductor oficial de YouTube**: en la vista de un vídeo, al pulsar la miniatura se abre el reproductor de YouTube (`/embed`) y Bega lo ejecuta como un navegador. Bega Web se identifica ante YouTube con la cabecera `Referer` de app de escritorio (`https://io.github.arnaubaeza3.bega/`), como pide YouTube en sus requisitos. El reproductor ya arranca, pide el vídeo y abre el MediaSource de Bega; que YouTube sirva el vídeo depende de su servidor (en la red de pruebas lo rechazó, igual que a Chrome).
- Errores de promesas sin capturar y mensajes de la consola de las webs van al registro del sistema.

### Versión 1.3 — El reproductor de YouTube se ve en Bega ✅

- **El reproductor de YouTube ya se ve en Bega**: título, botón de reproducir, barra de progreso, tiempo y logotipo, dibujados por el propio reproductor de YouTube. Pulsarlo arranca la reproducción con el MediaSource de Bega.
- **IndexedDB** (en memoria): bases de datos, almacenes, índices, cursores, rangos de claves y transacciones. YouTube y muchas webs lo necesitan para arrancar su interfaz.
- **Cache API** (`caches.open`, `match`, `put`...), **ResizeObserver** de verdad (avisa con el tamaño del elemento) y **Intl** (números, fechas, plurales, tiempo relativo, listas, comparación de texto).
- `innerWidth`/`innerHeight` y `matchMedia` usan el tamaño real de la ventana de Bega Web; `getBoundingClientRect` y compañía dan medidas aproximadas útiles.
- Bega Render: el `overflow` de `<html>` ya no recorta la página (es el de la ventana), `color: currentColor` hereda el color del padre, y un `<video>` sin vídeo todavía (como el de YouTube antes de cargar) es transparente.
- Corregido: en `::before`/`::after` las propiedades de letra se aplicaban dos veces.
- Más tiempo para los scripts grandes (el reproductor de YouTube pesa ~2 MB) antes de cortarlos.

### Versión 1.4 — Barra de direcciones, reproductor de YouTube y consola ✅

- **Barra de direcciones editable**: al pulsarla sale la dirección actual seleccionada (escribir la sustituye) y se puede mover el cursor con ← →, Inicio, Fin, borrar con Retroceso y Supr, como en Chrome.
- **Reproductor de YouTube completo a la vista**: miniatura del vídeo, título, botón rojo, compartir y «Ver en YouTube». Los iconos SVG heredan el `fill` del HTML que los contiene (`fill: currentcolor`) y un `fill=""` vacío ya no los vuelve invisibles.
- **El clic en un vídeo de la página llega a su JavaScript**: los reproductores por streaming (YouTube) reciben el clic en vez del aviso «Este vídeo no tiene una dirección que Bega pueda abrir».
- **Consola de la página**: pulsando «JS … · N errores» en la barra se abre un panel con lo último que ha escrito la web (errores en rojo).
- **YouTube: botón «Iniciar sesión»** arriba a la derecha, que abre el inicio de sesión de Google.
- Bega Render: el fondo de los elementos en línea (`<code>`, `<mark>`, etiquetas…) se pinta debajo del texto; antes lo tapaba y se veían cajas vacías.

### Versión 1.5 — YouTube: peticiones arregladas y menos tirones ✅

- **Arreglado el error `manifest.net.connect` de YouTube**: las peticiones de la página con muchas cabeceras (las de YouTube llevan `x-goog-visitor-id` y otras) se cortaban a 600 caracteres a mitad de una cabecera y el servidor respondía «400 Bad Request». Ahora caben 4 KB y nunca se parte una cabecera.
- **Direcciones largas**: las de los vídeos (`googlevideo.com/videoplayback?...`) pasan de 1.000 caracteres y se cortaban a 400. Ahora llegan enteras (hasta 4 KB), también en las redirecciones.
- **Respuestas sin cuerpo** (204, 304): se dan por terminadas al llegar las cabeceras; antes se esperaba al cierre de la conexión y se acababan dando por fallidas.
- **4 peticiones a la vez** desde el JavaScript de la página (antes, de una en una: una lenta bloqueaba a todas).
- **Menos tirones con páginas pesadas**: los temporizadores de la página se ejecutan como mucho ~12 ms por fotograma y, si volver a maquetar la página es lento, se espera más entre una vez y la siguiente.
- El registro del sistema anota cada petición de la página (`net: POST 200 ...`) y, si falla, el principio de la respuesta.

### Versión 1.6 — Bega OS 1.6 — Adiós a «undefined» y botón de maximizar ✅

- **Páginas en blanco con «undefined»**: después de un rato con YouTube, la memoria de la interfaz se quedaba troceada (los trozos de vídeo de varios MB, una vez liberados, no se volvían a aprovechar) y al final el navegador no podía ni pasar la página a HTML: salía «undefined» en YouTube, Google y todo lo demás. Ahora la memoria libre se junta y se parte según haga falta, y si algún día vuelve a fallar se queda la versión anterior de la página y el motivo aparece en la consola.
- **Imágenes que no salían** (las portadas del blog, por ejemplo): misma causa; ya se ven.
- **Más memoria para la interfaz** si el ordenador la tiene: hasta la mitad de la RAM (máx. 1,5 GB, mínimo 448 MB). El JavaScript de una página puede usar hasta 320 MB.
- **Botón de maximizar** en todas las ventanas, entre minimizar y cerrar. Con la ventana maximizada cambia a «restaurar». El doble clic en la barra sigue funcionando.
- Texto de la página más robusto: nodos de texto creados sin contenido (`new Text()`) ya no rompen nada.

### Versión 1.7 — Bega OS 1.7 — YouTube con reproductor en la página, ratón de verdad y autocompletar ✅

- **YouTube como en YouTube**: la página del vídeo lleva el reproductor oficial dentro, en pequeño, con el título, el canal, la descripción y una columna de **vídeos relacionados** a la derecha. Para verlo en grande, el botón de pantalla completa del propio reproductor (Esc para salir).
- **Inicio de YouTube con contenido**: «Vistos recientemente» y «Recomendados» a partir de lo último que has visto (y lo que traiga la portada de YouTube, si trae algo).
- **Marcos (iframes) en las vistas de Bega**: Bega une la página del marco con la de fuera y su JavaScript la ve como si fuera su propia ventana.
- **El JavaScript ve la maquetación real**: `getBoundingClientRect`, `offsetWidth`, `ResizeObserver`, `elementFromPoint`... devuelven las medidas que Bega ha calculado (antes eran estimaciones). Esto ayuda a todas las webs, no solo a YouTube.
- **Ratón de verdad para las webs**: el clic va al elemento exacto bajo el puntero y sube por sus padres; hay `mousemove`, `mouseover`, `mouseenter`/`mouseleave` y `pointer*`. Los controles del reproductor aparecen al mover el ratón por encima.
- **Pantalla completa** (`requestFullscreen`): el elemento ocupa toda la ventana y la ventana se maximiza; Esc para salir.
- **Autocompletar en la barra de direcciones**, como Chrome: completa lo que ya has visitado (seleccionado, → o Intro para aceptarlo, ⌫ para quitarlo) y muestra hasta 6 sugerencias de tu historial y tus marcadores (↑/↓ para elegir).

### Versión 1.8 — Bega OS 1.8 — Fluidez I: hilos, vídeo en otro procesador, 144 Hz y Twitch ✅

- **Hilos**: el núcleo deja que un programa use varios procesadores a la vez (`SYS_THREAD`: misma memoria, distintos núcleos). Si un hilo falla, cae todo el programa y el guardián lo relanza, como antes.
- **El vídeo se decodifica en otro procesador**: la imagen de YouTube (H.264) ya no se decodifica en el mismo hilo que mueve el ratón y las ventanas. La interfaz solo copia la última imagen y redibuja únicamente el recuadro del vídeo (antes, la página entera 60 veces por segundo).
- **Calidad máxima 720p a 30 imágenes por segundo**: Bega se lo dice a las webs (`isTypeSupported`, `mediaCapabilities`), así YouTube no manda 1080p o 60 fps, que costaban el doble.
- **La interfaz a 144 Hz** (antes 60): un fotograma cada 6,9 ms cuando hay movimiento.
- **Scripts de 6 en 6**: las webs con muchos JavaScript (Twitch tiene 119) los descargan a la vez y se ejecutan en orden, en trozos cortos para no frenar el sistema.
- **Twitch funciona**: hojas de estilo que el JavaScript rellena con `insertRule` (styled-components, emotion…), `document.styleSheets`, `adoptedStyleSheets`, `Path2D`, y `WebSocket`/`Worker` que avisan de que aún no están (en vez de romper la página).
- **Arreglos de diseño que ayudan a muchas webs**: alturas en % dentro de un flex en columna (`html, body, #root { display:flex; height:100% }`, muy común), y el truco «light-dark» de lightningcss (`--x: initial`).
- `<img>` avisa con `load` al JavaScript (logos y miniaturas que esperaban a cargar para verse).
- YouTube: el reproductor dentro de la página manda siempre la cabecera que pide YouTube (arreglado el «Error 153» cuando YouTube pide un captcha antes).

### Versión 1.9 — Bega OS 1.9 — Fluidez II: el navegador en su propio hilo ✅

- **El navegador va en su propio hilo**: cargar páginas, ejecutar su JavaScript, maquetar, decodificar imágenes y mover el vídeo lo hace ahora un hilo aparte, en otro procesador. La interfaz (ratón, ventanas, dock, animaciones) ya no espera a la web.
- Si el navegador está ocupado (un script enorme o una maquetación grande), su ventana enseña la última imagen de la página y **los clics, las teclas y la rueda se guardan** y se le pasan en cuanto termina: no se pierde nada.
- Seguridad entre hilos: los archivos (escribir, crear, guardar), el sonido y las zonas a redibujar tienen su propio cerrojo.
- JavaScript: `error.stack` acepta cualquier valor, como en Chrome (Twitch y otras webs lo usaban y fallaban).

### Versión 1.10 — Bega OS 1.10 — YouTube: controles propios, inicio con vídeos, canales y listas ✅

- **Controles de vídeo de Bega**: al pasar el ratón por encima de un vídeo por streaming (YouTube y compañía) aparece abajo una barra con reproducir/pausa, el tiempo, la barra de progreso (pulsa para saltar) y pantalla completa. Todo se le pide al JavaScript de la propia web, así YouTube se entera y descarga lo que falte. Así siempre hay controles, aunque los de la web no se vean bien.
- **Inicio de YouTube con vídeos**: si aún no has visto nada, enseña «Para empezar» con vídeos populares; cuando ves vídeos, «Vistos recientemente» y «Recomendados». **Se guarda** en tu carpeta (`.datos-web/.youtube-bega`): al reiniciar Bega sigue ahí.
- **Canales, listas y shorts**: `youtube.com/@canal`, `/channel/...`, `/playlist?list=...`, `/feed/...` y `/hashtag/...` se ven como cuadrícula de vídeos; `/shorts/ID` se abre como un vídeo normal.
- Búsquedas: también lee el formato nuevo de YouTube (`lockupViewModel`), por si cambia el de los resultados.

### Versión 1.11 — Redes I ✅

## Bega OS 1.11 — Redes I

**Lo nuevo**
- **Módulos ES de verdad** (`<script type="module">`, `import`, `export`, `import()` dinámico e *import maps*): el navegador descarga todo el árbol de módulos en paralelo y QuickJS los compila como módulos. Con esto arrancan las webs hechas con Vite, TanStack, SvelteKit… como **X (Twitter)**, que ya se ve igual que en Chrome.
- **Web Crypto**: `crypto.subtle.digest` (SHA‑1, SHA‑256, SHA‑384, SHA‑512) y `getRandomValues` correcto para cualquier tipo de array.
- **Instagram** carga su JavaScript entero: URLs `data:` en scripts, imágenes y fondos CSS, `DOMStringMap`, `FormData` completo, `structuredClone` real, `document.fonts`, iteradores de `URLSearchParams`…
- **Formularios** como en Chrome: `form.elements.namedItem`, `requestSubmit()`, `submitter`, métodos y acciones de botón; `<a>` con `pathname`, `host`, `search`… (TikTok, Reddit).
- `navigator.plugins` / `mimeTypes`, `Headers.keys()/values()`, `innerText` sin scripts y con saltos de línea.
- Los errores de JavaScript ahora dicen de qué script vienen.

**Motor de dibujo**
- Selectores con escapes CSS (`.md\:flex`, `.max-w-\[400px\]`): Tailwind 4 ya se aplica bien.
- Consultas `@media` completas: `not`, `only`, `or`, comas, rangos (`width>=768px`, `400px<=width<800px`), `calc()`, `forced-colors`, `pointer`, `hover`… También en `matchMedia`.
- `env(safe-area-inset-*)` y columnas flex que crecen hasta su `min-height`.

**Pendiente para 1.12**: WebSocket (Discord, WhatsApp, chat de Twitch), contenido principal de Twitch, subtítulos de YouTube.

### Versión 1.12 — Redes II ✅

## Bega OS 1.12 — Redes II

**Lo nuevo**
- **WebSocket de verdad** (`ws://` y `wss://` con el TLS propio de Bega): saludo con `Sec-WebSocket-Accept` comprobado, subprotocolos, `Origin` y cookies, mensajes de texto y binarios (`Blob`/`ArrayBuffer`), mensajes partidos en varios trozos, ping/pong y cierre limpio con código y motivo. Es lo que usan Discord, WhatsApp Web y los chats de Twitch.
- **Elementos personalizados** (`customElements.define`, `whenDefined`, `upgrade`) con `connectedCallback`, `disconnectedCallback` y `attributeChangedCallback`, como en Chrome.
- **Shadow DOM**: `attachShadow` real, `<slot>` con nombre y por defecto, `:host` y estilos que se quedan dentro de su componente, `adoptedStyleSheets` en la sombra. Las webs hechas con Lit, Stencil, Polymer o web components se pintan.
- **Clases de verdad para cada etiqueta**: `HTMLDivElement`, `HTMLInputElement`, `HTMLVideoElement` (hereda de `HTMLMediaElement`), `SVGPathElement`… `instanceof` funciona y los parches que algunas webs ponen a una clase ya no rompen las demás.
- `<canvas>` responde como en Chrome (`getContext('2d')`, `measureText`, `getImageData`, `toDataURL`, `OffscreenCanvas`); el dibujo de verdad llega con los gráficos nuevos.
- `<link rel=stylesheet|preload|modulepreload>` añadidos por JS avisan con `load`/`error` (webpack y Vite lo esperan para seguir).
- Expresiones regulares con más de 255 grupos (Discord las usa).
- `Intl.DateTimeFormat()`, `Intl.NumberFormat()` y `Intl.Collator()` sin `new`.
- Los scripts muy grandes (13 MB en Discord) tienen hasta 60 s: el motor web va en su propio hilo y la interfaz no se congela.

**Pendiente**: Discord y WhatsApp Web necesitan **WebAssembly** (nueva versión en el plan). El contenido principal de Twitch espera a su comprobación anti‑bots, que desde la red de pruebas falla.

### Versión 1.13 — WebAssembly ✅

## Bega OS 1.13 — WebAssembly

**Lo nuevo**
- **WebAssembly propio**: un intérprete escrito desde cero para Bega (`user/qjs/wasm.c`, unas 700 líneas). Lee el módulo entero y traduce cada función, la primera vez que se usa, a instrucciones ya decodificadas con los saltos resueltos, así que el bucle no tiene que leer LEB128 ni buscar finales de bloque.
  - Todo el MVP más lo que usan Rust, Emscripten y clang: varios resultados, extensión de signo, conversiones con saturación, memoria en bloque (`memory.copy/fill/init`), tipos de referencia (`funcref`, `externref`, `table.get/set/grow/size/fill`), `return_call`.
  - Trampas como en Chrome (`unreachable`, `divide by zero`, `memory access out of bounds`…) y corte de bucles infinitos.
  - Probado contra Node con programas de prueba (SHA‑256, ordenación, recursión profunda, coma flotante, punteros a función): resultados idénticos, también dentro de Bega.
- **API completa en las páginas**: `WebAssembly.Module`, `Instance`, `Memory` (con `buffer` que se suelta al crecer, como en Chrome), `Table`, `Global`, `validate`, `compile`, `instantiate`, `compileStreaming`, `instantiateStreaming`, `CompileError`, `LinkError`, `RuntimeError`.
- La librería en Rust de Discord (`libdiscore`) ya arranca dentro de Bega.
- `window instanceof Window`, `Cache`/`CacheStorage` reales, y `TextEncoder`/`TextDecoder` UTF‑8 completos (`encodeInto`, `fatal`, emojis y pares sustitutos).

**Pendiente**: SIMD (v128), hilos/atómicos y excepciones de wasm. Discord sigue tardando en pintar la app: es la velocidad del JavaScript (QuickJS), no falta nada.

### Versión 1.14 — Universidad ✅

## Bega OS 1.14 — Universidad

**Lo nuevo**
- **SVG externos**: los logos e iconos en `<img src="….svg">` y en fondos CSS `url(….svg)` ya se dibujan, con el mismo pintor que los `<svg>` de la página, al tamaño en que se ven (nítidos). Incluye las clases de su `<style>` (`.st0{fill:#008539}`, típico de Illustrator).
- **SVG anidados** con su propio `viewBox` (el logo del Campus Virtual y del SSO de la UAB) y clases de `<style>` también en los `<svg>` de la página.
- `background-size` con medidas (`120px 40px`, `calc(…)`), y las `url()` relativas de las hojas de estilo se resuelven con la dirección de la hoja (antes fallaban las imágenes de fondo de muchas webs).
- **Propiedades lógicas** de CSS: `inline-size`, `block-size`, `min-/max-inline-size`, `inset-inline-start`… (usadas en uab.cat).
- `grid-template-areas` minificado (`"logo-uab.eina-dreceres"`): la cabecera de uab.cat queda como en Chrome.
- Elementos flotantes que caben justos ya no saltan de línea por medio píxel.
- **Next.js** (Wuolah y muchas webs): API de tiempos `performance.mark/measure/clearMarks/getEntriesByName`, `meta.content = …`, `select.selectedIndex = …`.
- Los errores de las páginas se ven con su mensaje y su pila (antes salía `{}`).
- Todas las entidades HTML de Latin‑1 y las más comunes (`&agrave;`, `&ccedil;`, `&rarr;`…) en el DOM de JavaScript.

**Probado**: uab.cat, Campus Virtual / SSO de la UAB, Wikipedia y Wuolah, comparados con Chrome.

### Versión 1.15 — Día a día ✅

## Bega OS 1.15 — Día a día

The browser gets much closer to Chrome on everyday sites (Notion, MDN, the UAB site, Wikipedia, BBC, X…).

**JavaScript and web platform**
- Real WebSocket (`ws://` and `wss://`), with ping/pong and proper closing.
- WebAssembly is now also available to the pages' own JS (`WebAssembly.instantiate`, memory, tables, globals).
- Regular expressions with more than 255 groups, `crypto.subtle.digest`, Custom Elements with Shadow DOM and `<slot>`, User Timing, Cache Storage, `TextEncoder.encodeInto`.

**CSS**
- Cascade layers (`@layer`), including nested and dotted names, in the correct order.
- `@scope (…)`.
- `:is()` / `:where()` with lists and combinators.
- `:not(a, b)`, and `:not()` on any part of the selector (it used to fail on ancestors).
- `light-dark()` together with `color-scheme`.
- Grid: named lines and `grid-template-areas` with `.` cells.
- Logical properties (`inset-inline`, `margin-block`, …).
- An invalid variable now falls back to its default, as it does in Chrome.
- Numeric weights (`420`, `500`) and `font: 80px / 80px` with spaces.
- SVG as an image and as a background, at its real size.
- Up to 72 stylesheets per page (Notion uses about 60).

### Versión 1.16 — Gráficos ✅

## Bega OS 1.15 — Día a día

The browser gets much closer to Chrome on everyday sites (Notion, MDN, the UAB site, Wikipedia, BBC, X…).

**JavaScript and web platform**
- Real WebSocket (`ws://` and `wss://`), with ping/pong and proper closing.
- WebAssembly is now also available to the pages' own JS (`WebAssembly.instantiate`, memory, tables, globals).
- Regular expressions with more than 255 groups, `crypto.subtle.digest`, Custom Elements with Shadow DOM and `<slot>`, User Timing, Cache Storage, `TextEncoder.encodeInto`.

**CSS**
- Cascade layers (`@layer`), including nested and dotted names, in the correct order.
- `@scope (…)`.
- `:is()` / `:where()` with lists and combinators.
- `:not(a, b)`, and `:not()` on any part of the selector (it used to fail on ancestors).
- `light-dark()` together with `color-scheme`.
- Grid: named lines and `grid-template-areas` with `.` cells.
- Logical properties (`inset-inline`, `margin-block`, …).
- An invalid variable now falls back to its default, as it does in Chrome.
- Numeric weights (`420`, `500`) and `font: 80px / 80px` with spaces.
- SVG as an image and as a background, at its real size.
- Up to 72 stylesheets per page (Notion uses about 60).

### Versión 1.17 — Animaciones ✅

## Bega OS 1.17 — Animaciones

Spring physics across the desktop: things arrive quickly, overshoot slightly and settle, as on macOS/iOS.

- **Windows open** from 92% size up to full size, with a spring and a fade (they used to slide up 16 px).
- **Minimize**: the window shrinks and flies to its icon in the Dock. **Restore**: it comes back out of the Dock with a spring.
- **Maximize, snap to half or restore**: the window grows or shrinks from its old rectangle to the new one (it used to jump).
- **Desktop switching** (Ctrl+Alt+1…4): the windows of the old desktop slide out and those of the new one slide in.
- **Launcher (Ctrl+Space) and system menu** come in with a spring.
- New shortcut: **Ctrl+Alt+↓** restores a snapped window, or minimizes it if it isn't snapped.
- Animated windows are drawn once into an image of their own and scaled, with rounded corners and a shadow that follows them.
- «Menos movimiento» in Settings still turns every animation off.

### Versión 1.18 — Login y escritorio ✅

## Bega OS 1.18 — Login y escritorio

**New sign-in and lock screen**
- Background: your wallpaper, blurred and darkened with a soft vignette (like frosted glass).
- A large, crisp clock drawn with the vector fonts (124 px), with the date underneath.
- A glass card with a gradient avatar, your name, a pill-shaped password field and a blinking text cursor.
- When the session is locked, it says «Bloqueado · Intro para entrar»; the factory-password hint only appears before the first sign-in.

**Transitions**
- At startup the sign-in screen fades in.
- When you sign in, the screen zooms towards you and fades while the desktop appears underneath.
- When you lock (Ctrl+L or the system menu), the desktop shrinks back and fades, revealing the lock screen.

### Versión 1.19 — Mei estilo Siri ✅

## Bega OS 1.19 — Mei estilo Siri

**A new look**
- An orb of light at the centre (pink, violet, blue and cyan) that breathes when idle, swells when you type, and beats faster while Mei is thinking.
- No more HUD panels: just the orb, your question in small grey type and Mei's answer in large, centred lettering (vector fonts) that types itself out.
- «Escuchando…» / «Pensando…» under the orb.
- A pill-shaped input, «Pregunta a Mei», with a coloured waveform while you type.

**Understands better**
- Ignores filler words: «oye Mei», «por favor», «¿puedes…?», «quiero que…».
- Numbers written as words: «avísame en cinco minutos», «en un cuarto de hora», «en hora y media».
- If you ask something Mei doesn't know (a question with ¿?, or one starting with qué / quién / cómo / cuándo / dónde…), she searches the web and opens the results in Bega Web.
- Shorter, cleaner answers («¿qué sabes hacer?», «gracias»…).

### Versión 1.20 — Estabilidad ✅

## Bega OS 1.20 — Estabilidad

This version is about not breaking. The web renderer and the JavaScript engine were compiled for the PC with AddressSanitizer and UBSan and run against every saved site (26 sites at 3 widths) and against live sites (X, Wikipedia, Notion, UAB, MDN, BBC, YouTube, Instagram, Reddit, Discord, Apple, Wuolah, Spotify, Pinterest…). Fixes:

- **Double free in `Array.prototype.find`** (QuickJS): if a page's script time limit ran out in the middle of a `find`, two values were freed twice and memory got corrupted. It happened on Notion about one run in three; now 0 out of 5.
- **WebAssembly with deep recursion could bring down the browser**: each WASM call used ~1 KB of native stack, and the engine thread had 2 MB. Now:
  - the engine thread has 8 MB;
  - the interpreter measures the stack it uses and, past 4 MB, stops with «Maximum call stack size exceeded» (as Chrome does) instead of crashing;
  - the frame of each call shrank from ~1 KB to ~160 bytes (the parts for host calls and compilation moved into their own functions), so 20,000 nested calls fit.
- **Keys typed while a page was busy could come out of order** («https://» turned into «https/ww/…»): what's waiting in the queue is now always processed first, and the queue grows from 64 to 256 events.
- Undefined behaviour in the WASM LEB128 decoder (signed shifts) and a `memcpy` with a null pointer.
- New: **F6** puts you in the browser's address bar (as in Chrome).
- Soak test: 24 navigations in a row with canvas, images and animations, RAM stable at 13%, no faults.

### Versión 1.21 — Tienda ✅

- **Tienda nueva**: pestañas Destacado, Juegos, Herramientas y De serie, tarjeta destacada, botón «Obtener» con barra de instalación y «Quitar».
- Las apps de serie ahora también se pueden quitar y volver a instalar.
- **Tres en raya** contra el ordenador (imbatible).
- **Pizarra**: dibuja con colores y grosores, goma, borrar y guardar en Imágenes.
- Mei instala y abre apps de la tienda: «instala tres en raya».
- Mei entiende mejor los números dichos con palabras.

### Versión 1.22 — Claro y oscuro automático ✅

- **Tema automático**: oscuro de noche y claro de día. Tú eliges las horas en Ajustes → Apariencia (por defecto, oscuro de 20:00 a 08:00).
- Cambiar de tema ya no es un salto: toda la pantalla se funde suavemente del tema viejo al nuevo.
- Las webs siguen el tema del sistema (`prefers-color-scheme` y `matchMedia`), como en Chrome.
- Mei: «pon el tema automático», «modo oscuro», «modo claro».

### Versión 1.23 — Copias de seguridad ✅

- **App nueva «Copias»**: copias de seguridad de todos tus archivos en el disco, hasta 7, de la más nueva a la más vieja.
- **Copia diaria sola**: si hace más de un día de la última, Bega hace otra y te avisa. Se puede apagar.
- **Recuperar un archivo**: abre una copia, elige el archivo y vuelve a tu carpeta (si ya existe, aparece al lado como «(recuperado)»).
- **Volver a una copia**: deja todo como estaba ese día. Antes, Bega guarda una copia de cómo estaba todo, por si te arrepientes.
- Cada copia lleva su suma de comprobación: una copia dañada nunca se restaura a medias.
- Mei: «haz una copia de seguridad».

### Versión 1.24 — Centro de control y notificaciones ✅

- **Centro de control nuevo** (clic en la hora del dock): casillas grandes de Red (con tu IP), No molestar, Sonido y Luz nocturna.
- Fila de botones redondos: cambiar de escritorio, widgets, tema (oscuro → claro → automático), captura y bloquear.
- **Brillo**: deslizador nuevo que atenúa toda la pantalla (se guarda). Mei: «pon el brillo al 60», «baja el brillo».
- **Avisos agrupados**: los de la misma app se apilan con su número; un clic los despliega, «Mostrar menos» los recoge y la × quita el grupo entero.

### Versión 1.25 — Arranque rápido ✅

- **Arranque mucho más rápido** (medido en máquina virtual): la interfaz pasa de 2,4 s a 0,6 s hasta la pantalla de entrada, y entrar al escritorio, de 0,54 s a 4 ms.
  - El fondo de pantalla se calcula con una tabla y por simetría (de 1,4 s a 8 ms) y no se rehace si no ha cambiado.
  - El fondo desenfocado de la entrada se hace a un cuarto de resolución y solo cuando se va a ver.
  - Los archivos y el búfer del disco piden memoria según la necesitan, en vez de 190 MiB de golpe al arrancar.
- **La sesión se recupera**: al entrar, tus ventanas vuelven a abrirse donde estaban (escritorio, tamaño, encajadas o minimizadas), también después de apagar.
- El menú de arranque espera 1 segundo en vez de 2.

### Versión 2.0 — Pulido final y Novedades ✅

**Bega 2.0** cierra el plan que empezó con la 1.0. Lo de esta versión:
- **Novedades**: al actualizar, Bega enseña en 8 páginas todo lo nuevo desde la 1.0. También con Mei: «¿qué hay de nuevo?».
- La guía de bienvenida habla ya del tema automático, el brillo, la Tienda nueva y las copias.
- README nuevo con el resumen de la 2.0.
- Arreglado: si se abrían las Novedades al entrar, tus ventanas de la sesión anterior no volvían.

Resumen de la 1.1 a la 2.0: navegador con WebAssembly, WebSocket, canvas 2D y CSS moderno, que trabaja en su propio hilo; Mei estilo Siri; animaciones con física de muelle; pantalla de entrada nueva; Tienda nueva; tema automático; centro de control con brillo y avisos agrupados; copias de seguridad; arranque hasta 4 veces más rápido y sesión que se recupera.

### Versión 2.0.1 — TLS 1.2 para el login de Microsoft ✅

- **TLS 1.2 además de TLS 1.3.** Hay webs que aún no hablan TLS 1.3, como el inicio de sesión de Microsoft (login.microsoftonline.com, el que usa el SSO de la UAB). Bega solo ofrecía 1.3 y esas webs cortaban la conexión («Conexión cifrada rechazada»). Ahora, si el servidor no sabe 1.3, Bega habla TLS 1.2:
  - intercambio de claves ECDHE con X25519 y cifrado AES-128-GCM;
  - firmas RSA (PKCS#1 y PSS) y ECDSA, comprobadas con la clave del certificado;
  - *extended master secret* y renegociación segura;
  - protección contra que alguien rebaje la conexión de 1.3 a 1.2 a la fuerza.
- Probado contra servidores que solo hablan TLS 1.2 (con certificado RSA y ECDSA) y contra TLS 1.3, que sigue igual.

### Versión 2.0.2 — Curvas P-256 y P-384 (login de Microsoft) ✅

- **Claves P-256 y P-384 en el saludo cifrado.** El inicio de sesión de Microsoft (el del SSO de la UAB) no usa X25519, la única curva con la que Bega sabía intercambiar claves. Contestaba «pide otro tipo de clave» y Bega se rendía. Ahora:
  - Bega sabe hacer ECDH en P-256 y P-384, con código propio. Comprobado contra la librería de referencia `cryptography`: mismas claves públicas y mismo secreto.
  - En TLS 1.3, cuando el servidor pide otra curva (HelloRetryRequest), Bega manda un segundo saludo con una clave de esa curva y la cookie si la hay, como dice el estándar.
  - En TLS 1.2 también acepta P-256 y P-384.
- Probado contra servidores TLS 1.3 y 1.2 que solo aceptan P-256 o P-384, con certificados RSA y ECDSA, sin fallos de memoria (AddressSanitizer).

### Versión 2.0.3 — Login de Microsoft: sin falso «JavaScript bloqueado» ✅

- **Arreglado: «No se puede iniciar sesión: JavaScript está bloqueado» en el login de Microsoft.** La página de Microsoft lleva una redirección a `/jsdisabled` dentro de `<noscript>`, pensada solo para navegadores sin JavaScript. Bega sí tiene JavaScript, pero seguía esa redirección igualmente. Ahora Bega ignora las `<meta http-equiv="refresh">` que están dentro de `<noscript>`, `<script>` o `<template>`, igual que Chrome. Las redirecciones normales siguen funcionando.

### Versión 2.0.4 — jQuery y conexiones rechazadas (SSO de la UAB) ✅

- **jQuery ya arranca** (SSO de la UAB y muchas webs más). Bega no tenía `document.implementation`, y jQuery lo usa nada más empezar (`createHTMLDocument`). Fallaba, y luego todo lo demás daba «jQuery is not defined» / «$ is not defined». Ahora existen `createHTMLDocument`, `createDocument`, `createDocumentType` y `hasFeature`. Probado con jQuery 3.7.1: arranca, `$.parseHTML` funciona y se añaden elementos.
- **Arreglado «Conexión rechazada: el servidor no acepta la conexión»** al pulsar «Identifícate con tu cuenta UAB». El núcleo empezaba siempre los puertos locales en 49152. Al reiniciar Bega se repetían los mismos puertos que en el arranque anterior, y el servidor o el router aún los recordaban y cortaban la conexión. Ahora:
  - cada conexión usa un puerto al azar que no esté en uso;
  - si el servidor corta el primer paquete, Bega lo reintenta solo, con otro puerto, hasta dos veces.

### Versión 2.0.5 — El login de Microsoft se ve ✅

- **El login de Microsoft ya sale (antes, página en blanco).** Probado con la página real de Microsoft: aparecen «Iniciar sesión», el campo de correo, el de contraseña y «Siguiente». Para eso hicieron falta varias cosas:
  - **`MutationObserver` de verdad.** Antes era un adorno que nunca avisaba, y Knockout (lo que usa Microsoft) espera ese aviso para construir la página. Ahora avisa de hijos añadidos o quitados, atributos y texto, con `subtree`, `attributeFilter` y valores antiguos, en el mismo momento que Chrome.
  - **Eventos a la antigua**: `initEvent`, `initCustomEvent`, `initMouseEvent`, `returnValue`, `cancelBubble`, `srcElement`.
  - **Foco**: `focus()` y `blur()` cambian `document.activeElement` y lanzan `focus`, `blur`, `focusin` y `focusout`.
  - **Cambiar el texto de un nodo** (`texto.data = …`, como hace Knockout) ahora repinta la página.
- **Diseño**:
  - un botón con `width:100%` y `min-width` dentro de una caja que se ajusta a su contenido ya no se sale (el «Siguiente» de Microsoft);
  - una tabla con alto fijo reparte el sobrante entre sus filas, así que `display:table` + `vertical-align:middle` centra en vertical (la caja del login queda en el centro).
- Comprobado: 59 de 60 páginas guardadas se dibujan igual que antes píxel a píxel; la otra mejora. Knockout 3.5, jQuery 3.7 y las pruebas de `MutationObserver` pasan.

### Versión 2.0.6 — Formularios POST de verdad (login de Microsoft) ✅

- **Arreglado «AADSTS900561: The endpoint only accepts POST requests» en el login de Microsoft.** Cuando una página enviaba un formulario desde JavaScript (`form.submit()`), Bega lo mandaba **siempre como GET**, con los campos en la dirección, aunque el formulario dijera `method="post"`. Ahora va como POST de verdad, con los datos en el cuerpo.
- **Formularios POST mucho más grandes**: de 1 KB a 16 KB de datos. Los de Microsoft llevan un `flowToken` largo.
- **Direcciones de hasta 2048 caracteres** (antes se cortaban en 300, y la ruta en 400). Las de los inicios de sesión suelen pasar de 1000.
- **Las peticiones largas por `http://` llegan enteras.** El núcleo acepta 2 KB por envío, y Bega enviaba solo el primer trozo; el resto se perdía y la página se quedaba «Descargando…». Pasaba en el navegador y en `fetch()`.
- Probado en Bega: un `form.submit()` con 4 KB de campos ocultos a una dirección de 921 caracteres llega como POST, completo y sin cortes.

### Versión 2.0.7 — Inicio de sesión de Microsoft y teclado en páginas con JavaScript ✅

- **El inicio de sesión de Microsoft (UAB) ya se ve y se puede usar.** La tarjeta salía en blanco: la página esperaba el aviso de «animación terminada», y Bega, que no hace animaciones CSS, decía que sí las soportaba. Ahora lo dice claro y la página se muestra al momento (pasa en muchas páginas de Microsoft).
- **Escribir en campos de páginas con JavaScript funciona de verdad.** Hasta ahora el texto se quedaba solo en Bega: la página no recibía las teclas ni el valor, y al cambiar cualquier cosa de la página el campo perdía el foco. Ahora cada tecla llega como en Chrome (`keydown`, `keypress`, `input`, `keyup`), la página puede cancelarla, y el foco se mantiene aunque la página se redibuje.
- **Intro en un campo envía el formulario como en Chrome**: pulsa el botón de enviar del formulario, y así la página puede validar antes.
- **Hacer clic dentro de un formulario ya no lo envía.** Un clic en un campo (o en cualquier cosa del formulario que no fuera un botón) lo mandaba vacío, y salía «AADSTS90100: login parameter is empty».
- Aunque la página cancele el clic, el campo recibe el foco, como en Chrome.
- Probado en Bega con la página real de inicio de sesión de la UAB: se ve el formulario, se escribe el correo y «Siguiente» consulta la cuenta a Microsoft.

### Versión 2.0.8 — Caronte (Moodle) y certificados desordenados ✅

- **Caronte (el Moodle de Enginyeria) ya abre.** Su servidor manda su propio certificado dos veces seguidas, y Bega comprobaba la cadena en el orden en que llegaba: «la firma de la cadena no cuadra». Ahora, como los navegadores, busca entre lo que manda el servidor el certificado que de verdad firmó a cada uno, sin fiarse del orden, y se salta repetidos y sobrantes. Admite hasta 8 certificados (antes 4).
- **Moodle funciona con JavaScript.** Tres fallos que lo rompían:
  - Los polyfills de Moodle (core-js) etiquetaban todos los arrays como `HTMLCollection`, porque en Bega `NodeList` y `HTMLCollection` eran el mismo `Array`. RequireJS dejaba de reconocer las listas de módulos y no se cargaba ninguno. Ahora tienen su propio prototipo.
  - Las microtareas del `MutationObserver` usaban el `Promise` global; si un polyfill lo cambia por uno que, a su vez, usa `MutationObserver`, se esperaban el uno al otro para siempre. Ahora van siempre con el `Promise` propio de Bega. También hay `PromiseRejectionEvent`, así core-js no cambia el `Promise`.
  - `DOMParser` con un trozo de HTML devolvía un documento sin `<body>`. Ahora lo mete dentro de `<body>`, como Chrome.
- Nuevas clases `CharacterData` (con `appendData`, `insertData`, `deleteData`…) y `DocumentType`.
- **Arreglado un cierre inesperado del motor de JavaScript**: `WeakMap.has()` o `WeakSet.has()` con un número u otro valor que no es un objeto leía memoria al azar.
- Si una tarea de JavaScript falla, las que vienen detrás se siguen ejecutando.
- Probado en Bega: Caronte se carga entero, con 72 módulos de Moodle y ningún error de JavaScript.

### Versión 2.0.9 — Clics y desplazamiento en Moodle ✅

- **Los clics en Caronte (Moodle) vuelven a funcionar.** Bega le decía a la página que se había pulsado la caja de fuera (el título de la categoría) en vez del enlace de dentro, así que el enlace no se abría. Ahora el clic va a lo que de verdad hay bajo el ratón, aunque sea un enlace en medio de una línea de texto.
- **Lo que hace una página al pulsar ya no se corta a los 2 segundos.** En un ordenador lento, el código de Moodle para un clic se pasaba de tiempo y Bega lo paraba a medias. Ahora un clic o una tecla tienen hasta 10 segundos; pasar el ratón por encima sigue limitado a 2.
- **Las páginas con `html` y `body` a `height: 100%` ya se desplazan hasta el final.** Bega creía que la página medía lo que la ventana (Moodle y muchos temas de Bootstrap), y no dejaba bajar. Ahora cuenta hasta lo más bajo que llega el contenido.
- Probado en Bega: en Caronte, «DEGREE IN ARTIFICIAL INTELLIGENCE» abre la categoría con sus asignaturas.

### Versión 2.1.0 — Visor de archivos (PDF, Word, PowerPoint, Excel) y webs más rápidas ✅

**Bega ya abre todo tipo de archivos, y las webs pesadas van bastante más rápido.**

### Visor (app nueva)
- **PDF**: Bega lee el PDF entero (también los de Word y PowerPoint guardados como PDF, los de LaTeX y los formularios). Muestra el texto en su sitio, con letra con o sin serifa, monoespaciada, negrita y cursiva según el PDF; las ligaduras («fi», «ti»…), el texto girado, las fotos JPEG, las imágenes PNG con transparencia, los rectángulos, las líneas, las curvas y los colores. Páginas seguidas, con zoom (−, +, Ajustar) y «Página X de N».
- **Word (.docx), PowerPoint (.pptx), Excel (.xlsx)** y **LibreOffice (.odt, .odp, .ods)**: el texto con su forma. Títulos y apartados, negritas, tablas en filas, una tarjeta por diapositiva con su título y viñetas, y una tarjeta por hoja de cálculo.
- **ZIP**: lo que lleva dentro y cuánto ocupa cada archivo. **RTF**: el texto.
- Lo que aún no sabe abrir: qué es, cuánto ocupa y cómo empieza.
- **Al descargar un PDF o un documento, se abre solo en el Visor**, como en Chrome. La página de la descarga tiene un botón **Abrir**.
- **Abrir, en toda Bega, manda cada archivo a su app**: el texto al Editor, las fotos a Fotos (esa foto, en grande), los MP3 a Música (sonando esa canción) y lo demás al Visor. Funciona en Archivos (Intro, doble clic o el botón «Abrir») y en el buscador.
- En Archivos, los archivos que no son texto ya no se enseñan como letras raras: sale cuánto ocupan y el botón «Abrir».

### Más rápido
- **Estilos de las webs entre 3 y 13 veces más rápidos** (Caronte: de 66 a 18 ms por repintado; GitHub: de 1,3 s a 0,1 s):
  - las clases de cada elemento se calculan una vez y no cada vez que se comprueba una regla;
  - las reglas del tipo «.a .b» se descartan sin subir por el árbol si ningún antepasado tiene .a;
  - las reglas `[atributo]` solo se miran en los elementos que tienen ese atributo;
  - las variables CSS (`--x`) se buscan con caché;
  - las declaraciones se ordenan con un método que no se vuelve lento cuando hay muchas.
  - Probado con 65 páginas guardadas: se pintan exactamente igual, píxel a píxel.
- **Cuando una página cambia con JavaScript, sus hojas de estilo ya no se vuelven a leer** si no han cambiado (en Moodle eran 730 KB cada vez).
- **El motor de JavaScript está compilado para ir rápido** (-O2 en vez de -Os): Caronte carga en 1,3 s en vez de 1,6 s en el emulador.

### Versión 2.1.1 — Llavero de contraseñas y logos de Caronte ✅

- **Llavero de contraseñas en Bega Web**: al iniciar sesión en una web, Bega pregunta «¿Guardar la contraseña?» (Guardar · Ahora no · Nunca). La próxima vez rellena solo el usuario y la contraseña, también en inicios de sesión en dos pasos como el de Microsoft.
- Se guardan cifradas (AES-128-GCM) en `~/.claves`, con una llave sacada de tu contraseña de Bega (PBKDF2-HMAC-SHA256, 20 000 vueltas): solo se abren dentro de tu sesión.
- Funciona en páginas con y sin JavaScript; no toca formularios de alta o cambio de contraseña.
- Pie de Caronte (Moodle UAB) bien cuadrado: el texto escondido con `text-indent` negativo ya no aparece en líneas centradas, y los logotipos SVG sin tamaño (solo `viewBox`) se dibujan enteros como fondo.

### Resumen de 0.51 a 0.60
Portapapeles en todo Bega, un lanzador que busca tus archivos y hace cuentas, tu foto de fondo, bloqueo automático, el juego Bloques, luz nocturna, Archivos con carpetas, renombrar y Papelera, deshacer y buscar en el Editor, el tiempo de tu ciudad y la guía de bienvenida.

### Resumen de 0.30 a 0.50
Vídeo y sonido de verdad (HD Audio), pestañas, formularios completos y JavaScript con cookies, descargas, fuentes web, ventanas que se encajan y 4 escritorios, centro de control, varios usuarios, archivos, editor, música, agenda, Mei 2, Tienda con juegos, Terminal con pestañas, rendimiento, el guardián que relanza la interfaz y la identidad de las webs.

### Hoja de ruta
| Etapa | Qué | Técnicas clave |
|---|---|---|
| 7 | ~~Mensajes (IPC)~~ ✅ | |
| 8 | ~~Teclado y ratón~~ ✅ | |
| 9 | ~~Interfaz gráfica propia~~ ✅ | |
| 10 | ~~Programas fuera del núcleo + USB~~ ✅ | |
| 11 | ~~Almacenamiento~~ ✅ (NVMe + BegaFS en disco) | falta: AHCI/SATA y virtio-blk |
| 12 | ~~Red y navegador (HTTP)~~ ✅ | |
| 13 | ~~HTTPS en el navegador~~ ✅ (cifrado, AES-GCM y ChaCha20; nombre y fechas del certificado) | falta: firma de la cadena (RSA/ECDSA, raíces) |
| 14 | Más tarjetas de red | virtio-net, vmxnet3 |
