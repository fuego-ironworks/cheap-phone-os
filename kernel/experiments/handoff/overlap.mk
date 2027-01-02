# The image and BOTH stacks must survive Linux reclaiming low RAM.
.PHONY: overlap
overlap: chain
	python3 -B "$(handoff)/test_firmware.py" -v
	python3 -B "$(handoff)/test_trace.py"
	$(HOSTCC) $(common) -O2 -DOVERLAP -I"$(src)" "$(handoff)/test_overlap.c" -o "$(out)/test_overlap"
	"$(out)/test_overlap"
	sed 's/0x41000000/0x49000000/' "$(early)/virt.ld" > "$(out)/overlap.ld"
	grep -q 'ORIGIN = 0x49000000' "$(out)/overlap.ld"
	$(CROSS_COMPILE)gcc $(arm) -DOVERLAP -I"$(src)" -T "$(out)/overlap.ld" \
	    $(addprefix $(early)/,start.S virt.c) $(addprefix $(src)/,instrument.c live.c) \
	    $(addprefix $(handoff)/,worker.S overlap.c handoff.c) -lgcc -o "$(out)/overlap.elf"
	$(CROSS_COMPILE)readelf -hl "$(out)/overlap.elf"
	$(CROSS_COMPILE)gcc $(arm) -DOVERLAP -DREPOINT -I"$(src)" -T "$(out)/overlap.ld" \
	    $(addprefix $(early)/,start.S virt.c) $(addprefix $(src)/,instrument.c live.c) \
	    $(addprefix $(handoff)/,worker.S overlap.c handoff.c) -lgcc -o "$(out)/flip.elf"
	$(CROSS_COMPILE)readelf -hl "$(out)/flip.elf"
	$(CROSS_COMPILE)gcc $(arm) -DOVERLAP -I"$(src)" $(addprefix $(src)/,init.c touch.c sys.c) \
	    "$(handoff)/screen_fb.c" -lgcc -o "$(out)/root/init"
	cd "$(out)/root" && touch -d @0 init && printf '%s\n' $(payload) | cpio -o -H newc --owner=0:0 --reproducible > ../overlap.cpio
	cd "$(out)" && $(CROSS_COMPILE)size overlap.elf flip.elf && sha256sum overlap.elf flip.elf overlap.cpio
	cd "$(out)" && timeout 180s python3 -Bu "$(handoff)/overlap.py" "$(work)/zImage"
