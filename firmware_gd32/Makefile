CROSS   ?= arm-none-eabi-
CC      = $(CROSS)gcc
OBJCOPY = $(CROSS)objcopy
SIZE    = $(CROSS)size

CFLAGS  = -mcpu=cortex-m3 -mthumb -mslow-flash-data -O2 -g \
          -ffunction-sections -fdata-sections -Wall -Wextra -std=gnu11 -ffreestanding \
          -fno-common -nostartfiles -Isrc

LDFLAGS = -T src/linker.ld -nostartfiles -nostdlib -Wl,--gc-sections

SRC = src/startup.c src/main.c src/usb.c

all: build/ge150_gd32.bin build/ge150_gd32_padded.bin

build/ge150_gd32.elf: $(SRC) src/linker.ld src/*.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(SRC) $(LDFLAGS) -Wl,-Map=build/ge150_gd32.map -o $@
	$(SIZE) $@

build/%.bin: build/%.elf
	$(OBJCOPY) -O binary $< $@
	@ls -l $@

build/ge150_gd32_padded.bin: build/ge150_gd32.bin
	python3 -c "import sys;d=open('$<','rb').read();open('$@','wb').write(d+b'\\xff'*(-len(d)%512))"
	@ls -l $@

clean:
	rm -rf build

.PHONY: all clean
