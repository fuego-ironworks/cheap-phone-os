"""Compile trusted trusted four-line YAML mappings into a freestanding C header."""
from itertools import groupby
from math import ceil, cos, hypot, radians, sin, sqrt
from pathlib import Path
import re
import sys


def manifest(stem):
    source = Path(__file__).with_name(stem + ".yaml")
    # Strict YAML subset. The executable must be the corresponding ramdisk file.
    match = re.fullmatch(
        r'name: ([A-Za-z ]{1,16})\npath: (/[a-z-]+)\n'
        r'icon: (gauge|folder|chat)\naccent: "#([a-fA-F0-9]{6})"\n?',
        source.read_text(encoding="ascii"))
    if not match or match[2] != "/" + stem:
        raise ValueError(f"invalid manifest or executable in {source}")
    name, path, icon, accent = match.groups()
    if not name.strip() or set(name) - FONT.keys() or text_width(name) > 130:
        raise ValueError(f"unsupported or oversized display name in {source}")
    return name, path, icon, accent


def arc(x, y, r, start=0, stop=360):
    return [(x + r*cos(radians(a)), y + r*sin(radians(a)))
            for a in range(start, stop+1, 5)]


# Rounded, proportional lettering. Coordinates use a twelve-unit cap height.
FONT = {
    ' ': (4,),
    'C': (10, arc(5,6,5,42,317)),
    'M': (11, [(0,12),(0,0),(5.5,7),(11,0),(11,12)]),
    'r': (6, [(0,4),(0,12)], [(0,7),(3,4),(6,4)]),
    'A': (10, [(0,12),(5,0),(10,12)], [(2,8),(8,8)]),
    'F': (8, [(0,12),(0,0),(8,0)], [(0,6),(6,6)]),
    'S': (8, [(8,1),(6,0),(3,0)] + arc(3,3,3,90,270)[::-1] +
          arc(5,9,3,-90,90) + [(2,12),(0,11)]),
    'T': (9, [(0,0),(9,0)], [(4.5,0),(4.5,12)]),
    'a': (8, arc(4,8,4), [(8,4),(8,12)]),
    'c': (7, arc(4,8,4,50,310)),
    'e': (8, [(7,11)] + arc(4,8,4,45,360) + [(0,8)]),
    'f': (5, [(1,12)] + arc(4,3,3,180,270) + [(5,0)], [(0,4),(5,4)]),
    'g': (8, arc(4,8,4), [(8,4)] + arc(4,12,4,0,135)),
    'h': (7, [(0,0),(0,12)], arc(3.5,7.5,3.5,180,360) + [(7,12)]),
    'i': (0, [(0,4),(0,12)], [(0,0),(0,.5)]),
    'l': (1, [(0,0),(0,11),(1,12)]),
    'm': (12, [(0,4),(0,12)], arc(3,7,3,180,360) + [(6,12)],
          arc(9,7,3,180,360) + [(12,12)]),
    'n': (7, [(0,4),(0,12)], arc(3.5,7.5,3.5,180,360) + [(7,12)]),
    'o': (8, arc(4,8,4)),
    'p': (8, arc(4,8,4), [(0,4),(0,16)]),
    'r': (5, [(0,4),(0,12)], arc(5,9,5,180,270)),
    's': (6, [(6,4.5),(4,4)] + arc(2,6,2,90,270)[::-1] +
          arc(4,10,2,-90,90) + [(2,12),(0,11.5)]),
    't': (5, [(1,1)] + arc(4,9,3,90,180)[::-1] + [(5,12)], [(0,4),(5,4)]),
    'w': (12, [(0,4),(3,12),(6,4),(9,12),(12,4)]),
}


def text_width(text):
    return sum(FONT[c][0] + 3 for c in text) - 3


