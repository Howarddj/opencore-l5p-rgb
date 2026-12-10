# Build with clang + lld (no EDK2 needed).
# Arch:   sudo pacman -S clang lld make
# Debian: sudo apt install clang lld make

CC      := clang
LD      := lld-link

CFLAGS  := --target=x86_64-unknown-windows -ffreestanding -fshort-wchar -mno-red-zone \
           -fno-stack-protector -fno-builtin -mno-stack-arg-probe -Os -Wall -Wextra -Werror
LDBASE  := -entry:efi_main -nodefaultlib -dynamicbase -fixed:no -base:0x10000000

DRIVER  := build/L5pRgbDxe.efi
SETUP   := build/L5pRgbSetup.efi
APP     := build/L5pRgbApp.efi

all: $(DRIVER) $(SETUP) $(APP)

build/%.o: src/%.c src/efi.h src/l5p.h src/fx.h src/profiles.h src/gfx.h src/font.h src/icons.h
	@mkdir -p build
	$(CC) $(CFLAGS) -c $< -o $@

$(DRIVER): build/L5pRgbDxe.o build/l5p.o build/fx.o build/profiles.o
	$(LD) -subsystem:efi_boot_service_driver $(LDBASE) -out:$@ $^

$(SETUP): build/L5pRgbSetup.o build/gfx.o build/l5p.o build/fx.o build/profiles.o
	$(LD) -subsystem:efi_application $(LDBASE) -out:$@ $^

# The UEFI Shell refuses to start driver images, so the same driver code is
# also linked as an application for testing from OpenShell / QEMU.
$(APP): build/L5pRgbDxe.o build/l5p.o build/fx.o build/profiles.o
	$(LD) -subsystem:efi_application $(LDBASE) -out:$@ $^

app: $(APP)

# Host-side unit test for argument parsing and the report bytes.
test:
	@mkdir -p build
	clang -fshort-wchar -fno-builtin -w tests/payload_test.c -o build/payload_test
	./build/payload_test

# Boots OVMF in QEMU and drives both binaries from the UEFI Shell.
# Arch: sudo pacman -S qemu-system-x86 edk2-ovmf   (pass OVMF paths if they differ)
qemu-test: all
	python3 tests/qemu_test.py build $(OVMF_CODE) $(OVMF_VARS)

# Clicks through the setup screen with a USB mouse; needs OpenCore's UsbMouseDxe.efi from a release zip:
#   make qemu-mouse-test OC_ZIP=OpenCore-1.0.8-RELEASE.zip
qemu-mouse-test: all
	python3 tests/qemu_mouse_test.py build $(OC_ZIP) $(OVMF_CODE) $(OVMF_VARS)

clean:
	rm -rf build

.PHONY: all app test qemu-test qemu-mouse-test clean
