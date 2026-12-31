# Copyright (c) 2026 p4rol
#
# Permission to use, copy, modify, and distribute this software for any
# purpose with or without fee is hereby granted, provided that the above
# copyright notice and this permission notice appear in all copies.
#
# THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
# WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
# MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
# ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
# WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
# ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
# OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
#
# A screen of the terminal as an SVG picture of a terminal window, for the
# README. The input is "tmux capture-pane -e -p": text, SGR colour codes,
# and line drawing as the VT100 letters between SO and SI, or as the UTF-8
# box characters; run it in a UTF-8 locale for those. Lines are drawn
# as paths on the grid of the cells, and each run of text has the width of
# its cells, so that the columns stay in line in any monospace font. The
# same input always gives the same bytes.
#
#   awk -v title=TITLE -v cols=80 -v rows=24 -f tools/screen_svg.awk \
#       capture > picture.svg

function esc(s) {
	gsub(/&/, "\\&amp;", s)
	gsub(/</, "\\&lt;", s)
	gsub(/>/, "\\&gt;", s)
	gsub(/"/, "\\&quot;", s)
	return s
}

# sgr CODES: change the current attributes.
function sgr(codes,    n, i, a, c) {
	if (codes == "")
		codes = "0"
	n = split(codes, a, ";")
	for (i = 1; i <= n; i++) {
		c = a[i] + 0
		if (c == 0) {
			fg = -1; bg = -1; bold = 0; rev = 0; und = 0
		} else if (c == 1)
			bold = 1
		else if (c == 22)
			bold = 0
		else if (c == 4)
			und = 1
		else if (c == 24)
			und = 0
		else if (c == 7)
			rev = 1
		else if (c == 27)
			rev = 0
		else if (c >= 30 && c <= 37)
			fg = c - 30
		else if (c == 39)
			fg = -1
		else if (c >= 40 && c <= 47)
			bg = c - 40
		else if (c == 49)
			bg = -1
		else if (c >= 90 && c <= 97)
			fg = c - 90 + 8
		else if (c >= 100 && c <= 107)
			bg = c - 100 + 8
		else if ((c == 38 || c == 48) && a[i + 1] == 5) {
			if (c == 38)
				fg = a[i + 2] + 0
			else
				bg = a[i + 2] + 0
			i += 2
		}
	}
}

# colour N DEFAULT: the colour of palette entry N, or DEFAULT for -1.
function colour(n, def) {
	if (n < 0)
		return def
	if (n in pal)
		return pal[n]
	return def
}

BEGIN {
	if (cols == "")
		cols = 80
	if (rows == "")
		rows = 24
	# A dark palette, as in the pictures of the other tools.
	split("#000000 #cd3131 #0dbc79 #e5e510 #2472c8 #bc3fbc #11a8cd " \
	    "#e5e5e5 #666666 #f14c4c #23d18b #f5f543 #3b8eea #d670d6 " \
	    "#29b8db #ffffff", p, " ")
	for (i = 1; i <= 16; i++)
		pal[i - 1] = p[i]
	deffg = "#d4d4d4"
	defbg = "#1e1e1e"
	fg = -1; bg = -1; bold = 0; rev = 0; und = 0; acs = 0
	# The VT100 line drawing set: the lines, and the rest as text.
	line["q"] = "lr"; line["x"] = "ud"; line["l"] = "rd"; line["k"] = "ld"
	line["m"] = "ru"; line["j"] = "lu"; line["t"] = "udr"; line["u"] = "udl"
	line["w"] = "lrd"; line["v"] = "lru"; line["n"] = "lrud"
	glyph["-"] = "\342\206\221"; glyph["."] = "\342\206\223"
	glyph["+"] = "\342\206\222"; glyph[","] = "\342\206\220"
	glyph["`"] = "\342\227\206"; glyph["f"] = "\302\260"
	glyph["g"] = "\302\261"; glyph["~"] = "\302\267"
	glyph["y"] = "\342\211\244"; glyph["z"] = "\342\211\245"
	# The UTF-8 box characters, as the VT100 letters of the same lines.
	box["\342\224\200"] = "q"; box["\342\224\202"] = "x"
	box["\342\224\214"] = "l"; box["\342\224\220"] = "k"
	box["\342\224\224"] = "m"; box["\342\224\230"] = "j"
	box["\342\224\234"] = "t"; box["\342\224\244"] = "u"
	box["\342\224\254"] = "w"; box["\342\224\264"] = "v"
	box["\342\224\274"] = "n"
	r = 0
}

{
	sub(/\r$/, "")
	r++
	c = 0
	s = $0
	while (s != "") {
		ch = substr(s, 1, 1)
		if (ch == "\033" && substr(s, 2, 1) == "[") {
			if (match(s, /^\033\[[0-9;]*[A-Za-z]/)) {
				seq = substr(s, 3, RLENGTH - 3)
				if (substr(s, RLENGTH, 1) == "m")
					sgr(seq)
				s = substr(s, RLENGTH + 1)
				continue
			}
		}
		s = substr(s, 2)
		if (ch == "\016") { acs = 1; continue }
		if (ch == "\017") { acs = 0; continue }
		if (ch == "\033")
			continue
		if (ch == "\t") {
			do {
				put(" ")
			} while (c % 8 != 0)
			continue
		}
		put(ch)
	}
}

# put CH: one cell at row r, column c, with the current attributes.
function put(ch,    f, b) {
	if (c >= cols)
		return
	f = colour(fg, bold ? "#ffffff" : deffg)
	b = colour(bg, "")
	if (rev) {
		b = colour(fg, deffg)
		f = colour(bg, defbg)
	}
	cell[r, c] = ch
	cfg[r, c] = f
	cbg[r, c] = b
	cbold[r, c] = bold
	cund[r, c] = und
	cacs[r, c] = acs
	if (!acs && (ch in box)) {
		cell[r, c] = box[ch]
		cacs[r, c] = 1
	}
	c++
}

END {
	size = 14		# font size in pixels
	cw = 8.4		# width of one cell
	lh = 20			# height of one cell
	pad = 16
	bar = 32		# title bar
	w = int(pad * 2 + cols * cw + 0.5)
	h = bar + pad + rows * lh + pad
	x0 = pad
	y0 = bar + pad

	printf "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%d\" " \
	    "height=\"%d\" viewBox=\"0 0 %d %d\" role=\"img\" " \
	    "aria-label=\"%s\">\n", w, h, w, h, esc(title)
	printf "<title>%s</title>\n", esc(title)
	printf "<rect width=\"%d\" height=\"%d\" rx=\"8\" fill=\"%s\"/>\n",
	    w, h, defbg
	printf "<rect width=\"%d\" height=\"%d\" rx=\"8\" fill=\"#323232\"/>\n",
	    w, bar
	printf "<rect y=\"%d\" width=\"%d\" height=\"8\" fill=\"#323232\"/>\n",
	    bar - 8, w
	printf "<circle cx=\"20\" cy=\"16\" r=\"6\" fill=\"#ff5f57\"/>\n"
	printf "<circle cx=\"40\" cy=\"16\" r=\"6\" fill=\"#febc2e\"/>\n"
	printf "<circle cx=\"60\" cy=\"16\" r=\"6\" fill=\"#28c840\"/>\n"
	printf "<text x=\"%d\" y=\"21\" fill=\"#a0a0a0\" " \
	    "font-family=\"sans-serif\" font-size=\"13\" " \
	    "text-anchor=\"middle\">%s</text>\n", w / 2, esc(title)

	# Backgrounds: one rectangle for each run of one colour in a row.
	for (i = 1; i <= r; i++) {
		j = 0
		while (j < cols) {
			b = ((i, j) in cbg) ? cbg[i, j] : ""
			if (b == "") { j++; continue }
			k = j
			while (k < cols && ((i, k) in cbg) && cbg[i, k] == b)
				k++
			printf "<rect x=\"%.1f\" y=\"%d\" width=\"%.1f\" " \
			    "height=\"%d\" fill=\"%s\"/>\n", x0 + j * cw,
			    y0 + (i - 1) * lh, (k - j) * cw, lh, b
			j = k
		}
	}

	# Lines: from the middle of the cell to the sides it joins, one path
	# for each colour.
	np = 0
	for (i = 1; i <= r; i++)
		for (j = 0; j < cols; j++) {
			if (!((i, j) in cell) || !cacs[i, j] ||
			    !(cell[i, j] in line))
				continue
			f = cfg[i, j]
			if (!(f in path)) {
				path[f] = ""
				pord[++np] = f
			}
			mx = x0 + j * cw + cw / 2
			my = y0 + (i - 1) * lh + lh / 2
			sides = line[cell[i, j]]
			if (index(sides, "l"))
				path[f] = path[f] sprintf("M%.1f %.1fH%.1f",
				    x0 + j * cw, my, mx)
			if (index(sides, "r"))
				path[f] = path[f] sprintf("M%.1f %.1fH%.1f",
				    mx, my, x0 + (j + 1) * cw)
			if (index(sides, "u"))
				path[f] = path[f] sprintf("M%.1f %dV%.1f",
				    mx, y0 + (i - 1) * lh, my)
			if (index(sides, "d"))
				path[f] = path[f] sprintf("M%.1f %.1fV%d",
				    mx, my, y0 + i * lh)
		}
	for (q = 1; q <= np; q++)
		printf "<path d=\"%s\" stroke=\"%s\" stroke-width=\"1.4\" " \
		    "fill=\"none\"/>\n", path[pord[q]], pord[q]

	# Text: one run for each word of cells with one colour and weight; its
	# width is that of its cells. Blanks are not text, so that no viewer
	# can join them.
	printf "<g font-family=\"ui-monospace, SFMono-Regular, Menlo, " \
	    "Consolas, 'DejaVu Sans Mono', monospace\" font-size=\"%d\">\n", size
	for (i = 1; i <= r; i++) {
		y = y0 + (i - 1) * lh + size + 1
		j = 0
		while (j < cols) {
			if (!((i, j) in cell)) { j++; continue }
			ch = cell[i, j]
			if (cacs[i, j] && (ch in line)) { j++; continue }
			if (cacs[i, j] && ch == "a") {
				printf "<rect x=\"%.1f\" y=\"%d\" width=\"%.1f\" " \
				    "height=\"%d\" fill=\"%s\" " \
				    "fill-opacity=\"0.5\"/>\n", x0 + j * cw,
				    y0 + (i - 1) * lh, cw, lh, cfg[i, j]
				j++
				continue
			}
			if (ch == " " && !cacs[i, j]) { j++; continue }
			f = cfg[i, j]
			bw = cbold[i, j]
			uw = cund[i, j]
			k = j
			txt = ""
			while (k < cols && ((i, k) in cell) && cfg[i, k] == f &&
			    cbold[i, k] == bw && cund[i, k] == uw &&
			    !(cell[i, k] == " " && !cacs[i, k]) &&
			    !(cacs[i, k] && (cell[i, k] in line ||
			    cell[i, k] == "a"))) {
				t = cell[i, k]
				if (cacs[i, k])
					t = (t in glyph) ? glyph[t] : t
				txt = txt t
				k++
			}
			printf "<text x=\"%.1f\" y=\"%d\" fill=\"%s\"%s%s " \
			    "textLength=\"%.1f\" lengthAdjust=\"spacingAndGlyphs\">" \
			    "%s</text>\n", x0 + j * cw, y, f,
			    bw ? " font-weight=\"bold\"" : "",
			    uw ? " text-decoration=\"underline\"" : "", (k - j) * cw,
			    esc(txt)
			j = k
		}
	}
	printf "</g>\n</svg>\n"
}
