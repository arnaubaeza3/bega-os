# =============================================================
#  Bega OS — compilación  (creado por Arnau)
#    make            -> build/bega.iso (imagen universal)
#    make run-x86    -> probar en QEMU como un PC
#    make run-arm    -> probar en QEMU como una máquina ARM64
#  Requisitos: clang, lld, xorriso (+ qemu para probar)
#    macOS:  brew install llvm lld xorriso qemu
#    Linux:  apt install clang lld xorriso qemu-system
# =============================================================

CC := clang
LD := ld.lld
# En macOS el clang de Apple no trae lld: usa el de Homebrew
ifeq ($(shell uname),Darwin)
  LLVM := $(shell brew --prefix llvm 2>/dev/null)/bin
  LLD  := $(shell brew --prefix lld 2>/dev/null)/bin
  CC := $(LLVM)/clang
  LD := $(LLD)/ld.lld
endif

# Flags comunes. Cada una tiene su porqué:
#  -O2 -flto          optimiza y permite optimizar ENTRE ficheros al enlazar
#  -ffreestanding     no hay sistema operativo debajo: no asumir libc
#  -fstack-protector-strong   canario contra desbordamientos de buffer
#  -fno-omit-frame-pointer     backtraces en los pánicos (coste < 1%)
#  -fno-pic                    código directo, sin indirecciones
#  -ffunction-sections + --gc-sections   eliminar código no usado
TEST ?= 0
# Usuario y contraseña de la sesión (se guarda solo su HUELLA, nunca la clave)
BEGA_USER ?= Arnau
BEGA_PASSWORD ?= bega
BEGA_TZ_MIN ?= 60
# Entrada del menú por defecto (2 = modo detallado y pruebas)
ISO_DEFAULT ?= 1
CFLAGS := -O2 -std=c11 -ffreestanding -fno-builtin -nostdlib \
          -fstack-protector-strong -mstack-protector-guard=global \
          -fno-omit-frame-pointer -fno-stack-check -fno-pic -DBEGA_TEST=$(TEST) \
          -DBEGA_TZ_MIN=$(BEGA_TZ_MIN) -Ibuild \
          -ffunction-sections -fdata-sections \
          -Wall -Wextra -Ikernel

# Flags por arquitectura
#  x86_64: sin red zone (las interrupciones pisarían la pila),
#          modelo "kernel" (mitad alta) y sin SSE/AVX en el kernel
#          (cambios de contexto más baratos)
CFLAGS_x86_64  := --target=x86_64-unknown-none -march=x86-64-v2 \
                  -mno-red-zone -mcmodel=kernel -mno-mmx -mno-sse -mno-sse2 -mno-80387
#  aarch64: solo registros generales en el kernel, mismo motivo
CFLAGS_aarch64 := --target=aarch64-unknown-none -mgeneral-regs-only -mcmodel=large

LDFLAGS := -T linker.ld -nostdlib -static --gc-sections --no-pie -z max-page-size=0x1000

