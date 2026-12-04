# Build L5pRgbDxe.efi with clang + lld (no EDK2 needed).
# Arch:   sudo pacman -S clang lld make
# Debian: sudo apt install clang lld make

CC      := clang
LD      := lld-link

CFLAGS  := --target=x86_64-unknown-windows -ffreestanding -fshort-wchar -mno-red-zone \
           -fno-stack-protector -fno-builtin -mno-stack-arg-probe -Os -Wall -Wextra -Werror
LDFLAGS := -subsystem:efi_boot_service_driver -entry:efi_main -nodefaultlib -dynamicbase -fixed:no -base:0x10000000

OUT := build/L5pRgbDxe.efi

all: $(OUT)

build/%.o: src/%.c src/efi.h
	@mkdir -p build
	$(CC) $(CFLAGS) -c $< -o $@

$(OUT): build/L5pRgbDxe.o
	$(LD) $(LDFLAGS) -out:$@ $^

clean:
	rm -rf build

.PHONY: all clean app test

# Same code linked as a UEFI application, so it can be run from the UEFI
# Shell for testing (the Shell refuses to start driver images).
app: build/L5pRgbApp.efi

build/L5pRgbApp.efi: build/L5pRgbDxe.o
	$(LD) $(subst efi_boot_service_driver,efi_application,$(LDFLAGS)) -out:$@ $^

# Host-side unit test for argument parsing and the report bytes.
test:
	@mkdir -p build
	clang -fshort-wchar -fno-builtin -w tests/payload_test.c -o build/payload_test
	./build/payload_test
