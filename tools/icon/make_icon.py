"""T-217 app icon "blueprint": a relay (IEC coil left, normally open contact right) in white line art on a navy
tile, an amber contact blade and a light-blue dashed mechanical link.

The icon is a list of simple shapes on a 256 x 256 grid. The script writes the SVG master (CircuitSim.svg) and the
hand-tuned 16 px version (CircuitSim_16.svg), renders the same geometry with Pillow (no SVG renderer needed) and
writes:
	apps/CircuitSim/AppIcon.ico, apps/CircuitSimCli/AppIcon.ico   16, 24, 32, 48, 64, 128, 256 px
	core/resources/icons/app/AppIcon_<n>.png                       the same sizes, the window icon (icons.qrc)
	tools/icon/preview.png                                         every size on a light and a dark background
16 and 24 px are drawn on their pixel grid (1 px lines); the larger sizes use the master geometry.

Shapes:
	("rrect", x, y, w, h, r, fill)
	("line", [(x, y), ...], fill, width)     round caps and joins
	("circle", cx, cy, r, fill)
fill is "#RRGGBB" or ("grad", top, bottom, y0, y1) for a vertical gradient.

Run (Pillow only): python tools/icon/make_icon.py
"""
import os

from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
SIZES = [16, 24, 32, 48, 64, 128, 256]
ICOS = [os.path.join(ROOT, "apps", "CircuitSim", "AppIcon.ico"), os.path.join(ROOT, "apps", "CircuitSimCli", "AppIcon.ico")]
PNG_DIR = os.path.join(ROOT, "core", "resources", "icons", "app")

NAVY = "#101B33"
NAVY2 = "#1C2E57"
SKY = "#7FB2FF"
AMBER = "#FFB000"
WHITE = "#FFFFFF"
G_NAVY = ("grad", NAVY2, NAVY, 16, 240)


def px(grid, col, row, w=1, h=1, fill=WHITE):
	"""Pixel-grid rectangle for the small sizes (1 px = 256 / grid units)."""
	u = 256 / grid
	return ("rrect", col * u, row * u, w * u, h * u, 0, fill)


def glyph(size):
	"""Master geometry: coil at x 84, contact at x 188, terminals at y 44 and 204."""
	w = 10 if size >= 64 else 8
	xc, xk, y0, y1, hw, hh, b = 84, 188, 44, 204, 40, 32, 32
	cy = (y0 + y1) / 2
	s = [
		("line", [(xc - hw, cy - hh), (xc + hw, cy - hh), (xc + hw, cy + hh), (xc - hw, cy + hh), (xc - hw, cy - hh)], WHITE, w),
		("line", [(xc, y0), (xc, cy - hh)], WHITE, w),
		("line", [(xc, cy + hh), (xc, y1)], WHITE, w),
		("line", [(xk, y0), (xk, cy - b + 4)], WHITE, w),
		("line", [(xk, cy + b), (xk, y1)], WHITE, w),
	]
	tip = (xk - b - 2, cy - b - 4)
	t = b / (cy + b - tip[1])
	x, x1 = xc + hw + 12, xk + (tip[0] - xk) * t - 8
	while x + 4 <= x1:  # the dashed link from the coil to the blade
		s.append(("line", [(x, cy), (min(x + 4, x1), cy)], SKY, w - 2))
		x += 16
	s.append(("line", [(xk, cy + b), tip], AMBER, w + 2))
	if size >= 48:
		s += [("circle", x, y, w, WHITE) for x in (xc, xk) for y in (y0, y1)]
	return s


def glyph16():
	"""1 px line work: coil cols 3..7, contact at col 12, rows 2..13."""
	g, c0, k = 16, 3, 12
	return [
		px(g, c0, 6, 5, 1), px(g, c0, 9, 5, 1), px(g, c0, 6, 1, 4), px(g, c0 + 4, 6, 1, 4),
		px(g, c0 + 2, 2, 1, 4), px(g, c0 + 2, 10, 1, 4), px(g, k, 10, 1, 4), px(g, k, 2, 1, 3),
		px(g, k - 1, 8, 1, 2, AMBER), px(g, k - 2, 6, 1, 2, AMBER), px(g, k - 3, 4, 1, 2, AMBER),
	]


def glyph24():
	"""1 px line work: coil cols 4..10 rows 9..14, contact at col 17, rows 3..20, one link dash."""
	g, c0, k = 24, 4, 17
	return [
		px(g, c0, 9, 7, 1), px(g, c0, 14, 7, 1), px(g, c0, 9, 1, 6), px(g, c0 + 6, 9, 1, 6),
		px(g, c0 + 3, 3, 1, 6), px(g, c0 + 3, 15, 1, 6), px(g, k, 15, 1, 6), px(g, k, 3, 1, 5),
		px(g, 12, 11, 1, 2, SKY),
		px(g, k - 1, 13, 1, 2, AMBER), px(g, k - 2, 11, 1, 2, AMBER), px(g, k - 3, 9, 1, 2, AMBER), px(g, k - 4, 7, 1, 2, AMBER),
	]


def icon(size):
	if size == 16:
		return [("rrect", 0, 0, 256, 256, 48, G_NAVY)] + glyph16()
	if size == 24:
		return [("rrect", 0, 0, 256, 256, 44, G_NAVY)] + glyph24()
	return [("rrect", 16, 16, 224, 224, 44, G_NAVY)] + glyph(size)