def raster(name, icon, page):
    rows = [bytearray(720) for _ in range(1280)]

    def disk(x, y, radius, color):
        for j in range(ceil(y-radius), int(y+radius)+1):
            dx = sqrt(max(0, radius**2 - (j-y)**2))
            a, b = ceil(x-dx), int(x+dx)+1
            rows[j][a:b] = bytes([color]) * (b-a)

    def stroke(points, radius, color):
        for (x, y), (u, v) in zip(points, points[1:]):
            steps = max(1, ceil(hypot(u-x, v-y)))
            for i in range(steps+1):
                disk(x+(u-x)*i/steps, y+(v-y)*i/steps, radius, color)

    def label(text, y, scale, color):
        x = 360 - text_width(text)*scale/2
        for c in text:
            width, *lines = FONT[c]
            for line in lines:
                stroke([(x+a*scale, y+b*scale) for a, b in line], scale*.78, color)
            x += (width+3)*scale

    disk(360, 550, 179, 1)
    if icon == "gauge":
        stroke(arc(360, 576, 107, 150, 390), 10, 2)
        for angle in range(150, 391, 40):
            stroke([(360+r*cos(radians(angle)), 576+r*sin(radians(angle)))
                    for r in (80, 105)], 7, 2)
        stroke([(360,576),(418,535)], 10, 2)
        disk(360, 576, 24, 2)
        disk(360, 576, 7, 1)
    elif icon == "chat":
        stroke([(274,479),(446,479),(446,590),(354,590),(296,632),
                (296,590),(274,590),(274,479)], 14, 2)
        for x in (318,360,402):
            disk(x,535,10,2)
    else:
        stroke([(271,490),(328,490),(350,512),(449,512)], 19, 2)
        for y in range(490, 512):
            rows[y][252:329] = bytes([2])*77
        for y in range(512, 610):
            rows[y][252:469] = bytes([2])*217
        stroke([(271,609),(449,609)], 19, 2)
        stroke([(252,528),(468,528)], 6, 1)
    label(name, 785, 4.5, 3)
    label("Tap to open", 891, 2.5, 4)
    for i in range(3):
        x = 296 + i*64
        if i == page:
            stroke([(x-14,1108),(x+14,1108)], 8, 1)
        else:
            disk(x, 1108, 8, 5)
    label(("Swipe left", "Swipe left   Swipe right", "Swipe right")[page], 1162, 2.0, 4)

    for y, row in enumerate(rows):
        x = 0
        for color, pixels in groupby(row):
            n = len(list(pixels))
            if color:
                # A fixed vertical origin lets each run fit in one word.
                if not (256 <= y < 1280 and n < 512):
                    raise ValueError("run does not fit the Home format")
                yield (x, y - 256, n, color)
            x += n
        assert x == 720


def compile_catalog(output):
    apps = [manifest(stem) for stem in ("accelerometer", "material-files", "fastchat")]
    output.mkdir(parents=True, exist_ok=True)
    with (output / "catalog.h").open("w", encoding="ascii") as out:
        def emit(line):
            print(line, file=out)
        emit("#ifndef CHEAP_PHONE_CATALOG_H\n#define CHEAP_PHONE_CATALOG_H")
        emit("#define ACCEL_PAGE 0\n#define FILES_PAGE 1\n#define CHAT_PAGE 2\n#define APP_COUNT 3")
        emit("static const char *const app_paths[APP_COUNT] = { " +
             ", ".join(f'"{app[1]}"' for app in apps) + " };")
        emit("#define HOME_BG 0xff15171bu")
        emit("static const unsigned home_colors[APP_COUNT][6] = {")
        for _, _, _, accent in apps:
            emit("    { HOME_BG, 0xff" + accent + "u, 0xff182b32u, 0xfff6f7fau, 0xffb9c3d2u, 0xff66707au },")
        emit("};\n#define HOME_ORIGIN 256")
        emit("struct home_run { unsigned x:10, y:10, length:9, color:3; };")
        for i, (name, _, icon, _) in enumerate(apps):
            emit(f"static const struct home_run page_{i}[] = {{ /* {name} */")
            for run in raster(name, icon, i):
                emit("    {%d,%d,%d,%d}," % run)
            emit("    {0,0,0,0}\n};")
        emit("static const struct home_run *const home_pages[APP_COUNT] = { page_0, page_1, page_2 };")
        emit("#endif")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit("usage: python3 catalog.py OUTPUT_DIR")
    compile_catalog(Path(sys.argv[1]))