# Programas de usuario: sin FPU (el kernel aún no guarda sus registros
# entre procesos; si un programa la usa, se le detiene) y sin canario.
USER_CFLAGS := -O2 -std=c11 -ffreestanding -fno-builtin -nostdlib -fno-stack-protector -fno-pic -Wall
# Con la contraseña de fábrica, el login la recuerda (cámbiala con make BEGA_PASSWORD=...)
ifeq ($(BEGA_PASSWORD),bega)
USER_CFLAGS += -DBEGA_PW_HINT
endif
USER_x86_64  := --target=x86_64-unknown-none
USER_aarch64 := --target=aarch64-unknown-none
UPROGS  := hola mudo intruso bench fpu privilegiado eco cliente teclas ui
UI_SRC  := $(wildcard user/ui/*.c)
# QuickJS (motor de JavaScript completo, MIT) + biblioteca C mínima de Bega + matemáticas de musl (MIT)
QJS_SRC := user/qjs/bega_js.c user/qjs/wasm.c user/qjs/wasm_js.c user/qjs/canvas.c user/qjs/quickjs.c user/qjs/libregexp.c user/qjs/libunicode.c user/qjs/cutils.c user/qjs/dtoa.c \
           user/ext/ext.c user/ext/video.c user/ext/mp3.c user/ext/webp.c user/ext/webp_lossless.c user/ext/aac.c user/ext/avc.c user/ext/avc_mb.c user/ext/avc_rec.c user/libc/libc.c $(wildcard user/libc/math/*.c)
QJS_CFLAGS := -O2 -ffreestanding -fno-builtin -nostdlib -fno-stack-protector -fno-pic -isystem user/libc/include \
              -Iuser/libc/math -Iuser/ext -D__BEGA__ -D_GNU_SOURCE -DCONFIG_VERSION=\"2026-06-04\" -w

ARCHS   := x86_64 aarch64
KSRC    := $(wildcard kernel/*.c)

all: build/bega.iso

# Kernel por arquitectura: build/bega-<arch>
define KERNEL_RULES
build/$(1)/%.o: kernel/%.c kernel/*.h build/credentials.h
	@mkdir -p $$(@D)
	$$(CC) $$(CFLAGS) $$(CFLAGS_$(1)) -flto -c $$< -o $$@
build/$(1)/arch-%.o: arch/$(1)/%.c kernel/*.h
	@mkdir -p $$(@D)
	$$(CC) $$(CFLAGS) $$(CFLAGS_$(1)) -flto -c $$< -o $$@
build/$(1)/arch-%.S.o: arch/$(1)/%.S
	@mkdir -p $$(@D)
	$$(CC) $$(CFLAGS_$(1)) -c $$< -o $$@
build/$(1)/qjs.o: $$(QJS_SRC) user/libc/include/*.h user/qjs/*.h user/qjs/dom_js.h user/ext/*.h user/ext/*.c
	@rm -rf $$(@D)/qjs; mkdir -p $$(@D)/qjs
	for f in $$(QJS_SRC); do o=-O2; case $$$$f in user/qjs/canvas.c) ;; user/qjs/*) o=-Os;; esac; $$(CC) $$(QJS_CFLAGS) $$$$o $$(USER_$(1)) -c $$$$f -o $$(@D)/qjs/$$$$(basename $$$$f).o || exit 1; done   # QuickJS en -Os: la imagen cabe mejor
	$$(LD) -r $$(@D)/qjs/*.o -o $$@
build/$(1)/user/ui.elf: $$(UI_SRC) user/ui/*.h user/bega.h user/user.ld build/$(1)/qjs.o
	@rm -rf $$(@D)/ui; mkdir -p $$(@D)/ui
	for f in $$(UI_SRC); do $$(CC) $$(USER_CFLAGS) $$(USER_$(1)) -Iuser -Iuser/qjs -c $$$$f -o $$(@D)/ui/$$$$(basename $$$$f).o || exit 1; done
	$$(LD) -T user/user.ld -nostdlib -static --no-pie -s -z max-page-size=0x1000 $$(@D)/ui/*.o build/$(1)/qjs.o -o $$@
build/$(1)/user/%.elf: user/%.c user/bega.h user/user.ld
	@mkdir -p $$(@D)
	$$(CC) $$(USER_CFLAGS) $$(USER_$(1)) -c $$< -o $$@.o
	$$(LD) -T user/user.ld -nostdlib -static --no-pie -z max-page-size=0x1000 $$@.o -o $$@
build/bega-$(1).pkg: $$(foreach u,$$(UPROGS),build/$(1)/user/$$(u).elf) tools/mkpkg.py
	python3 tools/mkpkg.py $$@ $$(filter %.elf,$$^)
build/bega-$(1): $$(patsubst kernel/%.c,build/$(1)/%.o,$$(KSRC)) \
                 $$(patsubst arch/$(1)/%.c,build/$(1)/arch-%.o,$$(wildcard arch/$(1)/*.c)) \
                 $$(patsubst arch/$(1)/%.S,build/$(1)/arch-%.S.o,$$(wildcard arch/$(1)/*.S)) linker.ld
	$$(LD) $$(LDFLAGS) $$(filter %.o,$$^) -o $$@
endef
$(foreach a,$(ARCHS),$(eval $(call KERNEL_RULES,$(a))))

# El DOM de Bega Web (JavaScript) metido dentro del programa
user/qjs/dom_js.h: user/qjs/dom.js tools/js2c.py
	python3 tools/js2c.py $< $@ dom_js

# Huella de la contraseña (no se sube al repositorio: build/ está ignorado)
build/credentials.h: Makefile tools/mkpasswd.py
	@mkdir -p build
	python3 tools/mkpasswd.py "$(BEGA_USER)" "$(BEGA_PASSWORD)" 20000 > $@

# La fuente se genera una vez y queda en el repo (kernel/font.c)
kernel/font.c:
	python3 tools/psf2c.py /usr/share/consolefonts/Lat15-Terminus16.psf.gz > $@

build/limine-tool: vendor/limine/limine.c
	@mkdir -p build
	cc -O2 -std=c99 -Ivendor/limine $< -o $@

# Imagen universal: BIOS + UEFI x86_64 + UEFI ARM64 + UEFI RISC-V
build/bega.iso: $(foreach a,$(ARCHS),build/bega-$(a) build/bega-$(a).pkg) limine.conf build/limine-tool
	rm -rf build/iso && mkdir -p build/iso/boot/limine build/iso/EFI/BOOT
	cp build/bega-x86_64 build/iso/boot/bega-x86-64
	cp build/bega-aarch64 build/iso/boot/bega-aarch64
	cp build/bega-x86_64.pkg build/iso/boot/bega-x86-64.pkg
	cp build/bega-aarch64.pkg build/iso/boot/bega-aarch64.pkg
	sed 's/^default_entry: .*/default_entry: $(ISO_DEFAULT)/' limine.conf > build/limine.conf
	cp build/limine.conf vendor/limine/limine-bios.sys vendor/limine/limine-bios-cd.bin \
	   vendor/limine/limine-uefi-cd.bin build/iso/boot/limine/
	cp vendor/limine/BOOTX64.EFI vendor/limine/BOOTAA64.EFI \
	   vendor/limine/BOOTRISCV64.EFI build/iso/EFI/BOOT/
	xorriso -as mkisofs -R -r -J -b boot/limine/limine-bios-cd.bin \
	   -no-emul-boot -boot-load-size 4 -boot-info-table -hfsplus \
	   -apm-block-size 2048 --efi-boot boot/limine/limine-uefi-cd.bin \
	   -efi-boot-part --efi-boot-image --protective-msdos-label \
	   build/iso -o $@ 2>/dev/null
	./build/limine-tool bios-install $@ 2>/dev/null
	@echo "==> $@ lista: graba en un USB o arráncala en cualquier VM"

# ---- Pruebas en QEMU ----
OVMF_X86 ?= $(firstword $(wildcard /usr/share/ovmf/OVMF.fd /opt/homebrew/share/qemu/edk2-x86_64-code.fd))
OVMF_ARM ?= $(firstword $(wildcard /usr/share/qemu-efi-aarch64/QEMU_EFI.fd /opt/homebrew/share/qemu/edk2-aarch64-code.fd))

run-x86: build/bega.iso         # PC con BIOS clásica
	qemu-system-x86_64 -M q35 -smp 4 -m 512M -cdrom $< -serial stdio
run-x86-uefi: build/bega.iso    # PC moderno con UEFI
	qemu-system-x86_64 -M q35 -smp 4 -m 512M -bios $(OVMF_X86) -cdrom $< -serial stdio
run-arm: build/bega.iso         # máquina ARM64 con UEFI
	qemu-system-aarch64 -M virt -cpu cortex-a72 -smp 4 -m 512M -bios $(OVMF_ARM) \
	   -device virtio-keyboard-pci -device virtio-tablet-pci \
	   -device ramfb -device qemu-xhci -device usb-kbd -cdrom $<
run-mac: build/bega.iso         # tu Mac M4: ARM64 acelerado por hardware
	qemu-system-aarch64 -M virt -accel hvf -cpu host -smp 4 -m 512M \
	   -device virtio-keyboard-pci -device virtio-tablet-pci \
	   -drive if=pflash,format=raw,readonly=on,file=$(OVMF_ARM) \
	   -device ramfb -device qemu-xhci -device usb-kbd -cdrom $<

clean:
	rm -rf build

.PHONY: all clean run-x86 run-x86-uefi run-arm run-mac
