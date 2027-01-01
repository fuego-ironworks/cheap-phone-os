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
	python3 "$(src)/catalog.py" "$(port)"

host: prepare
	$(HOSTCC) $(common) -O2 $(src)/parity.c $(src)/instrument.c -lm -o $(out)/parity
	$(HOSTCC) $(common) -O2 $(addprefix $(src)/,check.c live.c instrument.c) -o $(out)/check
	$(HOSTCC) $(common) -O2 $(addprefix $(src)/,browser_test.c browser.c) -o $(out)/browser_test
	$(HOSTCC) $(common) -O2 $(addprefix $(src)/,touch_test.c touch.c) -o $(out)/touch_test
	$(HOSTCC) $(common) -O2 $(addprefix $(src)/,home_test.c home_draw.c) -o $(out)/home_test
	cd "$(out)" && ./parity && ./check && ./browser_test && ./touch_test && ./home_test

binaries := init accelerometer files home
payload := dev Files Files/Notes Files/Notes/level.txt Files/welcome.txt $(binaries)
ramdisk: prepare
	mkdir -p "$(out)/root/dev" "$(out)/root/Files/Notes"
	printf 'Place the phone flat.\nTilt it to check the axes.\n' > "$(out)/root/Files/Notes/level.txt"
	printf 'Welcome to Cheap Phone OS.\n' > "$(out)/root/Files/welcome.txt"
	$(CROSS_COMPILE)gcc $(arm) -DTRACE_VIRTUAL_INPUT $(addprefix $(src)/,init.c sys.c touch.c) -lgcc -o "$(out)/root/init"
	$(CROSS_COMPILE)gcc $(arm) $(addprefix $(src)/,accelerometer.c sys.c live.c instrument.c screen.c) -lgcc -o "$(out)/root/accelerometer"
	$(CROSS_COMPILE)gcc $(arm) $(addprefix $(src)/,files.c sys.c browser.c screen.c) -lgcc -o "$(out)/root/files"
	$(CROSS_COMPILE)gcc $(arm) $(addprefix $(src)/,home.c sys.c home_draw.c screen.c) -lgcc -o "$(out)/root/home"
	cd "$(out)/root" && for program in $(binaries); do \
	    $(CROSS_COMPILE)readelf -h -l "$$program" > ../elf || exit 1; \
	    if grep -E 'INTERP|DYNAMIC' ../elf; then exit 1; fi; \
	    $(CROSS_COMPILE)nm -u "$$program" > ../undefined && test ! -s ../undefined || exit 1; \
	done
	cd "$(out)/root" && chmod 0755 $(binaries) dev Files Files/Notes && \
	    chmod 0644 Files/Notes/level.txt Files/welcome.txt && touch -d @0 $(payload) && \
	    printf '%s\n' $(payload) | cpio -o -H newc --owner=0:0 --reproducible > ../initramfs.cpio
	cd "$(out)" && gzip -9nc initramfs.cpio > accelerometer.cpio.gz && \
	    wc -c $(addprefix root/,$(binaries)) accelerometer.cpio.gz && \
	    sha256sum $(addprefix root/,$(binaries)) accelerometer.cpio.gz > SHA256SUMS && cat SHA256SUMS
