"""Unit tests of mkdiagrams.py: stable output, every wire in picture and table, pull-ups, series resistors and ties
present, pins = firmware and datasheets.

Run: python -m unittest test_mkdiagrams   (in tools/diagrams)
"""
import contextlib
import io
import os
import re
import tempfile
import unittest
import xml.etree.ElementTree as ET

import mkdiagrams as mk

SVG_NS = "{http://www.w3.org/2000/svg}"
INC_DIR = os.path.join(mk.HERE, "..", "..", "firmware", "include")

# Pull-ups per diagram: wire key -> (value, rail)
EXPECTED_PULLUPS = {
    "wiring-minimal": {"cs": ("10 kΩ", "5V")},
    "wiring-nor": {"cs": ("10 kΩ", "5V")},
    "wiring-serial2": {},
}
# Series resistors per diagram: wire key -> value
EXPECTED_SERIES = {
    "wiring-minimal": {"miso": "2.2 kΩ"},
    "wiring-nor": {},
    "wiring-serial2": {},
}
# Chip pins tied straight to the module's 3.3 V or GND
EXPECTED_TIES = {
    "wiring-minimal": set(),
    "wiring-nor": {(("nor", "WP"), "3V3"), (("nor", "HOLD"), "3V3"), (("reg", "GND"), "GND"),
                   (("buf", "GND"), "GND")},
    "wiring-serial2": set(),
}
EXPECTED_HOPS = {"wiring-minimal": 0, "wiring-nor": 0, "wiring-serial2": 0}
# SO-8 pin numbers of the NOR flash (W25Q128JV / MX25L128 datasheets)
SO8 = {"CS": 1, "SO": 2, "WP": 3, "GND": 4, "SI": 5, "SCK": 6, "HOLD": 7, "VCC": 8}
# CD4050 / 74HC4050: input pin -> output pin of the same gate; VCC pin 1, GND pin 8
GATES_4050 = {3: 2, 5: 4, 7: 6, 9: 10, 11: 12, 14: 15}


def diagrams():
    return [make() for make in mk.DIAGRAMS]


def header_bit(name, fn):
    """Bit number of a '#define NAME (1<<n)' or '#define NAME 0x..' (single bit) in firmware/include/fn."""
    with open(os.path.join(INC_DIR, fn), encoding="utf-8") as f:
        src = f.read()
    m = re.search(r"#define\s+%s\s+\(1<<(\d)\)" % name, src)
    if m:
        return int(m.group(1))
    m = re.search(r"#define\s+%s\s+0x([0-9A-Fa-f]+)\b" % name, src)
    if not m:
        raise AssertionError("%s not found in %s" % (name, fn))
    v = int(m.group(1), 16)
    if v & (v - 1):
        raise AssertionError("%s is not a single bit" % name)
    return v.bit_length() - 1


def pullup_boxes(d, p):
    """Areas a pull-up symbol covers above its wire point (see mkdiagrams.svg_pullup): the resistor with its bar and
    text, and the value label, each as (x0, y0, x1, y1)."""
    y = mk.pullup_y(d, p)
    return [(p.x - 10, y - 50, p.x + 10, y - 4), (p.x + 8, y - 25, p.x + 44, y - 11)]


def series_box(d, s):
    """Area of a series resistor and its value label, as (x0, y0, x1, y1)."""
    y = mk.series_y(d, s)
    return (s.x - mk.SERIES_W / 2 - 4, y - mk.SERIES_H / 2 - 16, s.x + mk.SERIES_W / 2 + 4, y + mk.SERIES_H / 2)


def tie_box(d, t):
    """Area of a tie from the pin (exclusive) to its bar and text, as (x0, y0, x1, y1)."""
    bx, by = mk.tie_geometry(d, t)
    p = d.pin(t.end)
    if p.side == "left":
        return (bx - 30, by - 10, p.x - 6, by + 10)
    if p.side == "right":
        return (p.x + 6, by - 10, bx + 30, by + 10)
    if p.side == "top":
        return (bx - 12, by - 18, bx + 12, p.y - 6)
    return (bx - 12, p.y + 6, bx + 12, by + 18)


