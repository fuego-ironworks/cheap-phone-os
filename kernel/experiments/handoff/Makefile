# QEMU only. Keep the usual Linux and bare-metal builds untouched.
handoff := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
include instruments/accelerometer/Makefile
early := $(root)/kernel/experiments/prelinux
work := $(root)/_/out/handoff
linux := $(root)/_/out/handoff-linux
export ARCH := arm
export CROSS_COMPILE
.PHONY: kernel-image chain

kernel-image:
	mkdir -p "$(work)" "$(linux)"
	curl --fail --location --retry 3 -o "$(work)/source.tar.gz" "https://codeload.github.com/gregkh/linux/tar.gz/$(KERNEL)"
	tar -xzf "$(work)/source.tar.gz" -C "$(linux)" --strip-components=1
	cp "$(src)/virt_sensor.c" "$(handoff)/boot_marker.c" "$(handoff)/mailbox.h" "$(linux)/drivers/char/"
	echo 'obj-y += virt_sensor.o boot_marker.o' >> "$(linux)/drivers/char/Makefile"
	grep -v '^CONFIG_DRM' "$(src)/virt.config" > "$(work)/seed"
	printf '%s\n' CONFIG_FB=y CONFIG_FB_SIMPLE=y CONFIG_SMP=y CONFIG_NR_CPUS=2 CONFIG_HOTPLUG_CPU=y >> "$(work)/seed"
	$(MAKE) -s -C "$(linux)" KCONFIG_ALLCONFIG="$(work)/seed" allnoconfig
	grep -x CONFIG_FB_SIMPLE=y "$(linux)/.config"
	grep -x CONFIG_NR_CPUS=2 "$(linux)/.config"
	grep -x CONFIG_ARM_PSCI=y "$(linux)/.config"
	grep -x CONFIG_HOTPLUG_CPU=y "$(linux)/.config"
	! grep -E '^CONFIG_(FRAMEBUFFER_CONSOLE|LOGO|FW_CFG_SYSFS)=y' "$(linux)/.config"
	$(MAKE) -s -C "$(linux)" -j$$(nproc) zImage
	cp "$(linux)/arch/arm/boot/zImage" "$(work)/"
	cp "$(linux)/.config" "$(work)/kernel.config"
	cd "$(work)" && sha256sum kernel.config zImage > SHA256SUMS

chain: all
	$(CROSS_COMPILE)gcc $(arm) -I"$(src)" -Wl,--wrap=publish,--wrap=replay \
	    -T "$(early)/virt.ld" $(addprefix $(early)/,start.S replay.c virt.c) \
	    $(addprefix $(src)/,instrument.c live.c) "$(handoff)/handoff.c" -lgcc -o "$(out)/first.elf"
	$(CROSS_COMPILE)gcc $(arm) -I"$(src)" $(addprefix $(src)/,init.c touch.c sys.c) \
	    "$(handoff)/screen_fb.c" -lgcc -o "$(out)/root/init"
	cd "$(out)/root" && touch -d @0 init && printf '%s\n' $(payload) | cpio -o -H newc --owner=0:0 --reproducible > ../handoff.cpio
	cd "$(out)" && sha256sum first.elf handoff.cpio
	cd "$(out)" && timeout 45s python3 -Bu "$(handoff)/chain.py" "$(work)/zImage"
