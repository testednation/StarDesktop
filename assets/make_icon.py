"""Draws the StarDesktop icon (dark tile, orange window, taskbar with a start button) and writes
StarDesktop.ico, StarDesktop.png and the installer wizard bitmaps.  Needs Pillow:  pip install pillow
Run:  python make_icon.py"""
from PIL import Image, ImageDraw, ImageFont
import os

HERE = os.path.dirname(os.path.abspath(__file__))
ORANGE = (0xFF, 0x8C, 0x00, 255)
BG = (0x1E, 0x1E, 0x1E, 255)
PANEL = (0x2D, 0x2D, 0x30, 255)
BAND = (0x14, 0x14, 0x16, 255)
LIGHT = (0xE6, 0xE6, 0xE6, 255)
DIM = (0x5E, 0x5E, 0x66, 255)
S = 1024


def master():
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    tile = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(tile)
    d.rectangle([0, 0, S, S], fill=BG)
    # a window on the "desktop"
    d.rounded_rectangle([130, 120, 894, 610], radius=56, fill=PANEL, outline=ORANGE, width=26)
    d.rounded_rectangle([130, 120, 894, 262], radius=56, fill=ORANGE)
    d.rectangle([130, 200, 894, 262], fill=ORANGE)
    for i, cx in enumerate((214, 290, 366)):
        d.ellipse([cx - 24, 191 - 24, cx + 24, 191 + 24], fill=BG)
    # lines of "content"
    d.rounded_rectangle([200, 330, 700, 372], radius=20, fill=DIM)
    d.rounded_rectangle([200, 412, 820, 454], radius=20, fill=DIM)
    d.rounded_rectangle([200, 494, 560, 536], radius=20, fill=DIM)
    # taskbar band along the bottom
    d.rectangle([0, 690, S, S], fill=BAND)
    d.rectangle([0, 690, S, 708], fill=ORANGE)
    d.rounded_rectangle([84, 772, 244, 932], radius=36, fill=ORANGE)       # start button
    d.rounded_rectangle([300, 772, 560, 932], radius=36, fill=LIGHT)       # open window
    d.rounded_rectangle([300, 912, 560, 932], radius=10, fill=ORANGE)
    d.rounded_rectangle([616, 772, 876, 932], radius=36, fill=DIM)
    # rounded tile mask
    mask = Image.new("L", (S, S), 0)
    ImageDraw.Draw(mask).rounded_rectangle([24, 24, S - 24, S - 24], radius=210, fill=255)
    img.paste(tile, (0, 0), mask)
    # thin lighter rim
    ImageDraw.Draw(img).rounded_rectangle([24, 24, S - 24, S - 24], radius=210, outline=(0x3F, 0x3F, 0x46, 255), width=8)
    return img


def font(size, bold=True):
    for name in ("segoeuib.ttf", "arialbd.ttf", "DejaVuSans-Bold.ttf", "DejaVuSans.ttf", "LiberationSans-Bold.ttf"):
        for base in ("", "/usr/share/fonts/truetype/dejavu/", "/usr/share/fonts/truetype/liberation/", "C:/Windows/Fonts/"):
            try:
                return ImageFont.truetype(base + name, size)
            except OSError:
                pass
    return ImageFont.load_default()


def wizard_large(icon):          # 164 x 314, shown on the welcome / finish pages of the installer
    w, h = 164, 314
    im = Image.new("RGB", (w, h), BG[:3])
    d = ImageDraw.Draw(im)
    d.rectangle([0, 0, w, 6], fill=ORANGE[:3])
    ic = icon.resize((112, 112), Image.LANCZOS)
    im.paste(ic, ((w - 112) // 2, 52), ic)
    d.text((w // 2, 190), "StarDesktop", font=font(20), fill=(0xE0, 0xE0, 0xE0), anchor="mm")
    d.text((w // 2, 216), "desktop shell", font=font(12), fill=(0x85, 0x85, 0x85), anchor="mm")
    d.rectangle([0, h - 10, w, h], fill=ORANGE[:3])
    return im


def wizard_small(icon):          # 55 x 58, top right corner of the other pages
    w, h = 55, 58
    im = Image.new("RGB", (w, h), (0xFF, 0xFF, 0xFF))
    ic = icon.resize((48, 48), Image.LANCZOS)
    im.paste(ic, (3, 5), ic)
    return im


def write_ico(master_img, path, sizes):
    """Sizes up to 128 px are stored as classic bitmaps (every resource compiler accepts them), 256 px as PNG."""
    import io, struct
    frames = []
    for s in sizes:
        buf = io.BytesIO()
        master_img.save(buf, format="ICO", sizes=[(s, s)], bitmap_format="png" if s >= 256 else "bmp")
        d = buf.getvalue()
        w, h, c, _, pl, bpp, size, off = struct.unpack("<BBBBHHII", d[6:22])
        frames.append((w, h, c, pl, bpp, d[off:off + size]))
    out = struct.pack("<HHH", 0, 1, len(frames))
    off = 6 + 16 * len(frames)
    for w, h, c, pl, bpp, data in frames:
        out += struct.pack("<BBBBHHII", w, h, c, 0, pl, bpp, len(data), off)
        off += len(data)
    out += b"".join(f[5] for f in frames)
    open(path, "wb").write(out)


if __name__ == "__main__":
    m = master()
    write_ico(m, os.path.join(HERE, "StarDesktop.ico"), [16, 24, 32, 48, 64, 128, 256])
    m.resize((256, 256), Image.LANCZOS).save(os.path.join(HERE, "StarDesktop.png"))
    m.resize((512, 512), Image.LANCZOS).save(os.path.join(HERE, "StarDesktop-512.png"))
    wizard_large(m).save(os.path.join(HERE, "wizard-large.bmp"))
    wizard_small(m).save(os.path.join(HERE, "wizard-small.bmp"))
    print("done")
