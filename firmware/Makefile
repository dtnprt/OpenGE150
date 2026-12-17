CROSS   ?= arm-none-eabi-
CC      = $(CROSS)gcc
OBJCOPY = $(CROSS)objcopy
SIZE    = $(CROSS)size

CFLAGS  = -mcpu=cortex-m7 -mthumb -mfpu=fpv5-d16 -mfloat-abi=hard -O2 -g \
          -ffunction-sections -fdata-sections -Wall -Wextra -std=gnu11 -ffp-contract=fast -ffreestanding \
          -fno-common -fno-math-errno -Isrc '-DNAM_HOT=__attribute__((section(".ramfunc")))' $(DEFS)
LDFLAGS = -T src/linker.ld -Wl,-u,bridge_inject -nostartfiles -nostdlib -Wl,--gc-sections -lc -lgcc

SRC = src/startup.c src/main.c src/audio.c src/nam_a2lite.c src/rtt.c src/chain.c src/fir.c src/bridge.c src/profiles.c src/qspi.c src/ota.c src/tuner.c

all: build/ge150_passthrough.bin build/ge150_nam_test.bin

src/boot_header_stock.bin:
	@echo "Boot-Header fehlt: aus der eigenen Flash-Sicherung holen mit  tools/extract_boot_header.py <qspi_sicherung.bin>"; exit 1

build/ge150_passthrough.elf: $(SRC) src/linker.ld src/boot_header_stock.bin src/*.h
	@mkdir -p build
	$(CC) $(CFLAGS) -DNAM_MODE=0 $(SRC) $(LDFLAGS) -Wl,-Map=build/ge150_passthrough.map -o $@
	$(SIZE) $@

build/ge150_nam_test.elf: $(SRC) src/linker.ld src/boot_header_stock.bin src/*.h
	@mkdir -p build
	$(CC) $(CFLAGS) -DNAM_MODE=1 $(SRC) $(LDFLAGS) -Wl,-Map=build/ge150_nam_test.map -o $@
	$(SIZE) $@

build/%.bin: build/%.elf
	$(OBJCOPY) -O binary $< $@
	@ls -l $@

clean:
	rm -rf build
