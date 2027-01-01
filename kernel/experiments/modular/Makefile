# Invoke from the repository root. Reuse the normal apps and pixel oracles.
experiment := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
include instruments/accelerometer/Makefile
linux := $(root)/_/out/modular-linux
kernel := $(root)/_/out/modular
export ARCH := arm
export CROSS_COMPILE

.PHONY: virtual-kernel measure
virtual-kernel:
	mkdir -p "$(kernel)" "$(linux)"
	curl --fail --location --retry 3 -o "$(kernel)/linux.tar.gz" "https://codeload.github.com/gregkh/linux/tar.gz/$(KERNEL)"
	tar -xzf "$(kernel)/linux.tar.gz" -C "$(linux)" --strip-components=1
	cp "$(src)/virt_sensor.c" "$(linux)/drivers/char/"
	echo 'obj-y += virt_sensor.o' >> "$(linux)/drivers/char/Makefile"
	sed 's/^CONFIG_VIRTIO_INPUT=y$$/CONFIG_VIRTIO_INPUT=m/' "$(src)/virt.config" > "$(kernel)/seed"
	echo 'CONFIG_MODULES=y' >> "$(kernel)/seed"
	$(MAKE) -s -C "$(linux)" KCONFIG_ALLCONFIG="$(kernel)/seed" allnoconfig
	grep -x 'CONFIG_VIRTIO_INPUT=m' "$(linux)/.config"
	grep -x 'CONFIG_INPUT_EVDEV=y' "$(linux)/.config"
	$(MAKE) -s -C "$(linux)" -j$$(nproc) zImage modules
	cp "$(linux)/arch/arm/boot/zImage" "$(linux)/drivers/virtio/virtio_input.ko" "$(kernel)/"
	cp "$(linux)/.config" "$(kernel)/kernel.config"
	cd "$(kernel)" && sha256sum kernel.config zImage virtio_input.ko > SHA256SUMS

measure: all
	$(CROSS_COMPILE)gcc $(arm) -I"$(src)" -Wl,--wrap=os_boot_options \
	    $(addprefix $(src)/,init.c touch.c screen.c) "$(experiment)/loader.c" -lgcc -o "$(out)/root/init"
	cd "$(out)/root" && touch -d @0 init && printf '%s\n' $(payload) | cpio -o -H newc --owner=0:0 --reproducible > ../missing.cpio
	cp "$(kernel)/virtio_input.ko" "$(out)/root/"
	cd "$(out)/root" && touch -d @0 virtio_input.ko && printf '%s\n' $(payload) virtio_input.ko | cpio -o -H newc --owner=0:0 --reproducible > ../module.cpio
	cd "$(out)" && sha256sum module.cpio missing.cpio > modular.sha256
	cd "$(out)" && timeout 120s python3 -Bu "$(experiment)/measure.py" "$(kernel)/zImage"