def hits(box, seg):
    x0, y0, x1, y1 = box
    (u1, v1), (u2, v2) = seg
    return max(min(u1, u2), x0) <= min(max(u1, u2), x1) and max(min(v1, v2), y0) <= min(max(v1, v2), y1)


def boxes_overlap(a, b):
    return max(a[0], b[0]) <= min(a[2], b[2]) and max(a[1], b[1]) <= min(a[3], b[3])


def section(md, start, ends):
    if start not in md:
        return ""
    part = md.split(start, 1)[1]
    for e in ends:
        part = part.split(e, 1)[0]
    return part


def rows_of(part, head):
    return [[c.strip() for c in line.strip().strip("|").split("|")]
            for line in part.splitlines() if line.startswith("| ") and not line.startswith(head)]


def table_rows(md):
    """Rows of the board wire table: lists of cells."""
    part = md.split("**Inside the module**", 1)[0].split("**Pins tied", 1)[0].split("**Pull-up resistors**", 1)[0]
    return [[c.strip() for c in line.strip().strip("|").split("|")]
            for line in part.splitlines() if re.match(r"\| \d+ \|", line)]


def inner_rows(md):
    return rows_of(section(md, "**Inside the module**", ["**Pins tied", "**Pull-up resistors**"]), "| #")


def tie_rows(md):
    return rows_of(section(md, "**Pins tied to 3.3 V or GND**", ["**Pull-up resistors**"]), "| Chip pin")


def pullup_rows(md):
    return rows_of(section(md, "**Pull-up resistors**", ["**Series resistor**", "**Power**"]), "| Line")


def series_rows(md):
    return rows_of(section(md, "**Series resistor**", ["**Power**"]), "| Line")


class StableOutput(unittest.TestCase):
    def test_two_runs_identical(self):
        with tempfile.TemporaryDirectory() as a, tempfile.TemporaryDirectory() as b:
            names = mk.generate(a)
            self.assertEqual(names, mk.generate(b))
            self.assertEqual(len(names), 2 * len(mk.DIAGRAMS))
            for n in names:
                with open(os.path.join(a, n), "rb") as f:
                    x = f.read()
                with open(os.path.join(b, n), "rb") as f:
                    self.assertEqual(x, f.read(), n)
                self.assertNotIn(b"\r", x, n)
                self.assertTrue(x.endswith(b"\n"), n)
                x.decode("utf-8")

    def test_check_mode(self):
        with tempfile.TemporaryDirectory() as d, contextlib.redirect_stdout(io.StringIO()):
            mk.generate(d)
            self.assertEqual(mk.check(d), 0)
            with open(os.path.join(d, "wiring-nor.svg"), "a", encoding="utf-8", newline="\n") as f:
                f.write(" ")
            self.assertEqual(mk.check(d), 1)
            mk.generate(d)
            with open(os.path.join(d, "wiring-old.md"), "w") as f:
                f.write("x\n")
            self.assertEqual(mk.check(d), 1)

    def test_check_missing_dir(self):
        with tempfile.TemporaryDirectory() as d, contextlib.redirect_stdout(io.StringIO()) as out:
            self.assertEqual(mk.check(os.path.join(d, "nothing")), 1)
        self.assertIn("directory missing", out.getvalue())

    def test_doc_splice(self):
        blocks = mk.doc_blocks()
        names = [n for n, _ in blocks]
        self.assertEqual(names, [make().name for make in mk.DIAGRAMS])
        parts = ["# Guide", ""]
        for n in names:
            begin, end = mk.block_markers(n)
            parts += ["text before " + n, begin, "old table", end, "text after " + n]
        doc = "\n".join(parts) + "\n"
        new, missing = mk.splice_doc(doc, blocks)
        self.assertEqual(missing, [])
        self.assertNotIn("old table", new)
        for n, body in blocks:
            begin, end = mk.block_markers(n)
            self.assertIn(begin + "\n\n" + body + "\n" + end, new)
            self.assertIn("text before " + n, new)
            self.assertIn("text after " + n, new)
        self.assertEqual(mk.splice_doc(new, blocks), (new, []))   # stable
        _, missing = mk.splice_doc("no markers\n", blocks)
        self.assertEqual(missing, names)
        with tempfile.TemporaryDirectory() as d, contextlib.redirect_stdout(io.StringIO()):
            mk.generate(d)
            path = os.path.join(d, "guide.md")
            with open(path, "w", encoding="utf-8", newline="\n") as f:
                f.write(doc)
            self.assertEqual(mk.check(d, path), 1)
            self.assertEqual(mk.update_doc(path), [])
            self.assertEqual(mk.check(d, path), 0)
            self.assertEqual(mk.check(d, os.path.join(d, "missing.md")), 1)

    def test_shipped_guide_has_all_tables(self):
        text = mk.read_text(mk.DEFAULT_DOC)
        for n, _ in mk.doc_blocks():
            for marker in mk.block_markers(n):
                self.assertEqual(text.count(marker), 1, marker)

    def test_shipped_files_up_to_date(self):
        with contextlib.redirect_stdout(io.StringIO()) as out:
            self.assertEqual(mk.check(mk.DEFAULT_OUT, mk.DEFAULT_DOC), 0, out.getvalue())

    def test_no_private_paths_or_chip_names(self):
        # published files: no local drive paths; adapters named generically
        for d in diagrams():
            for body in (mk.render_svg(d), mk.render_md(d)):
                self.assertNotRegex(body, r"[A-Za-z]:\\")
                self.assertNotIn("CH340", body)


