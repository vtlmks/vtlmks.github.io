#!/usr/bin/env python3
# Copyright (c) 2026 Peter Fors
# SPDX-License-Identifier: MIT

import csv
import io
import sys
import zipfile
from collections import defaultdict
from pathlib import Path
from statistics import median
from xml.sax.saxutils import escape

data = defaultdict(list)
with zipfile.ZipFile(sys.argv[1] if len(sys.argv) > 1 else "measurements.zip") as archive:
	for prefix in ("series", "fixed", "ascii"):
		for i in range(1, 4):
			with archive.open(f"{prefix}{i}.csv") as stream:
				for row in csv.DictReader(io.TextIOWrapper(stream, encoding="ascii")):
					key = row["scan"], int(row["size"]), int(row["accent"])
					data[key].append([int(row[k]) / int(row["calls"]) for k in ("cycles", "misses", "ns", "instructions")])

for key in sorted(data):
	values = data[key]
	if len(values) != 15:
		raise ValueError(key)
	if key[1:] == (32768, -1) or (key[2] == -4 and key[1] in (32768, 33024)) or key[2] in (20, 4116, 20500, 32532):
		groups = [values]
		if key in (("utf8", 32768, -1), ("ascii", 32768, -4)):
			groups = [[v for v in values if (v[1] >= 0.5) == high] for high in (False, True)]
		for group in filter(bool, groups):
			c, m, ns, ins = map(median, zip(*group))
			print(*key, f"n={len(group)} cycles={c:.3f} misses={m:.3f} ns={ns:.3f} instructions={ins:.2f} GB/s={key[1]/ns:.3f} B/cycle={key[1]/c:.3f}")

for n in range(96, 161):
	a = data["ascii", 256 * n, -4]
	p = data["paired", 256 * n, -4]
	if max(v[1] for v in a + p) < 0.5:
		delta = median(v[0] for v in a) - median(v[0] for v in p)
		print(f"{n} groups, all batches below 0.5 misses/call, per-group minus two accumulators = {delta:.3f} cycles/call")

placements = defaultdict(list)
positions = {}
with zipfile.ZipFile(sys.argv[1] if len(sys.argv) > 1 else "measurements.zip") as archive:
	for variant in ("layout", "reentry"):
		for i in range(1, 4):
			with archive.open(f"{variant}{i}.csv") as stream:
				for row in csv.DictReader(io.TextIOWrapper(stream, encoding="ascii")):
					layout = -5 - int(row["accent"])
					offsets = tuple(map(int, row["positions"].split()))
					if positions.setdefault(layout, offsets) != offsets:
						raise ValueError("Inconsistent positions")
					placements[variant, layout].append([int(row[k]) / int(row["calls"]) for k in ("ns", "cycles", "instructions", "misses")])

routes = {}
timings = {}
for layout in range(34):
	buffer = bytearray(b"x" * 32768)
	for pos in positions[layout]:
		if buffer[pos:pos+2] != b"xx":
			raise ValueError("Invalid character position")
		buffer[pos:pos+2] = b"\xc3\xa9"
	if min(positions[layout]) != 20 or buffer.decode().count("\u00e9") != 64:
		raise ValueError("Unexpected input")
	steps = []
	j = 64
	while j + 256 <= len(buffer):
		if buffer[j-3:j+256].isascii():
			steps.append("ascii")
			j += 256
			while j + 512 <= len(buffer) and buffer[j:j+512].isascii():
				steps.append("pair")
				j += 512
		else:
			steps.append("general")
			j += 256
	routes[layout] = steps
	for variant in ("layout", "reentry"):
		batches = placements[variant, layout]
		if len(batches) != 15:
			raise ValueError((variant, layout))
		timings[variant, layout] = list(map(median, zip(*batches)))
		ns, cycles, instructions, misses = timings[variant, layout]
		print(variant, layout, f"ns={ns:.3f} cycles={cycles:.2f} instructions={instructions:.1f} misses={misses:.3f}")
	print("groups", layout, steps.count("general"), "general,", steps.count("ascii"), "ASCII,", steps.count("pair"), "ASCII pairs")

for variant in ("layout", "reentry"):
	random_times = [timings[variant, i][0] for i in range(2, 34)]
	print(variant, "random layouts, min/median/max ns", min(random_times), median(random_times), max(random_times))

themes = {
	"light": "#ffffff #1f2328 #4b5764 #d8dee4 #798592 #08776c #246399 #536478 #a33b40",
	"dark": "#0d1117 #c9d1d9 #9198a1 #21262d #3d444d #42ad9e #669fc5 #778397 #c76b6b",
}

