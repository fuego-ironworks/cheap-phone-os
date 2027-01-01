"""Build a freestanding port from a local checkout of
Ashtray-Archer/utilities-android-phone-user@3d3422f69166074a89d23e3bfb229cd31e91010e.

The exact source files are the inputs, including the ICK division operator.
Keep all generated files under _/ and review the extraction on every pin change.
"""

import hashlib
import os
from pathlib import Path
import subprocess
import sys


def read_source(path, digest):
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != digest:
        raise SystemExit(f"Unexpected Accelerometer source: {path}")
    return data.decode("utf-8").replace("÷", "/")


def prepare(source, output):
    model = source / "accelerometer/model"
    direction = read_source(source / "geometry/compact_unit_direction.h",
                            "7c412eba44a97340e8dfb1f05ce125efb3f651b605551e2c36996fbd543758c5")
    codec = read_source(model / "compact_acceleration.h",
                        "3fa7743624b9a1bc68d90fe7ab7a044bf10d8e4d36a44536f209ab242b5b7abe")
    state = read_source(model / "accelerometer_model.h",
                        "9af3bd993bb77db96b3439c60848b3e58ffea8286b413c4cc092c7b5b140ca8b")
    display = read_source(model / "sevenths_display.h",
                          "a960e86e6b1d16b43ed25ce9147ac2a94c073d91ea5ee4759b7c4d771af2b519")
    screen = read_source(source / "accelerometer/app/src/main/c/native_main.c",
                         "a764e4b229fda19d493fa5684b0d02b9e1d4ef6f6fe3b7b4e82cc97f718da675")
    output.mkdir(parents=True, exist_ok=True)

    # instrument.c supplies the elementary arithmetic and freestanding types.
    # Keep the upstream model, omitting the unused CLI formatter.
    model_code = direction + codec + state + display[:display.index("static inline bool sevenths_display_format_ascii")] + "#endif\n"
    (output / "model.inc").write_text("".join(
        line for line in model_code.splitlines(True) if not line.startswith("#include")
    ), encoding="utf-8")

    def section(start, stop):
        first = screen.index(start)
        return screen[first:screen.index(stop, first)]

    # Host oracle for parity.c. Only translate ICK division. Keep the original
    # Android drawing code, including its dynamic cache and libc formatter.
    (output / "oracle.inc").write_text(
        section("struct glyph {", "static void set_sensor_enabled"), encoding="utf-8")

    # Compile the original supersampler on the build host. The phone needs
    # neither a heap nor the 16 subpixel tests per pixel on first display.
    font = (section("struct glyph {", "struct accelerometer_state") +
            section("static const uint8_t *glyph_rows", "static void put_pixel") +
            section("static bool glyph_cell_on", "#define GLYPH_CACHE_CAPACITY") +
            section("static int32_t floor_divide", "static uint8_t *build_glyph_mask"))
    (output / "font.inc").write_text(font, encoding="utf-8")
    generator = output / "atlas"
    subprocess.run([os.environ.get("HOSTCC", "cc"), "-std=c11", "-O2", "-I", output,
                    Path(__file__).with_name("atlas.c"), "-o", generator], check=True)
    atlas = subprocess.check_output([generator.resolve()])
    (output / "atlas.inc").write_bytes(atlas)

    # Retain drawing, antialiasing, fractional typography and bar layout. The
    # caller has already supplied a writable surface and validated all values.
    drawing = (section("static void put_pixel", "static bool glyph_cell_on") +
               section("static void fill_rect", "static void draw_screen"))
    drawing = drawing.replace("ANativeWindow_Buffer", "struct instrument_surface")
    drawing = drawing.replace("strlen(", "text_length(")
    drawing = drawing.replace('(void)snprintf(whole, sizeof(whole), "%u", (unsigned int)display->whole);',
                              "write_whole(whole, display->whole);")
    (output / "drawing.inc").write_text(drawing, encoding="utf-8")
    layout = (section("    const uint32_t background", "    if (!android_accelerometer_is_available") +
              section("    /*\n     * Treat the three reading fields", "    (void)ANativeWindow_unlockAndPost"))
    # The title stays unchanged on a previously painted KMS buffer. Clear
    # all three complete reading rows, including the widest text and bars.
    layout = layout.replace("    clear_buffer(&buffer, background);",
                            "    if (!reuse_title) clear_buffer(&buffer, background);")
    title = layout[layout.index("    draw_text_centered"):layout.index("    int32_t readings_top")]
    layout = layout.replace(title, "    if (!reuse_title) {\n" + title + "    }\n")
    row = "        int32_t text_y = readings_top + axis * reading_stride;"
    layout = layout.replace(row, row + """
        if (reuse_title)
            fill_rect(&buffer, 0, text_y, buffer.width, 9 * text_scale + bar_height, background);""")
    (output / "layout.inc").write_text(layout, encoding="utf-8")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit("prepare.py UPSTREAM_DIR OUTPUT_DIR")
    prepare(Path(sys.argv[1]), Path(sys.argv[2]))