class PictureAndTable(unittest.TestCase):
    def test_every_wire_in_svg_and_table(self):
        for d in diagrams():
            root = ET.fromstring(mk.render_svg(d).encode("utf-8"))
            paths = {p.get("id"): p for p in root.iter(SVG_NS + "path") if (p.get("id") or "").startswith("wire-")}
            self.assertEqual(sorted(paths), sorted("wire-" + w.key for w in d.wires), d.name)
            md = mk.render_md(d)
            outer = [w for w in d.wires if not w.inner()]
            inner = [w for w in d.wires if w.inner()]
            rows = table_rows(md)
            self.assertEqual(len(rows), len(outer), d.name)
            self.assertEqual(len(inner_rows(md)), len(inner), d.name)
            texts = [t.text for t in root.iter(SVG_NS + "text")]
            for w, row in zip(outer, rows):
                p = paths["wire-" + w.key]
                self.assertEqual(p.get("stroke"), mk.COLOURS[w.colour])
                self.assertEqual(p.get("data-from"), "Z80M board " + w.a[1])
                self.assertEqual(row[1], w.colour)
                self.assertEqual(row[2], d.pin(w.a).cell)
                self.assertTrue(row[2].startswith(w.a[1] + " "), row[2])
                self.assertEqual(row[4], "%s: %s" % (d.modules[w.b[0]].name, d.pin(w.b).cell))
            for w, row in zip(inner, inner_rows(md)):
                self.assertEqual(row[1], w.colour)
                self.assertEqual(row[2], "%s: %s" % (d.modules[w.a[0]].name, d.pin(w.a).cell))
                self.assertEqual(row[4], "%s: %s" % (d.modules[w.b[0]].name, d.pin(w.b).cell))
            for w in d.wires:
                self.assertIn(d.pin(w.a).label, texts)
                self.assertIn(d.pin(w.b).label, texts)

    def test_colours_unique_per_diagram(self):
        for d in diagrams():
            by_colour = {}
            for w in d.wires:
                by_colour.setdefault(w.colour, set()).add(w.net)
            for colour, nets in by_colour.items():
                self.assertEqual(len(nets), 1, "%s: colour %s used for %s" % (d.name, colour, nets))
            for w in d.wires:
                if w.net in mk.RAIL_COLOURS:
                    self.assertEqual(w.colour, mk.RAIL_COLOURS[w.net])
                else:
                    self.assertNotIn(w.colour, mk.RAIL_COLOURS.values())

    def test_pullups_present(self):
        for d in diagrams():
            exp = EXPECTED_PULLUPS[d.name]
            self.assertEqual({p.wire: (p.value, p.to) for p in d.pullups}, exp, d.name)
            root = ET.fromstring(mk.render_svg(d).encode("utf-8"))
            groups = {g.get("data-wire"): g for g in root.iter(SVG_NS + "g") if (g.get("id") or "").startswith("pullup-")}
            self.assertEqual(sorted(groups), sorted(exp), d.name)
            for key, (value, to) in exp.items():
                self.assertEqual(groups[key].get("data-value"), value)
                self.assertEqual(groups[key].get("data-to"), to)
                self.assertIn(value, [t.text for t in groups[key].iter(SVG_NS + "text")])
            md = mk.render_md(d)
            self.assertIn("**Pull-up resistors**", md)
            rows = pullup_rows(md)
            self.assertEqual(len(rows), len(exp), d.name)
            for p, row in zip(d.pullups, rows):
                w = d.wire(p.wire)
                self.assertEqual(row[0], "%s (%s)" % (w.net, w.a[1]))
                self.assertEqual(row[1], p.value + " pull-up to 5 V")
                self.assertTrue(row[2] and row[3])
            for w, row in zip([w for w in d.wires if not w.inner()], table_rows(md)):
                self.assertEqual(row[5] != "-", w.key in exp, "%s/%s" % (d.name, w.key))
                if w.key in exp:
                    self.assertIn(exp[w.key][0] + " pull-up to 5 V", row[5])

    def test_series_present(self):
        for d in diagrams():
            exp = EXPECTED_SERIES[d.name]
            self.assertEqual({s.wire: s.value for s in d.series}, exp, d.name)
            root = ET.fromstring(mk.render_svg(d).encode("utf-8"))
            groups = {g.get("data-wire"): g for g in root.iter(SVG_NS + "g") if (g.get("id") or "").startswith("series-")}
            self.assertEqual(sorted(groups), sorted(exp), d.name)
            for key, value in exp.items():
                self.assertEqual(groups[key].get("data-value"), value)
                self.assertIn(value, [t.text for t in groups[key].iter(SVG_NS + "text")])
                self.assertIn(LEGEND_SERIES_WORD, " ".join(d.legend))
            md = mk.render_md(d)
            rows = series_rows(md)
            self.assertEqual(len(rows), len(exp), d.name)
            for s, row in zip(d.series, rows):
                self.assertEqual(row[1], s.value + " in series")
                self.assertTrue(row[2] and row[3])
            for w, row in zip([w for w in d.wires if not w.inner()], table_rows(md)):
                if w.key in exp:
                    self.assertIn(exp[w.key] + " series resistor", row[3])

    def test_ties_present(self):
        for d in diagrams():
            exp = EXPECTED_TIES[d.name]
            self.assertEqual({(t.end, t.to) for t in d.ties}, exp, d.name)
            root = ET.fromstring(mk.render_svg(d).encode("utf-8"))
            groups = [g for g in root.iter(SVG_NS + "g") if (g.get("id") or "").startswith("tie-")]
            self.assertEqual(sorted((g.get("data-pin"), g.get("data-to")) for g in groups),
                             sorted(("%s %s" % (d.modules[m].name, k), to) for (m, k), to in exp), d.name)
            for g in groups:
                to = g.get("data-to")
                self.assertEqual([t.text for t in g.iter(SVG_NS + "text")], [to])
                for ln in g.iter(SVG_NS + "line"):
                    self.assertEqual(ln.get("stroke"), mk.COLOURS[mk.RAIL_COLOURS[to]])
            rows = tie_rows(mk.render_md(d))
            self.assertEqual(len(rows), len(exp), d.name)
            for t, row in zip(d.ties, rows):
                self.assertEqual(row[0], "%s: %s" % (d.modules[t.end[0]].name, d.pin(t.end).cell))
                self.assertEqual(row[1], "3.3 V" if t.to == "3V3" else "GND")
                self.assertTrue(row[2] and row[3])
            for t in d.ties:
                self.assertFalse(d.pin(t.end).nc)
                for w in d.wires:
                    self.assertNotIn(t.end, (w.a, w.b), "%s: %s is tied and wired" % (d.name, t.key))