def label(x, y, value, size=18, anchor="start", bold=False):
	color = ink if bold else muted
	weight = 700 if bold else 400
	draw(f'<text x="{x}" y="{y}" text-anchor="{anchor}" font-size="{size}" fill="{color}" font-weight="{weight}">{escape(str(value))}</text>')

def line(x, y, end_x, end_y, color, width=1):
	draw(f'<line x1="{x:.2f}" y1="{y:.2f}" x2="{end_x:.2f}" y2="{end_y:.2f}" stroke="{color}" stroke-width="{width}"/>')

def begin(title, height):
	svg.clear()
	draw(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 680 {height}" font-family="DejaVu Sans, sans-serif">')
	draw(f'<title>{escape(title)}</title><rect width="100%" height="100%" fill="{bg}"/>')
	label(18, 33, title, 23, bold=True)
	label(18, 62, "Ryzen 9 9950X3D, CPU 9, boost on, 64 B aligned", 18)

def finish(name, y, note):
	label(18, y, "Clang 23.1.8, " + note, 16)
	draw("</svg>")
	Path(f"{name}-{theme}.svg").write_text("\n".join(svg) + "\n", encoding="utf-8")

def trace(points, color, radius):
	path = " ".join(f"{x:.2f},{median(ys):.2f}" for x, ys in points)
	draw(f'<polyline points="{path}" fill="none" stroke="{color}" stroke-width="2.4"/>')
	for x, ys in points:
		line(x, min(ys), x, max(ys), slate, 2)
		draw(f'<circle cx="{x:.2f}" cy="{median(ys):.2f}" r="{radius}" fill="{color}"/>')

svg = []
draw = svg.append
for theme, palette in themes.items():
	bg, ink, muted, grid, border, teal, blue, slate, red = palette.split()
	begin("Reading and validating 32 KiB of ASCII", 506)
	rows = [
		("load8", "Eight loads", slate),
		("utf8", "UTF-8 (12 batches)", teal),
		("load", "Four loads", slate),
		("utf8", "UTF-8 (3 batches)", red),
		("control", "ASCII + C0 test", blue),
		("lines", "ASCII + LF count", blue),
		("structural", "ASCII + JSON bytes", blue),
		("bytes", "LF, byte counters", blue),
	]
	for tick in range(0, 601, 100):
		x = 211 + tick * 0.58
		line(x, 86, x, 398, border if tick == 0 else grid)
		label(x, 420, tick, 17, "middle")
	for i, (name, title, color) in enumerate(rows):
		values = [c for c, m, _, _ in data[name, 32768, -1] if name != "utf8" or (m >= 0.5) == (color == red)]
		y = 104 + i * 39
		label(199, y + 6, title, 18, "end")
		draw(f'<rect x="211" y="{y-11}" width="{median(values)*0.58:.2f}" height="22" fill="{color}"/>')
		label(660, y + 6, f"{median(values):.1f}", 18, "end", True)
	label(390, 451, "Core cycles per call", 19, "middle", True)
	finish("scans", 487, "medians of 15 batches except where indicated")

	begin("Branch misses by loop trip count", 875)
	label(18, 91, "Branch misses per call", 18, bold=True)
	panels = [
		("utf8", 256, -2, "UTF-8, advancing 256 B", teal),
		("load", 256, -2, "Four loads, advancing 256 B", slate),
		("load5", 320, -2, "Five loads, advancing 320 B", slate),
		("load", 256, -3, "Four loads, rereading the same 256 B", blue),
		("load5", 320, -3, "Five loads, rereading the same 320 B", blue),
	]
	for i, (name, step, mode, title, color) in enumerate(panels):
		base = 212 + i * 141
		label(55, base - 87, title, 18, bold=True)
		for tick in (0, 1, 2):
			y = base - tick * 35
			label(35, y + 6, tick, 16, "end")
			line(55, y, 637, y, grid)
		for tick in range(120, 145, 4):
			x = 55 + (tick - 120) * 24.25
			line(x, base - 70, x, base, grid)
			label(x, base + 23, tick, 16, "middle")
		trace([(55 + (n-120)*24.25, [base - v[1]*35 for v in data[name, step*n, mode]]) for n in range(120, 145)], color, 3.8)
	label(340, 830, "Loop iterations per call", 19, "middle", True)
	finish("trips", 860, "15 batches per point, median and full range")

	begin("Two ways to check for ASCII", 946)
	for i, (name, title, color) in enumerate([("ascii", "Per-group test", teal), ("paired", "Two accumulators", blue)]):
		top = 103 + i * 401
		label(18, top, title, 22, bold=True)
		for index, (quantity, base, scale, ticks) in enumerate([
			("Core cycles above the load limit per call", top + 199, 1.2, (0, 40, 80, 120)),
			("Branch misses per call", top + 348, 44, (0, 1, 2)),
		]):
			label(62, base - scale * ticks[-1] - 18, quantity, 17)
			for tick in ticks:
				y = base - tick * scale
				line(62, y, 638, y, grid)
				label(50, y + 6, tick, 16, "end")
			for tick in range(96, 161, 8):
				x = 62 + (tick - 96) * 9
				line(x, base - ticks[-1] * scale, x, base, grid)
				label(x, base + 23, tick, 16, "middle")
			points = []
			for n in range(96, 161):
				offset = 2 * n if index == 0 else 0
				points.append((62 + (n-96)*9, [base - (v[index] - offset) * scale for v in data[name, 256*n, -4]]))
			trace(points, color, 3)
	label(340, 911, "256-byte groups per call", 19, "middle", True)
	finish("ascii", 935, "15 batches per point, median and full range")

	begin("Moving one two-byte character through 32 KiB", 476)
	label(18, 98, "Core cycles per call", 18, bold=True)
	for tick in range(0, 2001, 500):
		y = 364 - tick * 0.121
		line(77, y, 650, y, grid)
		label(67, y + 6, tick, 17, "end")
	for tick in range(0, 33, 4):
		x = 77 + tick * 573 / 32
		line(x, 122, x, 364, grid)
		label(x, 390, tick, 17, "middle")
	trace([(77 + a*573/32768, [364 - v[0]*0.121 for v in data["utf8", 32768, a]]) for a in range(20, 32768, 256)], teal, 2)
	label(340, 425, "Byte offset of \u00e9 (KiB)", 19, "middle", True)
	finish("position", 458, "15 batches per point, median and full range")

	begin("Validating 32 KiB with 64 copies of \u00e9", 782)
	for x, color, title in [(35, teal, "Original UTF-8 validator"), (348, blue, "With ASCII re-entry")]:
		draw(f'<rect x="{x}" y="87" width="22" height="16" fill="{color}"/>')
		label(x + 32, 102, title, 18)
	for tick in range(0, 351, 50):
		x = 145 + tick * 1.24
		line(x, 125, x, 360, border if tick == 0 else grid)
		label(x, 383, tick, 17, "middle")
	for i, (title, layouts) in enumerate([("Uniform", [0]), ("Random", range(2, 34)), ("Clustered", [1])]):
		y = 161 + 80 * i
		label(130, y + 6, title, 18, "end")
		for variant, color, dy in [("layout", teal, -14), ("reentry", blue, 14)]:
			times = [timings[variant, j][0] for j in layouts]
			draw(f'<rect x="145" y="{y+dy-11}" width="{median(times)*1.24:.2f}" height="22" fill="{color}"/>')
			label(659, y + dy + 6, f"{median(times):.2f}", 18, "end", True)
	label(361, 412, "Nanoseconds per call", 18, "middle", True)
	label(18, 445, "Clang 23.1.8, median of 15 batches per layout", 16)
	label(18, 468, "Random bars show the median of 32 layout medians.", 16)
	line(18, 489, 662, 489, grid)
	label(18, 524, "Two random layouts with 49 general groups", 22, bold=True)
	keys = {"general": red, "ascii": slate, "pair": teal}
	for x, key, title in [(18, "general", "UTF-8, 256 B"), (224, "ascii", "ASCII, 256 B"), (443, "pair", "ASCII, 512 B")]:
		draw(f'<rect x="{x}" y="544" width="20" height="15" fill="{keys[key]}"/>')
		label(x + 29, 558, title, 17)
	for layout, y in [(2, 594), (20, 675)]:
		label(22, y, f"Layout {layout}, {routes[layout].count('pair')} successful 512 B scans", 17)
		label(658, y, f"{timings['reentry',layout][0]:.2f} ns", 17, "end", True)
		x = 22
		for step in routes[layout]:
			width = 10 if step == "pair" else 5
			draw(f'<rect x="{x}" y="{y+12}" width="{width-1}" height="26" fill="{keys[step]}"/>')
			x += width
	label(18, 749, "Each strip follows the input from byte 64 through byte 32,575.", 16)
	finish("placement", 770, "paths reconstructed from recorded offsets")