# ---- SVG ----------------------------------------------------------------------
def svg_of(shapes):
	defs, body, ids = [], [], {}

	def paint(fill):
		if isinstance(fill, str):
			return fill
		if fill not in ids:
			ids[fill] = f"g{len(ids)}"
			_, c0, c1, y0, y1 = fill
			defs.append(f'    <linearGradient id="{ids[fill]}" gradientUnits="userSpaceOnUse" x1="0" y1="{y0}" x2="0" y2="{y1}"><stop offset="0" stop-color="{c0}"/><stop offset="1" stop-color="{c1}"/></linearGradient>')
		return f"url(#{ids[fill]})"

	def n(v):
		return f"{v:g}"

	for s in shapes:
		kind = s[0]
		if kind == "rrect":
			_, x, y, w, h, r, fill = s
			body.append(f'  <rect x="{n(x)}" y="{n(y)}" width="{n(w)}" height="{n(h)}" rx="{n(r)}" fill="{paint(fill)}"/>')
		elif kind == "line":
			_, pts, fill, width = s
			body.append(f'  <polyline points="{" ".join(f"{x:.1f},{y:.1f}" for x, y in pts)}" fill="none" stroke="{paint(fill)}" stroke-width="{width}" stroke-linecap="round" stroke-linejoin="round"/>')
		elif kind == "circle":
			_, cx, cy, r, fill = s
			body.append(f'  <circle cx="{cx}" cy="{cy}" r="{r}" fill="{paint(fill)}"/>')
	out = ['<svg xmlns="http://www.w3.org/2000/svg" width="256" height="256" viewBox="0 0 256 256">']
	if defs:
		out += ["  <defs>"] + defs + ["  </defs>"]
	return "\n".join(out + body + ["</svg>"]) + "\n"


# ---- Pillow -------------------------------------------------------------------
def rgb(c):
	return tuple(int(c[i:i + 2], 16) for i in (1, 3, 5))


def colour_layer(fill, big, k):
	if isinstance(fill, str):
		return Image.new("RGBA", (big, big), rgb(fill) + (255,))
	_, c0, c1, y0, y1 = fill
	a, b = rgb(c0), rgb(c1)
	col = Image.new("RGBA", (1, big))
	for y in range(big):
		t = min(1.0, max(0.0, (y / k - y0) / (y1 - y0)))
		col.putpixel((0, y), tuple(round(a[i] + (b[i] - a[i]) * t) for i in range(3)) + (255,))
	return col.resize((big, big), Image.NEAREST)


def render(shapes, size):
	big = size * 16 if size <= 64 else 1024
	k = big / 256
	img = Image.new("RGBA", (big, big), (0, 0, 0, 0))
	for s in shapes:
		mask = Image.new("L", (big, big), 0)
		d = ImageDraw.Draw(mask)
		kind = s[0]
		if kind == "rrect":
			_, x, y, w, h, r, fill = s
			d.rounded_rectangle([round(x * k), round(y * k), round((x + w) * k) - 1, round((y + h) * k) - 1], radius=r * k, fill=255)
		elif kind == "line":
			_, pts, fill, width = s
			p = [(x * k, y * k) for x, y in pts]
			w = width * k
			d.line(p, fill=255, width=round(w))
			for x, y in p:  # round joins and caps
				d.ellipse([x - w / 2, y - w / 2, x + w / 2 - 1, y + w / 2 - 1], fill=255)
		elif kind == "circle":
			_, cx, cy, r, fill = s
			d.ellipse([(cx - r) * k, (cy - r) * k, (cx + r) * k - 1, (cy + r) * k - 1], fill=255)
		layer = colour_layer(fill, big, k)
		layer.putalpha(mask)
		img.alpha_composite(layer)
	return img.resize((size, size), Image.BOX)  # BOX keeps grid-aligned edges crisp


def preview(images):
	"""Every size at 1:1, then 16, 24 and 32 px enlarged 4x; light half on top, dark half below."""
	zoomed = [16, 24, 32]
	pad = 16
	row_h = 256 + 2 * pad + 20
	width = pad + sum(s + pad for s in SIZES) + sum(s * 4 + pad for s in zoomed)
	sheet = Image.new("RGBA", (width, 2 * row_h), "#F3F3F3")
	d = ImageDraw.Draw(sheet)
	d.rectangle([0, row_h, width, 2 * row_h], fill="#1F1F1F")
	font = ImageFont.load_default()
	for half, fg in enumerate(["#202020", "#E0E0E0"]):
		oy = half * row_h
		x = pad
		for size in SIZES:
			sheet.alpha_composite(images[size], (x, oy + pad + 20 + 256 - size))
			d.text((x, oy + 4), str(size), fill=fg, font=font)
			x += size + pad
		for size in zoomed:
			sheet.alpha_composite(images[size].resize((size * 4, size * 4), Image.NEAREST), (x, oy + pad + 20 + 256 - size * 4))
			d.text((x, oy + 4), f"{size} x4", fill=fg, font=font)
			x += size * 4 + pad
	return sheet


def main():
	with open(os.path.join(HERE, "CircuitSim.svg"), "w", encoding="utf-8", newline="\n") as f:
		f.write(svg_of(icon(256)))
	with open(os.path.join(HERE, "CircuitSim_16.svg"), "w", encoding="utf-8", newline="\n") as f:
		f.write(svg_of(icon(16)))
	images = {size: render(icon(size), size) for size in SIZES}
	os.makedirs(PNG_DIR, exist_ok=True)
	for size in SIZES:
		images[size].save(os.path.join(PNG_DIR, f"AppIcon_{size}.png"), optimize=True)
	largest = images[SIZES[-1]]
	for path in ICOS:
		largest.save(path, format="ICO", sizes=[(s, s) for s in SIZES], append_images=[images[s] for s in SIZES[:-1]])
	preview(images).save(os.path.join(HERE, "preview.png"))


if __name__ == "__main__":
	main()
