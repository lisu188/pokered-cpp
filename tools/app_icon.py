"""Convert the cartridge's 16 by 16 item sprite for SDL3 and Windows."""

import struct


# Transparent background and three opaque shades, in ARGB order.
COLORS = (0, 0xfffff5dc, 0xffdc3835, 0xff291c28)
SIZES = (16, 32, 48, 64, 128, 256)


def decode_sprite(data):
    """Four Game Boy tiles, each with a low and high bit plane per row."""
    if len(data) != 64:
        raise ValueError("A 16 by 16 sprite needs four complete tiles")
    pixels = []
    for y in range(16):
        for x in range(16):
            tile = 2 * (y // 8) + (x // 8)
            row = 16 * tile + 2 * (y % 8)
            bit = 7 - (x % 8)
            shade = (data[row] >> bit & 1) | ((data[row + 1] >> bit & 1) << 1)
            pixels.append(COLORS[shade])
    return pixels


def header(pixels):
    rows = []
    for i in range(0, 256, 8):
        rows.append("    " + ", ".join(f"0x{v:08x}u" for v in pixels[i:i + 8]) + ",")
    return ("// Private generated file. Do not redistribute.\n"
            "#pragma once\n#include <array>\n#include <cstdint>\n\n"
            "namespace red::translated {\n"
            "inline constexpr std::array<std::uint32_t, 256> icon{\n" +
            "\n".join(rows) + "\n};\n} // namespace red::translated\n")


def bitmap(pixels, side):
    # A Windows icon stores bottom-up BGRA followed by a one-bit AND mask.
    stride = (side + 31) // 32 * 4
    rgb = bytearray()
    mask = bytearray(side * stride)
    for row in range(side):
        y = 15 - row * 16 // side
        for col in range(side):
            color = pixels[y * 16 + col * 16 // side]
            rgb.extend(struct.pack("<I", color))
            if color == 0:
                mask[row * stride + col // 8] |= 0x80 >> (col % 8)
    info = struct.pack("<IiiHHIIiiII", 40, side, side * 2, 1, 32, 0, len(rgb), 0, 0, 0, 0)
    return info + rgb + mask


def windows_icon(pixels):
    table = bytearray(struct.pack("<HHH", 0, 1, len(SIZES)))
    offset = 6 + 16 * len(SIZES)
    images = bytearray()
    for side in SIZES:
        image = bitmap(pixels, side)
        table.extend(struct.pack("<BBBBHHII", side % 256, side % 256, 0, 0,
                                 1, 32, len(image), offset + len(images)))
        images.extend(image)
    return bytes(table + images)
