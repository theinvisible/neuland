"""Builds packaging/windows/neuland.ico from the app icon SVG (packaging/linux), the single source of the artwork.

Run it after changing the SVG and commit the result: the build only embeds the .ico and needs neither Python nor a
browser. Requires Pillow and Edge or Chrome (headless, as the SVG rasterizer).

    py -3 tools/make_ico.py
"""
import io
import os
import pathlib
import shutil
import struct
import subprocess
import sys
import tempfile

from PIL import Image

ROOT = pathlib.Path(__file__).resolve().parent.parent
SVG = ROOT / "packaging/linux/io.github.theinvisible.Neuland.svg"
ICO = ROOT / "packaging/windows/neuland.ico"
SIZES = (16, 20, 24, 32, 40, 48, 64, 128, 256)  # 100..200 % display scaling of the 16/24/32 px shell icons
RENDER = 1024


def find_browser() -> str:
    for base in ("ProgramFiles", "ProgramFiles(x86)", "LOCALAPPDATA"):
        for rel in ("Microsoft/Edge/Application/msedge.exe", "Google/Chrome/Application/chrome.exe"):
            exe = pathlib.Path(os.environ.get(base, ""), rel)
            if exe.is_file():
                return str(exe)
    for name in ("google-chrome", "chromium", "chromium-browser", "microsoft-edge"):
        if exe := shutil.which(name):
            return exe
    sys.exit("make_ico: neither Edge nor Chrome found")


def render() -> Image.Image:
    # ignore_cleanup_errors: browser helper processes may hold the profile for a moment after the exit.
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp:
        page, png = pathlib.Path(tmp, "icon.html"), pathlib.Path(tmp, "icon.png")
        page.write_text(f'<body style="margin:0"><img src="{SVG.as_uri()}" '
                        f'style="display:block;width:{RENDER}px;height:{RENDER}px">', encoding="utf-8")
        subprocess.run([find_browser(), "--headless", "--disable-gpu", "--hide-scrollbars",
                        "--allow-file-access-from-files", "--force-device-scale-factor=1",
                        "--default-background-color=00000000", f"--user-data-dir={pathlib.Path(tmp, 'profile')}",
                        f"--window-size={RENDER},{RENDER}", f"--screenshot={png}", page.as_uri()],
                       check=True, capture_output=True, timeout=60)
        return Image.open(png).convert("RGBA")


def dib(im: Image.Image) -> bytes:
    """32-bit bitmap as icons store it: double height, bottom-up BGRA, then the 1-bit mask (0 = use alpha)."""
    n = im.width
    header = struct.pack("<IiiHHIIiiII", 40, n, n * 2, 1, 32, 0, 0, 0, 0, 0, 0)
    pixels = im.transpose(Image.Transpose.FLIP_TOP_BOTTOM).tobytes("raw", "BGRA")
    return header + pixels + bytes((n + 31) // 32 * 4 * n)


def main() -> None:
    full = render()
    if full.size != (RENDER, RENDER) or full.getpixel((0, 0))[3] != 0 or full.getpixel((RENDER // 2, 60))[3] != 255:
        sys.exit("make_ico: unexpected render (size, transparent corner or opaque background is wrong)")
    images = []
    for n in SIZES:
        im = full.resize((n, n), Image.Resampling.LANCZOS)
        if n < 256:
            images.append(dib(im))
        else:  # PNG only for 256 px, the customary layout: older shell code reads small sizes as bitmaps
            buf = io.BytesIO()
            im.save(buf, "PNG", optimize=True)
            images.append(buf.getvalue())
    directory, offset = struct.pack("<HHH", 0, 1, len(SIZES)), 6 + 16 * len(SIZES)
    for n, data in zip(SIZES, images):
        directory += struct.pack("<BBBBHHII", n % 256, n % 256, 0, 0, 1, 32, len(data), offset)
        offset += len(data)
    ICO.parent.mkdir(parents=True, exist_ok=True)
    ICO.write_bytes(directory + b"".join(images))
    print(f"{ICO.relative_to(ROOT)}: {offset} bytes, sizes {SIZES}")


if __name__ == "__main__":
    main()