LEGEND_SERIES_WORD = "series resistor"


class PinsMatchFirmware(unittest.TestCase):
    def test_jp4_and_jp3_port_pins(self):
        want = {
            "JP4.2": "PB%d" % header_bit("PINB_SCK", "pins.h"),
            "JP4.3": "PB%d" % header_bit("PINB_MOSI", "pins.h"),
            "JP4.4": "PB%d" % header_bit("PINB_CS_SD", "pins.h"),
            "JP4.5": "PB%d" % header_bit("PINB_MISO", "pins.h"),
            "JP3.1": "PD%d" % header_bit("PIND_RXD", "pins.h"),
            "JP3.2": "PD%d" % header_bit("PIND_TXD", "pins.h"),
        }
        self.assertEqual(want["JP4.4"], "PB1")
        board = mk.board_module(set())
        for k, port in want.items():
            self.assertIn("(%s)" % port, board.pins[k].cell, k)

    def test_jp5_soft_serial_pins(self):
        # JP5: pin 1 VCC, pins 2-9 = IC4 GPB0-7, pin 10 GND
        tx = header_bit("PORT_JP5_TXD", "port.h")
        rx = header_bit("PORT_JP5_RXD", "port.h")
        d = mk.diagram_serial2()
        self.assertEqual(d.wire("tx2").a, ("board", "JP5.%d" % (tx + 2)))
        self.assertEqual(d.wire("rx2").a, ("board", "JP5.%d" % (rx + 2)))
        self.assertIn("GPB%d" % tx, d.pin(d.wire("tx2").a).cell)
        self.assertIn("GPB%d" % rx, d.pin(d.wire("rx2").a).cell)
        self.assertEqual(d.wire("gnd").a, ("board", "JP5.10"))

    def test_board_ends(self):
        for d in diagrams():
            for w in d.wires:
                if w.inner():
                    self.assertIn(w.a[0], d.modules)
                    continue
                self.assertEqual(w.a[0], "board")
                lab = d.pin(w.a).cell
                if w.net == "5V":
                    self.assertEqual(w.a[1], "JP4.1")
                elif w.net == "GND":
                    self.assertIn(w.a[1], ("JP4.6", "JP3.3", "JP5.10"))
                    self.assertIn("GND", lab)
                else:
                    self.assertIn(w.net, lab, "%s/%s" % (d.name, w.key))

    def test_uart_crossed(self):
        for d in diagrams():
            for w in d.wires:
                if w.b[0] != "uart" or w.net == "GND":
                    continue
                board = d.pin(w.a).cell
                self.assertEqual(w.b[1], "RXD" if ("TXD" in board or "TX " in board) else "TXD", w.key)

    def test_spi_names(self):
        # JP4 pin name = module pin name on the SD module; through the buffer on the NOR module
        sd = mk.diagram_minimal()
        for w in sd.wires:
            if w.a[1].startswith("JP4."):
                self.assertTrue(sd.pin(w.a).cell.split(" ", 1)[1].startswith(w.b[1]), w.key)
        nor = mk.diagram_nor()
        chain = {"JP4.2": "SCK", "JP4.3": "SI", "JP4.4": "CS"}
        for k, flash_pin in chain.items():
            into = [w for w in nor.wires if w.a == ("board", k)][0]
            self.assertEqual(into.b[0], "buf")
            gate_in = int(nor.pin(into.b).label.split()[0])
            out = [w for w in nor.wires if w.b == ("nor", flash_pin)][0]
            self.assertEqual(out.a[0], "buf")
            self.assertEqual(int(nor.pin(out.a).label.split()[0]), GATES_4050[gate_in], k)
        self.assertEqual([w for w in nor.wires if w.a == ("board", "JP4.5")][0].b, ("nor", "SO"))

    def test_so8_and_4050_pin_numbers(self):
        d = mk.diagram_nor()
        for k, p in d.modules["nor"].pins.items():
            self.assertTrue(p.label.endswith("(pin %d)" % SO8[k]), k)
        buf = d.modules["buf"].pins
        self.assertEqual(buf["VCC"].label, "1 VCC")
        self.assertEqual(buf["GND"].label, "8 GND")
        for k in ("A1", "A2", "A3"):
            self.assertIn(int(buf[k].label.split()[0]), GATES_4050)
        self.assertEqual({w.b for w in d.wires if w.net == "3V3"}, {("buf", "VCC"), ("nor", "VCC")})


