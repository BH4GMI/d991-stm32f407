"""Compose before/after review sheets from render_ui_preview frames.

The preview writes each 192x64 logical screen as a 4x block replica (one
logical pixel is one solid 4x4 square, ink 0 / background 255).  Any
LANCZOS/BILINEAR/BICUBIC resize, including a same-size `Image.resize`, blurs
single-pixel glyph edges into grey halos and makes a correct screen look like
it lost pixels.  Every paste in this module is therefore a 1:1 copy; the only
allowed scaling is an integer NEAREST zoom of an already integer-scaled frame.

Usage:
    sheet = Sheet("标题")
    sheet.heading("修复前", "修复后")
    sheet.pair(before_bmp, after_bmp, caption, crop=(x0, y0, x1, y1))
    sheet.save("out.png")
"""

from PIL import Image, ImageDraw, ImageFont

FRAME_SCALE = 4  # render_ui_preview writes 4x4 block replicas
DEFAULT_FONT = r"C:\Windows\Fonts\msyh.ttc"
BOLD_FONT = r"C:\Windows\Fonts\msyhbd.ttc"


def load_frame(path):
    """Load a frame as pure black/white, keeping the 4x block structure."""
    image = Image.open(path).convert("L")
    return image.point(lambda value: 0 if value < 128 else 255)


def crop_logical(frame, box):
    """Crop by logical-screen coordinates (the frame is 4x scaled)."""
    x0, y0, x1, y1 = box
    return frame.crop((x0 * FRAME_SCALE, y0 * FRAME_SCALE,
                       x1 * FRAME_SCALE, y1 * FRAME_SCALE))


def zoom(frame, factor):
    """Integer NEAREST zoom; factor must be a positive integer."""
    if factor == 1:
        return frame.copy()
    if not isinstance(factor, int) or factor < 1:
        raise ValueError("zoom factor must be a positive integer")
    return frame.resize((frame.width * factor, frame.height * factor),
                        Image.NEAREST)


class Sheet:
    """Vertical flow of captions and image rows, pasted without resampling."""

    def __init__(self, title, pad=14, width=None):
        self.pad = pad
        self.rows = []
        self.title = title
        self._font = ImageFont.truetype(DEFAULT_FONT, 15)
        self._bold = ImageFont.truetype(BOLD_FONT, 17)
        self._pending_heading = None
        self._width_hint = width

    def heading(self, before_text, after_text):
        self._pending_heading = (before_text, after_text)

    def pair(self, before, after, caption, stacked=True):
        """Add a before/after pair; `stacked` puts the after image below."""
        self.rows.append(("pair", before, after, caption, stacked))

    def strip(self, images, caption=None):
        self.rows.append(("strip", images, None, caption, True))

    def _row_size(self, row):
        kind, a, b, caption, stacked = row
        height = 0
        width = 0
        if kind == "pair":
            width = max(a.width, b.width) if stacked else a.width + 12 + b.width
            height = a.height + b.height + 12 if stacked else max(a.height, b.height)
        else:
            width = sum(image.width + 12 for image in a) - 12
            height = max(image.height for image in a)
        return width, height, caption is not None

    def save(self, path):
        pad = self.pad
        width = 0
        height = 0
        for row in self.rows:
            row_width, row_height, has_caption = self._row_size(row)
            width = max(width, row_width)
            height += row_height + (26 if has_caption else 0) + 10
        width += pad * 2
        height += pad * 2 + 34
        sheet = Image.new("RGB", (width, height), (250, 250, 250))
        draw = ImageDraw.Draw(sheet)
        draw.text((pad, 8), self.title, font=self._bold, fill=(0, 0, 0))
        y = 40
        if self._pending_heading is not None:
            before_text, after_text = self._pending_heading
            draw.text((pad, y), before_text, font=self._bold, fill=(160, 40, 40))
            draw.text((pad + 12 + max(image.width for image in self.rows[0][1:2]
                                      if isinstance(image, Image.Image)),
                       y), after_text, font=self._bold, fill=(20, 110, 40))
            y += 26
        for row in self.rows:
            kind, a, b, caption, stacked = row
            if caption is not None:
                draw.text((pad, y), caption, font=self._font, fill=(0, 0, 0))
                y += 22
            if kind == "pair":
                if stacked:
                    sheet.paste(a.convert("RGB"), (pad, y))
                    y += a.height + 6
                    sheet.paste(b.convert("RGB"), (pad, y))
                    y += b.height
                else:
                    sheet.paste(a.convert("RGB"), (pad, y))
                    sheet.paste(b.convert("RGB"), (pad + a.width + 12, y))
                    y += max(a.height, b.height)
            else:
                x = pad
                for image in a:
                    sheet.paste(image.convert("RGB"), (x, y))
                    x += image.width + 12
                y += max(image.height for image in a)
            y += 10
        sheet.save(path)
        return path
