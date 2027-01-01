src := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
root := $(abspath $(src)/../../..)
app := $(root)/instruments/accelerometer
out := $(root)/_/out/prelinux
UPSTREAM ?= $(root)/_/accelerometer-source
CROSS_COMPILE ?= arm-linux-gnueabi-
common := -I$(out)/port -I$(app) -std=c11 -Wall -Wextra -Werror -ffp-contract=off
sources := $(app)/instrument.c $(app)/live.c
arm := -Os -ffreestanding -fno-builtin -fno-stack-protector -fno-pie -static -nostdlib \
       -marm -mcpu=cortex-a15 -mfloat-abi=softfp -mfpu=vfpv3-d16 -Wl,--build-id=none

.PHONY: all prepare host firmware
all: host firmware
	cd $(out) && timeout 45s python3 -B $(src)/check_display.py

prepare:
	python3 -B $(app)/prepare.py $(UPSTREAM) $(out)/port

host: prepare
	$(CC) $(common) -O2 $(app)/check.c $(sources) -o $(out)/reference
	$(CC) $(common) -O2 $(src)/replay.c $(src)/host.c $(sources) -o $(out)/host
	cd $(out) && ./reference && ./host && python3 -B $(src)/check_display.py --host

firmware: prepare
	$(CROSS_COMPILE)gcc $(common) $(arm) -T $(src)/virt.ld $(src)/start.S \
	    $(src)/replay.c $(src)/virt.c $(sources) -lgcc -o $(out)/prelinux.elf
	cd $(out) && $(CROSS_COMPILE)nm -u prelinux.elf > undefined && test ! -s undefined
	cd $(out) && $(CROSS_COMPILE)readelf -l prelinux.elf > segments && ! grep -E 'INTERP|DYNAMIC|RWE' segments
	cd $(out) && $(CROSS_COMPILE)size prelinux.elf && sha256sum prelinux.elf