class Geometry(unittest.TestCase):
    def test_wires_orthogonal_and_on_pins(self):
        for d in diagrams():
            for w in d.wires:
                pts = mk.wire_points(d, w)
                a, b = d.pin(w.a), d.pin(w.b)
                self.assertEqual(pts[0], (a.x, a.y))
                self.assertEqual(pts[-1], (b.x, b.y))
                for (x1, y1), (x2, y2) in mk.segments(pts):
                    self.assertTrue(x1 == x2 or y1 == y2, "%s/%s" % (d.name, w.key))
                    for x, y in ((x1, y1), (x2, y2)):
                        self.assertTrue(0 < x < d.width and 70 < y < d.height - 70, "%s/%s" % (d.name, w.key))
                self.assertFalse(a.nc or b.nc, "%s/%s ends on a pin drawn as not connected" % (d.name, w.key))

    def test_no_overlap_between_nets(self):
        for d in diagrams():
            segs = [(w, s) for w in d.wires for s in mk.segments(mk.wire_points(d, w))]
            for i, (w, ((x1, y1), (x2, y2))) in enumerate(segs):
                for o, ((u1, v1), (u2, v2)) in segs[i + 1:]:
                    if o.net == w.net:
                        continue
                    if y1 == y2 == v1 == v2:
                        lo, hi = max(min(x1, x2), min(u1, u2)), min(max(x1, x2), max(u1, u2))
                        self.assertGreaterEqual(lo, hi, "%s: %s and %s overlap" % (d.name, w.key, o.key))
                    if x1 == x2 == u1 == u2:
                        lo, hi = max(min(y1, y2), min(v1, v2)), min(max(y1, y2), max(v1, v2))
                        self.assertGreaterEqual(lo, hi, "%s: %s and %s overlap" % (d.name, w.key, o.key))

    def test_hops(self):
        for d in diagrams():
            n = sum(len(v) for v in mk.crossings(d).values())
            self.assertEqual(n, EXPECTED_HOPS[d.name], d.name)
            self.assertEqual(mk.render_svg(d).count(" A%d %d " % (mk.HOP_R, mk.HOP_R)), n, d.name)

    def test_pullups_clear_of_other_wires(self):
        for d in diagrams():
            for p in d.pullups:
                for box in pullup_boxes(d, p):
                    for w in d.wires:
                        for seg in mk.segments(mk.wire_points(d, w)):
                            self.assertFalse(hits(box, seg), "%s: pull-up %s touches wire %s" % (d.name, p.key, w.key))

    def test_series_clear_of_other_wires(self):
        for d in diagrams():
            for s in d.series:
                box = series_box(d, s)
                for w in d.wires:
                    if w.key == s.wire:
                        continue
                    for seg in mk.segments(mk.wire_points(d, w)):
                        self.assertFalse(hits(box, seg), "%s: series %s touches wire %s" % (d.name, s.key, w.key))
                for p in d.pullups:
                    for pb in pullup_boxes(d, p):
                        self.assertFalse(boxes_overlap(box, pb), "%s: %s touches %s" % (d.name, s.key, p.key))

    def test_ties_clear_of_wires_and_pullups(self):
        for d in diagrams():
            for t in d.ties:
                box = tie_box(d, t)
                for w in d.wires:
                    for seg in mk.segments(mk.wire_points(d, w)):
                        self.assertFalse(hits(box, seg), "%s: tie %s touches wire %s" % (d.name, t.key, w.key))
                for p in d.pullups:
                    for pb in pullup_boxes(d, p):
                        self.assertFalse(boxes_overlap(box, pb), "%s: tie %s touches pull-up %s" % (d.name, t.key,
                                                                                                    p.key))

    def test_modules_do_not_overlap(self):
        for d in diagrams():
            ms = [d.modules[k] for k in d.module_order]
            for i, a in enumerate(ms):
                for b in ms[i + 1:]:
                    self.assertFalse(boxes_overlap((a.x, a.y, a.x + a.w, a.y + a.h), (b.x, b.y, b.x + b.w, b.y + b.h)),
                                     "%s: %s and %s overlap" % (d.name, a.key, b.key))

    def test_white_background(self):
        for d in diagrams():
            root = ET.fromstring(mk.render_svg(d).encode("utf-8"))
            bg = [r for r in root.iter(SVG_NS + "rect")][0]
            self.assertEqual(bg.get("id"), "background")
            self.assertEqual(bg.get("fill"), "#ffffff")
            self.assertEqual((bg.get("width"), bg.get("height")), (str(d.width), str(d.height)))


if __name__ == "__main__":
    unittest.main()
