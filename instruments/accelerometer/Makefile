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
	$(HOSTCC) $(common) -O2 $(addprefix $(src)/,chat_test.c chat.c) -o $(out)/chat_test
	$(HOSTCC) $(common) -O2 -ffunction-sections -fdata-sections -Wl,--gc-sections $(src)/init_test.c -o $(out)/init_test
	cd "$(out)" && ./chat_test && ./init_test && ./parity && ./check && ./browser_test && ./touch_test && ./home_test

# Standalone Linux host measurement. CHAT_SRC can point at an older checkout.
CHAT_SRC ?= $(src)
CHAT_OUT ?= $(out)/chat-bench
.PHONY: chat-bench
chat-bench:
	mkdir -p "$(CHAT_OUT)"
	$(HOSTCC) $(common) -O2 -c "$(CHAT_SRC)/chat.c" -o "$(CHAT_OUT)/chat.o"
	$(HOSTCC) $(common) -O2 -I"$(CHAT_SRC)" "$(src)/chat_bench.c" "$(CHAT_OUT)/chat.o" -o "$(CHAT_OUT)/chat_bench"
	size "$(CHAT_OUT)/chat.o"
	"$(CHAT_OUT)/chat_bench"

binaries := init accelerometer material-files fastchat home
payload := dev proc Files $(binaries)
ramdisk: prepare
	mkdir -p "$(out)/root/dev" "$(out)/root/proc" "$(out)/root/Files"
	$(CROSS_COMPILE)gcc $(arm) $(addprefix $(src)/,init.c sys.c touch.c screen.c) -lgcc -o "$(out)/root/init"
	$(CROSS_COMPILE)gcc $(arm) $(addprefix $(src)/,accelerometer.c sys.c live.c instrument.c client.c) -lgcc -o "$(out)/root/accelerometer"
	$(CROSS_COMPILE)gcc $(arm) $(addprefix $(src)/,files.c sys.c browser.c client.c) -lgcc -o "$(out)/root/material-files"
	$(CROSS_COMPILE)gcc $(arm) $(addprefix $(src)/,fastchat.c sys.c chat.c client.c) -lgcc -o "$(out)/root/fastchat"
	$(CROSS_COMPILE)gcc $(arm) $(addprefix $(src)/,home.c sys.c home_draw.c client.c) -lgcc -o "$(out)/root/home"
	cd "$(out)/root" && for program in $(binaries); do \
	    $(CROSS_COMPILE)readelf -h -l "$$program" > ../elf || exit 1; \
	    if grep -E 'INTERP|DYNAMIC' ../elf; then exit 1; fi; \
	    $(CROSS_COMPILE)nm -u "$$program" > ../undefined && test ! -s ../undefined || exit 1; \
	done
	cd "$(out)/root" && chmod 0755 $(binaries) dev Files proc && touch -d @0 $(payload) && \
	    printf '%s\n' $(payload) | cpio -o -H newc --owner=0:0 --reproducible > ../initramfs.cpio
	cd "$(out)" && gzip -9nc initramfs.cpio > accelerometer.cpio.gz && \
	    wc -c $(addprefix root/,$(binaries)) accelerometer.cpio.gz && \
	    sha256sum $(addprefix root/,$(binaries)) accelerometer.cpio.gz > SHA256SUMS && cat SHA256SUMS
