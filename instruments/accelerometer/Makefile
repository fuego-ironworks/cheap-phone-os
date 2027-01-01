src := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
root := $(abspath $(src)/../..)
out := $(root)/_/out/accelerometer
port := $(out)/port
UPSTREAM ?= $(root)/_/accelerometer-source
HOSTCC ?= cc
CROSS_COMPILE ?= arm-linux-gnueabi-
common := -std=c11 -I$(port) -Wall -Wextra -Werror -ffp-contract=off
arm := $(common) -Os -marm -march=armv7-a -mfloat-abi=softfp -mfpu=vfpv3-d16 \
       -fno-pie -fno-builtin -fomit-frame-pointer -ffreestanding -fno-stack-protector \
       -ffunction-sections -fdata-sections -nostdlib -static -Wl,--gc-sections,-e,_start,--build-id=none

.PHONY: all prepare host ramdisk
all: host ramdisk

prepare:
	HOSTCC="$(HOSTCC)" python3 "$(src)/prepare.py" "$(UPSTREAM)" "$(port)"

host: prepare
	$(HOSTCC) $(common) -O2 $(src)/parity.c $(src)/instrument.c -lm -o $(out)/parity
	$(HOSTCC) $(common) -O2 $(addprefix $(src)/,check.c live.c instrument.c) -o $(out)/check
	cd "$(out)" && ./parity && ./check

ramdisk: prepare
	mkdir -p "$(out)/root/dev"
	$(CROSS_COMPILE)gcc $(arm) $(addprefix $(src)/,init.c sys.c live.c instrument.c screen.c) -lgcc -o "$(out)/root/init"
	$(CROSS_COMPILE)readelf -h -l "$(out)/root/init"
	$(CROSS_COMPILE)nm -u "$(out)/root/init" > "$(out)/undefined"
	test ! -s "$(out)/undefined"
	cd "$(out)/root" && chmod 0755 init && touch -d @0 dev init && \
	    printf '%s\n' dev init | cpio -o -H newc --owner=0:0 --reproducible > ../initramfs.cpio
	cd "$(out)" && gzip -9nc initramfs.cpio > accelerometer.cpio.gz && \
	    wc -c root/init accelerometer.cpio.gz && sha256sum root/init accelerometer.cpio.gz > SHA256SUMS && cat SHA256SUMS
