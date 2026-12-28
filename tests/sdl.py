#!/usr/bin/env python3
"""Exercise the actual SDL window, renderer and audio stream without a display."""

import hashlib
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


def image(bmp, scale):
    if bmp[:2] != b"BM" or len(bmp) < 54:
        raise ValueError("Missing or short BMP")
    start = struct.unpack_from("<I", bmp, 10)[0]
    width, height, planes, bits = struct.unpack_from("<iiHH", bmp, 18)
    if (width, abs(height), planes) != (160 * scale, 144 * scale, 1) or bits not in (24, 32):
        raise ValueError("Unexpected capture format or dimensions")
    pixel = bits // 8
    stride = (width * pixel + 3) & ~3
    if len(bmp) < start + stride * abs(height):
        raise ValueError("Truncated pixel data")
    source = bytearray(160 * 144)
    for y in range(abs(height)):
        row = start + (abs(height) - 1 - y if height > 0 else y) * stride
        for x in range(width):
            p = row + x * pixel
            b, g, r = bmp[p:p + 3]
            pos = (y // scale) * 160 + x // scale
            if (x % scale or y % scale) and source[pos] != b:
                raise ValueError(f"Non-integer scaling at {x},{y}")
            if r != g or r != b:
                raise ValueError(f"Unexpected color at {x},{y}")
            source[pos] = b
    return bytes(source)


def main():
    app = Path(sys.argv[1]).resolve()
    env = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_RENDER_DRIVER="software",
               SDL_AUDIO_DRIVER="dummy")
    with tempfile.TemporaryDirectory() as root:
        work = Path(root)
        save = work / "private slot" / "Red.sav"
        capture = work / "test frame.bmp"
        command = [str(app), "--hidden", "--frames", "800", "--scale", "3",
                   "--save", str(save), "--screenshot", str(capture)]
        subprocess.run(command, cwd=work, env=env, check=True, timeout=120)
        actual = image(capture.read_bytes(), 3)
        expected = "d2d49c73be8a039c793ad7b92e37ac8bb8f5075e18e8ae1c5f1adcea549c70d1"
        if hashlib.sha256(actual).hexdigest() != expected:
            raise RuntimeError("Unexpected frame 800")
        if save.parent.exists():
            raise RuntimeError("The intro created a save")
        save.parent.mkdir()
        original = b"incomplete test save"
        save.write_bytes(original)
        capture.unlink()
        rejected = subprocess.run(command, cwd=work, env=env, timeout=120)
        if rejected.returncode != 1 or save.read_bytes() != original or capture.exists():
            raise RuntimeError("An invalid save was not safely rejected")
    print("SDL3 readback, pixel scaling and save protection passed.")


if __name__ == "__main__":
    main()
