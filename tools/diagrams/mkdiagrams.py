#!/usr/bin/env python3
"""mkdiagrams.py - wiring diagrams (SVG) and pin tables (Markdown) for the Z80M hardware guide.

One data model per diagram (modules with pins, wires pin to pin, pull-up and series resistors, ties, notes) produces
both the picture and the table, so the two cannot drift apart. Python 3 standard library only; the SVG is written as
text. The output is deterministic (fixed order, no time stamps), so the generated files can live in the repository and
a test can compare.

Usage:
  mkdiagrams.py [--out DIR] [--doc FILE]   write wiring-*.svg and wiring-*.md into DIR (default: docs/images of the
                                           repository) and copy the tables into FILE (default: docs/hardware.md)
  mkdiagrams.py --check DIR [--doc FILE]   generate into a temporary directory and compare with DIR and the tables
                                           in FILE; exit 1 on any difference ('--doc -' = files only)

In docs/hardware.md each table sits between the lines "<!-- wiring-<name>: begin (generated ...) -->" and
"<!-- wiring-<name>: end -->"; the script replaces what is between them and leaves the rest of the guide alone.

Diagrams (the pin names follow the firmware: firmware/include/pins.h, port.h):
  wiring-minimal  Z80M board + SD card module on JP4 + USB-TTL adapter (console) on JP3
  wiring-nor      option: 16 MB SPI NOR flash module on JP4 instead of the SD card module
  wiring-serial2  option: second USB-TTL adapter on JP5 (soft serial port, 9600 baud)
"""
import argparse
import os
import sys
import tempfile
from xml.sax.saxutils import escape

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_OUT = os.path.normpath(os.path.join(HERE, "..", "..", "docs", "images"))
DEFAULT_DOC = os.path.normpath(os.path.join(HERE, "..", "..", "docs", "hardware.md"))

# ---------------------------------------------------------------------------------------------------------------------
# Colours. Every wire colour has a name for the table; red, orange and black are reserved for 5V, 3V3 and GND.

COLOURS = {
    "red": "#d32f2f",
    "black": "#212121",
    "orange": "#ef6c00",
    "gold": "#c79100",
    "green": "#2e7d32",
    "blue": "#1565c0",
    "purple": "#7b1fa2",
    "brown": "#6d4c41",
    "pink": "#f06292",
    "teal": "#00897b",
    "magenta": "#ad1457",
    "navy": "#283593",
    "olive": "#9e9d24",
}
RAIL_COLOURS = {"5V": "red", "3V3": "orange", "GND": "black"}
GREY = "#9e9e9e"
TEXT = "#212121"
TEXT_SOFT = "#555555"
PIN_GOLD = "#c9a227"
HOP_R = 6
FONT = "Segoe UI, Helvetica, Arial, sans-serif"


def num(v):
    """Coordinates as text: integers without a decimal point, everything else with one decimal (byte-stable)."""
    if abs(v - round(v)) < 1e-9:
        return str(int(round(v)))
    return "%.1f" % v


# ---------------------------------------------------------------------------------------------------------------------
# Data model


class Pin:
    def __init__(self, key, label, x, y, side, nc=False, cell=None):
        self.key = key          # name used by wires ("JP4.1", "VCC", ...)
        self.label = label      # text next to the pin
        self.x = x
        self.y = y
        self.side = side        # "left", "right", "top", "bottom": the block edge the pin sits on
        self.nc = nc            # drawn as "not connected"
        self.cell = cell if cell is not None else label     # text in the table


class Header:
    def __init__(self, caption, x, y, w, h, cx, cy, anchor="middle", squares=()):
        self.caption = caption  # header name drawn next to the strip
        self.x, self.y, self.w, self.h = x, y, w, h
        self.cx, self.cy, self.anchor = cx, cy, anchor
        self.squares = list(squares)    # (x, y) of pins drawn only as squares (header not wired in any diagram)


class Module:
    def __init__(self, key, name, title, lines, x, y, w, h, fill, pins, dark=False, title_y=None, headers=()):
        self.key = key          # id in the model ("board", "sd", ...)
        self.name = name        # name in the table ("SD card module", ...)
        self.title = title
        self.lines = lines      # smaller text lines under the title
        self.x, self.y, self.w, self.h = x, y, w, h
        self.fill = fill
        self.dark = dark
        self.pins = {p.key: p for p in pins}
        self.pin_order = [p.key for p in pins]
        self.title_y = title_y
        self.headers = list(headers)


class Enclosure:
    def __init__(self, key, label, x, y, w, h):
        self.key = key          # a dashed frame around the parts of one plug-on module
        self.label = label
        self.x, self.y, self.w, self.h = x, y, w, h


class Wire:
    def __init__(self, key, net, colour, a, b, route, signal, note=""):
        self.key = key
        self.net = net          # electrical net ("5V", "GND", "CS", ...): only wires of different nets may cross
        self.colour = colour    # key of COLOURS
        self.a = a              # (module key, pin key) - the board end (or, inside a module, the driving end)
        self.b = b              # (module key, pin key) - the module end
        self.route = route      # waypoints: ("x", value) = go horizontally to x, ("y", value) = vertically to y
        self.signal = signal    # signal text in the table
        self.note = note

    def inner(self):
        """True for a wire inside a plug-on module (neither end on the board)."""
        return self.a[0] != "board"


class Pullup:
    def __init__(self, key, wire, x, value, to, cell, board_ref, why=""):
        self.key = key
        self.wire = wire        # key of the wire it sits on (on a horizontal segment, drawn upwards)
        self.x = x
        self.value = value
        self.to = to            # rail it pulls to ("5V")
        self.cell = cell        # where it sits, for the wire table
        self.board_ref = board_ref
        self.why = why


class Series:
    def __init__(self, key, wire, x, value, board_ref, why=""):
        self.key = key
        self.wire = wire        # key of the wire it sits in (on a horizontal segment)
        self.x = x              # centre of the resistor
        self.value = value
        self.board_ref = board_ref
        self.why = why


class Tie:
    def __init__(self, key, end, to, why, board):
        self.key = key
        self.end = end          # (module key, pin key) of a chip pin
        self.to = to            # "3V3" or "GND" of the module
        self.why = why
        self.board = board      # how the author's module does it


TIE_LEN = 30               # length of the short tie line drawn at a chip pin
SERIES_W, SERIES_H = 28, 12


class Diagram:
    def __init__(self, name, heading, title, subtitle, width, height, modules, wires, pullups, legend, md_intro,
                 md_unconnected, md_pullups, md_power, md_checks, ties=(), series=(), enclosures=()):
        self.name = name
        self.heading = heading
        self.title = title
        self.subtitle = subtitle
        self.width = width
        self.height = height
        self.modules = {m.key: m for m in modules}
        self.module_order = [m.key for m in modules]
        self.wires = wires
        self.pullups = pullups
        self.legend = legend
        self.md_intro = md_intro
        self.md_unconnected = md_unconnected
        self.md_pullups = md_pullups
        self.md_power = md_power
        self.md_checks = md_checks
        self.ties = list(ties)
        self.series = list(series)
        self.enclosures = list(enclosures)

    def pin(self, end):
        return self.modules[end[0]].pins[end[1]]

    def wire(self, key):
        for w in self.wires:
            if w.key == key:
                return w
        raise KeyError(key)


# ---------------------------------------------------------------------------------------------------------------------
# The Z80M board

BX, BY = 60, 120           # top left corner of the board block
BW, BH = 440, 420          # its size
JP4_Y0, JP4_PITCH = 170, 56     # JP4 on the right edge (drawing, not to scale)
JP3_X0, JP3_PITCH = 100, 50     # JP3 on the bottom edge
JP5_X0, JP5_PITCH = 260, 24     # JP5 on the bottom edge

JP4 = [("1", "VCC", "VCC (5 V)"), ("2", "SCK", "SCK (PB5)"), ("3", "MOSI", "MOSI (PB3)"), ("4", "CS", "CS (PB1)"),
       ("5", "MISO", "MISO (PB4)"), ("6", "GND", "GND")]
JP3 = [("1", "RXD", "RXD (PD0)"), ("2", "TXD", "TXD (PD1)"), ("3", "GND", "GND")]
JP5 = ([("1", "VCC"), ("2", "TX (IC4 GPB0, soft serial out)"), ("3", "RX (IC4 GPB1, soft serial in)")] +
       [(str(i), "IC4 GPB%d (free)" % (i - 2)) for i in range(4, 10)] + [("10", "GND")])


def board_y(n):
    return JP4_Y0 + JP4_PITCH * (n - 1)


def jp3_x(n):
    return JP3_X0 + JP3_PITCH * (n - 1)


def jp5_x(n):
    return JP5_X0 + JP5_PITCH * (n - 1)


def board_module(used):
    """The Z80M board as one block: JP4 CS on the right edge, JP3 SERIAL and JP5 IO on the bottom edge, the ISP header
    J1 and the power header JP2 drawn for orientation only (never wired)."""
    pins = []
    for n, lab, cell in JP4:
        k = "JP4." + n
        pins.append(Pin(k, "%s %s" % (n, lab), BX + BW, board_y(int(n)), "right", nc=k not in used,
                        cell="JP4.%s %s" % (n, cell)))
    for n, lab, cell in JP3:
        k = "JP3." + n
        pins.append(Pin(k, "%s %s" % (n, lab), jp3_x(int(n)), BY + BH, "bottom", nc=k not in used,
                        cell="JP3.%s %s" % (n, cell)))
    for n, cell in JP5:
        k = "JP5." + n
        pins.append(Pin(k, n, jp5_x(int(n)), BY + BH, "bottom", nc=k not in used, cell="JP5.%s %s" % (n, cell)))
    bottom = BY + BH
    cx = 235
    headers = [
        Header("JP4 CS", BX + BW - 90, JP4_Y0 - 20, 90, JP4_PITCH * 5 + 40, BX + BW - 4, JP4_Y0 - 26, "end"),
        Header("JP3 SERIAL", jp3_x(1) - 20, bottom - 34, JP3_PITCH * 2 + 40, 34, jp3_x(2), bottom - 40),
        Header("JP5 IO", jp5_x(1) - 12, bottom - 34, JP5_PITCH * 9 + 24, 34, jp5_x(5) + 12, bottom - 40),
        Header("J1 ISP: flashing only", cx - 32, 128, 64, 34, cx, 178,
               squares=[(cx - 20 + 20 * c, 136 + 16 * r) for r in range(2) for c in range(3)]),
        Header("JP2 PWR: 5 V in (separate supply)", BX, 400, 24, 44, BX + 32, 426, "start"),
    ]
    return Module("board", "Z80M board", "Z80M board",
                  ["Z80 (V5) main board:", "Z80, SRAM, ATmega328P,", "two MCP23S17 port expanders",
                   "(drawing, not to scale)"],
                  BX, BY, BW, BH, "#263238", pins, dark=True, title_y=260, headers=headers)


def left_pins(pin_defs, x):
    """Pins on the left edge of a module: pin_defs = [(key, label, y), ...]."""
    return [Pin(k, lab, x, y, "left") for k, lab, y in pin_defs]


def top_pins(pin_defs, y, nc=()):
    return [Pin(k, lab, x, y, "top", nc=k in nc) for k, lab, x in pin_defs]


def adapter_module(x0, xs, y, title_lines):
    """A USB-TTL adapter with its pins on the top edge: xs = x of TXD, RXD, GND, VCC, DTR, RTS, CTS."""
    keys = ["TXD", "RXD", "GND", "VCC", "DTR", "RTS", "CTS"]
    xs = dict(zip(keys, xs))
    order = sorted(keys, key=lambda k: xs[k])
    w = xs[order[-1]] + 50 - x0
    return Module("uart", "USB-TTL adapter", "USB-TTL adapter (5 V levels)", title_lines, x0, y, w, 90, "#f3e5f5",
                  top_pins([(k, k, xs[k]) for k in order], y, nc=("VCC", "DTR", "RTS", "CTS")),
                  title_y=y + 50)


# ---------------------------------------------------------------------------------------------------------------------
# The three diagrams

LEGEND_COMMON = [
    "Red wire = 5 V, black wire = GND. Every other colour is one signal wire; the table lists every wire.",
    "A wire that hops over another one is not connected to it. A dot on a wire is a connection.",
    "The board's headers are drawn schematically (not to scale): follow the pin numbers and names.",
]
LEGEND_PULLUP = "Resistor with a red 5V bar = pull-up resistor from that wire to 5 V."
LEGEND_SERIES = ("Resistor drawn in a wire = series resistor: the wire runs through it "
                 "(board pin - resistor - module pin).")
LEGEND_TIE = ("Short line with a bar at a chip pin = connect that pin straight to the module's 3.3 V (orange, 3V3) or "
              "GND (black), without a resistor.")

UART_PINS = "TXD and RXD are named from each side's own point of view, so the lines cross: TXD always goes to RXD."
BACKFEED = ("The adapter's TXD idles high and feeds the board through the ATmega's RXD pin and its protection diode: "
            "for a real power cycle (for example after an SD card swap) unplug the adapter too.")


def diagram_minimal():
    board = board_module({"JP4.%d" % i for i in range(1, 7)} | {"JP3.1", "JP3.2", "JP3.3"})
    sx = 760
    sd = Module(
        "sd", "SD card module", "SD card module", ["Catalex type:", "3.3 V regulator and", "74LVC125A level shifter",
                                                   "on the module"],
        sx, 130, 200, 440, "#e3f2fd",
        left_pins([("VCC", "VCC (5 V)", board_y(1)), ("SCK", "SCK", board_y(2)), ("MOSI", "MOSI", board_y(3)),
                   ("CS", "CS", board_y(4)), ("MISO", "MISO", board_y(5)), ("GND", "GND", board_y(6))], sx),
        title_y=490)
    uart = adapter_module(60, [100, 150, 200, 260, 310, 360, 410], 640, ["USB to your computer (terminal)"])
    wires = [
        Wire("vcc", "5V", "red", ("board", "JP4.1"), ("sd", "VCC"), [], "5 V supply of the module"),
        Wire("sck", "SCK", "gold", ("board", "JP4.2"), ("sd", "SCK"), [], "SCK (clock)"),
        Wire("mosi", "MOSI", "green", ("board", "JP4.3"), ("sd", "MOSI"), [],
             "MOSI (data from the ATmega to the card)"),
        Wire("cs", "CS", "purple", ("board", "JP4.4"), ("sd", "CS"), [], "CS (chip select, active low)"),
        Wire("miso", "MISO", "blue", ("board", "JP4.5"), ("sd", "MISO"), [],
             "MISO (data from the card to the ATmega)", note="through a 2.2 kΩ series resistor"),
        Wire("gnd", "GND", "black", ("board", "JP4.6"), ("sd", "GND"), [], "ground"),
        Wire("rxd", "RXD", "magenta", ("board", "JP3.1"), ("uart", "TXD"), [],
             "console in: the board receives <- adapter TXD"),
        Wire("txd", "TXD", "teal", ("board", "JP3.2"), ("uart", "RXD"), [],
             "console out: the board sends -> adapter RXD"),
        Wire("gnd_uart", "GND", "black", ("board", "JP3.3"), ("uart", "GND"), [], "ground (common with the board)"),
    ]
    pullups = [
        Pullup("pu_cs", "cs", 710, "10 kΩ", "5V", "10 kΩ pull-up to 5 V (add it, at the module)",
               "not on the module: add it",
               why="keeps the card deselected while the ATmega is in reset (ISP flashing, reset button) and its pins "
                   "float"),
    ]
    series = [
        Series("rs_miso", "miso", 650, "2.2 kΩ", "not on the module: add it",
               why="the module's 74LVC125A drives MISO even when the card is not selected; the bus is shared with the "
                   "two MCP23S17 and the ISP header, and with the resistor they win"),
    ]
    return Diagram(
        "wiring-minimal", "Diagram 1: minimal set-up (Z80M board, SD card module, USB-TTL adapter)",
        "Minimal set-up", "Z80M board + SD card module on JP4 + USB-TTL adapter (console) on JP3",
        1000, 850, [board, sd, uart], wires, pullups, LEGEND_COMMON + [LEGEND_PULLUP, LEGEND_SERIES],
        md_intro="This is all Z80M needs besides the 5 V supply: the board, an SD card module on JP4 (the four disks "
                 "A:-D:) and a USB-TTL adapter with 5 V levels on JP3 (the console). The ISP header J1 is only used "
                 "for flashing the ATmega.",
        md_unconnected="Not connected: the adapter's VCC / 5V / 3V3 pin, DTR, RTS and CTS; JP5.",
        md_pullups=[
            "CS must stay high while the ATmega is in reset, otherwise the card may listen to the ISP programmer or "
            "the port expanders by mistake. Fit the resistor at the module end of the CS wire. SCK, MOSI and MISO "
            "need no pull-up.",
        ],
        md_power=[
            "5 V on JP2 PWR from a separate supply. JP4 pin 1 feeds the module; its own regulator makes the 3.3 V "
            "for the card.",
            "All GND pins are connected together (board, module, adapter).",
            "Do not connect the adapter's VCC, 5V or 3V3 pin: the adapter gets its power from your computer.",
            BACKFEED,
        ],
        md_checks=[
            ("SD card module",
             "A 5 V module with its own 3.3 V regulator and level shifter (Catalex type: AMS1117 and 74LVC125A). "
             "The pin order differs from module to module: follow the names, not the positions. "
             "A module whose level shifter releases MISO while CS is high does not need the series resistor, "
             "but it does no harm."),
            ("USB-TTL adapter",
             "Any USB-serial adapter with 5 V TTL levels (set the jumper or switch to 5 V if it has one). " +
             UART_PINS + " DTR, RTS and CTS stay unconnected."),
        ], series=series)


def diagram_nor():
    board = board_module({"JP4.%d" % i for i in range(1, 7)})
    reg = Module("reg", "LD1117", "3.3 V regulator", ["LD1117 (3.3 V)"], 850, 120, 160, 76, "#fff8e1",
                 [Pin("IN", "IN", 850, board_y(1), "left"), Pin("OUT", "OUT", 900, 196, "bottom"),
                  Pin("GND", "GND", 1010, board_y(1), "right")],
                 title_y=144)
    buf = Module("buf", "CD4050", "CD4050", ["buffer, VCC 3.3 V", "5 V in, 3.3 V out"], 660, 186, 180, 194,
                 "#e8f5e9",
                 [Pin("A1", "3 1A", 660, board_y(2), "left"), Pin("A2", "5 2A", 660, board_y(3), "left"),
                  Pin("A3", "7 3A", 660, board_y(4), "left"), Pin("GND", "8 GND", 660, 362, "left"),
                  Pin("Y1", "2 1Y", 840, board_y(2), "right"), Pin("Y2", "4 2Y", 840, board_y(3), "right"),
                  Pin("Y3", "6 3Y", 840, board_y(4), "right"), Pin("VCC", "1 VCC", 840, 200, "right")],
                 title_y=300)
    fx = 940
    nor = Module("nor", "NOR flash", "SPI NOR flash", ["128 Mbit = 16 MB (SO-8)", "W25Q128JV, MX25L128/256",
                                                       "100 nF from VCC to GND", "at the chip"],
                 fx, 210, 230, 450, "#fff3e0",
                 left_pins([("SCK", "CLK (pin 6)", board_y(2)), ("SI", "DI / SI (pin 5)", board_y(3)),
                            ("CS", "/CS (pin 1)", board_y(4)), ("SO", "DO / SO (pin 2)", board_y(5)),
                            ("GND", "GND (pin 4)", board_y(6)), ("WP", "/WP (pin 3)", 500),
                            ("HOLD", "/HOLD (pin 7)", 540)], fx) +
                 [Pin("VCC", "VCC (pin 8)", 1100, 210, "top")],
                 title_y=575)
    frame = Enclosure("module", "3.3 V NOR flash module (on JP4 instead of the SD card module)", 560, 88, 640, 600)
    wires = [
        Wire("vcc", "5V", "red", ("board", "JP4.1"), ("reg", "IN"), [], "5 V into the regulator"),
        Wire("sck", "SCK", "gold", ("board", "JP4.2"), ("buf", "A1"), [], "SCK (clock), 5 V side"),
        Wire("mosi", "MOSI", "green", ("board", "JP4.3"), ("buf", "A2"), [], "MOSI (data from the ATmega), 5 V side"),
        Wire("cs", "CS", "purple", ("board", "JP4.4"), ("buf", "A3"), [], "CS (chip select, active low), 5 V side"),
        Wire("miso", "MISO", "blue", ("board", "JP4.5"), ("nor", "SO"), [],
             "MISO (data from the flash to the ATmega)", note="direct, 3.3 V high level"),
        Wire("gnd", "GND", "black", ("board", "JP4.6"), ("nor", "GND"), [], "ground"),
        Wire("v33_buf", "3V3", "orange", ("reg", "OUT"), ("buf", "VCC"), [("y", 200)],
             "3.3 V supply of the buffer"),
        Wire("v33_nor", "3V3", "orange", ("reg", "OUT"), ("nor", "VCC"), [("y", 200), ("x", 1100)],
             "3.3 V supply of the flash"),
        Wire("sck3", "SCK3", "brown", ("buf", "Y1"), ("nor", "SCK"), [], "SCK, 3.3 V side"),
        Wire("mosi3", "MOSI3", "teal", ("buf", "Y2"), ("nor", "SI"), [], "MOSI, 3.3 V side"),
        Wire("cs3", "CS3", "pink", ("buf", "Y3"), ("nor", "CS"), [], "/CS, 3.3 V side"),
    ]
    pullups = [
        Pullup("pu_cs", "cs", 600, "10 kΩ", "5V", "10 kΩ pull-up to 5 V (at the buffer input)", "R1",
               why="keeps the flash deselected while the ATmega is in reset (ISP flashing, reset button) and its pins "
                   "float"),
    ]
    ties = [
        Tie("tie_reg_gnd", ("reg", "GND"), "GND", "ground of the regulator", "on the module's GND"),
        Tie("tie_buf_gnd", ("buf", "GND"), "GND", "ground of the buffer", "on the module's GND"),
        Tie("tie_wp", ("nor", "WP"), "3V3",
            "write protect, active low: a low level blocks writes to the status registers", "on 3.3 V"),
        Tie("tie_hold", ("nor", "HOLD"), "3V3", "hold, active low: a low level pauses the chip", "on 3.3 V"),
    ]
    return Diagram(
        "wiring-nor", "Diagram 2: 16 MB SPI NOR flash instead of the SD card module",
        "Option - NOR flash on JP4",
        "3.3 V SPI NOR flash with regulator and CD4050 buffer, instead of the SD card module "
        "(the console of diagram 1 stays, not drawn)",
        1220, 850, [board, reg, buf, nor], wires, pullups,
        LEGEND_COMMON + ["Orange wire = 3.3 V from the module's own regulator.", LEGEND_PULLUP, LEGEND_TIE],
        md_intro="Optional. Instead of the SD card module, JP4 can carry a 3.3 V SPI NOR flash of 16 MB (128 Mbit) "
                 "with its own regulator and a CD4050 buffer for the three inputs. Only one of the two modules is "
                 "plugged: both use the same chip select (PB1). The console on JP3 stays as in diagram 1.",
        md_unconnected="Not connected: the outputs of the three unused CD4050 gates (10, 12, 15) and pins 13 and "
                       "16. Tie the unused inputs (9, 11, 14) to GND: open CMOS inputs float.",
        md_pullups=[
            "The pull-up sits on the 5 V side of the buffer, so CS is high while the ATmega is in reset; the buffer "
            "passes it on as /CS. SCK, MOSI and MISO need no pull-up. MISO needs no series resistor either: the "
            "flash releases SO while /CS is high, and its 3.3 V high level is above the ATmega's V_IH of 3.0 V "
            "(0.6 VCC at 5 V).",
        ],
        md_power=[
            "JP4 pin 1 (5 V) feeds the LD1117; its 3.3 V output (orange) supplies the CD4050 and the flash. "
            "Fit the input and output capacitors the regulator's datasheet asks for.",
            "A 100 nF capacitor between VCC and GND close to the flash, and one at the CD4050.",
            "The CD4050 runs at 3.3 V and accepts 5 V on its inputs: it shifts SCK, MOSI and CS down.",
            "All GND pins are connected together (board, regulator, buffer, flash).",
        ],
        md_checks=[
            ("NOR flash",
             "A 3.3 V SPI NOR flash of 128 Mbit (16 MB) or more in SO-8: Winbond W25Q128JV, Macronix MX25L128 or "
             "MX25L256 (a larger chip is used in 3-byte address mode, so only its first 16 MB). The pin numbers in "
             "the table are those of the SO-8 chip. Typical names: /CS = CS#, CLK = SCK, DI = SI = IO0 (data into "
             "the chip), DO = SO = IO1 (data out of the chip)."),
            ("CD4050",
             "Hex non-inverting buffer (CD4050B or 74HC4050), any three of its six gates; the table uses gates 1-3 "
             "(input 3 -> output 2, 5 -> 4, 7 -> 6). VCC is pin 1, GND pin 8."),
            ("Regulator",
             "LD1117 with fixed 3.3 V output. The pin order of IN, OUT and GND depends on the package: take it "
             "from the datasheet."),
        ], ties=ties, enclosures=[frame])


def diagram_serial2():
    board = board_module({"JP5.2", "JP5.3", "JP5.10"})
    uart = adapter_module(240, [360, 300, 420, 480, 540, 600, 660], 660,
                          ["second port: RDR: / PUN: (UR1: / UP1:)"])
    wires = [
        Wire("tx2", "TX", "navy", ("board", "JP5.2"), ("uart", "RXD"), [("y", 590), ("x", 300)],
             "soft serial out: the board sends -> adapter RXD"),
        Wire("rx2", "RX", "olive", ("board", "JP5.3"), ("uart", "TXD"), [("y", 610), ("x", 360)],
             "soft serial in: the board receives <- adapter TXD"),
        Wire("gnd", "GND", "black", ("board", "JP5.10"), ("uart", "GND"), [("y", 630), ("x", 420)],
             "ground (common with the board)"),
    ]
    return Diagram(
        "wiring-serial2", "Diagram 3: a second serial port on JP5 (second USB-TTL adapter)",
        "Option - second serial port on JP5",
        "second USB-TTL adapter for the soft serial port, 9600 baud 8N1 (diagram 1 stays connected, not drawn)",
        1000, 870, [board, uart], wires, [],
        LEGEND_COMMON + ["JP5: pin 2 = TX (the board sends), pin 3 = RX (the board receives), pin 10 = GND."],
        md_intro="Optional. A second USB-TTL adapter (5 V levels) on JP5 gives CP/M a second serial port: 9600 baud, "
                 "8N1, switched on in the setup with key `3`. CP/M reaches it as `RDR:`/`PUN:` after "
                 "`STAT RDR:=UR1:` and `STAT PUN:=UP1:`; XR and XS can use it for file transfers. Everything of "
                 "diagram 1 stays connected.",
        md_unconnected="Not connected: JP5 pin 1 (VCC) and pins 4-9 (free); the adapter's VCC / 5V / 3V3 pin, DTR, "
                       "RTS and CTS.",
        md_pullups=[
            "None needed: JP5 belongs to the port expander IC4, whose inputs have their internal pull-ups switched "
            "on.",
        ],
        md_power=[
            "Nothing new: the adapter gets its power from your computer; do not connect its VCC, 5V or 3V3 pin.",
            "The adapter's GND goes to JP5 pin 10.",
            "Like the console adapter, this one feeds the board through its TXD: unplug both for a real power "
            "cycle.",
        ],
        md_checks=[
            ("USB-TTL adapter",
             "Any USB-serial adapter with 5 V TTL levels (set the jumper or switch to 5 V if it has one). " +
             UART_PINS + " DTR, RTS and CTS stay unconnected."),
        ])


DIAGRAMS = [diagram_minimal, diagram_nor, diagram_serial2]


# ---------------------------------------------------------------------------------------------------------------------
# Geometry


def wire_points(d, w):
    """Polyline of a wire: start pin, waypoints, end pin. Every step is horizontal or vertical."""
    a, b = d.pin(w.a), d.pin(w.b)
    pts = [(a.x, a.y)]
    x, y = a.x, a.y
    for axis, v in w.route:
        if axis == "x":
            x = v
        else:
            y = v
        pts.append((x, y))
    if x != b.x and y != b.y:
        raise ValueError("%s/%s: route does not end in line with the end pin" % (d.name, w.key))
    pts.append((b.x, b.y))
    # drop zero-length steps
    out = [pts[0]]
    for p in pts[1:]:
        if p != out[-1]:
            out.append(p)
    return out


def segments(pts):
    return [(pts[i], pts[i + 1]) for i in range(len(pts) - 1)]


def crossings(d):
    """{wire key: [(segment index, x)]}: points where a horizontal segment crosses a vertical one of another net
    (strictly inside both). The horizontal segment gets the hop."""
    geo = {w.key: segments(wire_points(d, w)) for w in d.wires}
    out = {w.key: [] for w in d.wires}
    for w in d.wires:
        for i, ((x1, y1), (x2, y2)) in enumerate(geo[w.key]):
            if y1 != y2:
                continue
            lo, hi = min(x1, x2), max(x1, x2)
            for o in d.wires:
                if o.net == w.net:
                    continue
                for (u1, v1), (u2, v2) in geo[o.key]:
                    if u1 != u2:
                        continue
                    if lo < u1 < hi and min(v1, v2) < y1 < max(v1, v2):
                        out[w.key].append((i, u1))
    return out


def on_wire_y(d, key, wire_key, x):
    """y of the horizontal segment of wire_key that passes x (for pull-ups and series resistors)."""
    w = d.wire(wire_key)
    for (x1, y1), (x2, y2) in segments(wire_points(d, w)):
        if y1 == y2 and min(x1, x2) < x < max(x1, x2):
            return y1
    raise ValueError("%s/%s: not on a horizontal segment of %s" % (d.name, key, wire_key))


def pullup_y(d, p):
    """y of the horizontal wire segment the pull-up sits on."""
    return on_wire_y(d, p.key, p.wire, p.x)


def series_y(d, s):
    """y of the horizontal wire segment the series resistor sits in."""
    return on_wire_y(d, s.key, s.wire, s.x)


TIE_DIR = {"left": (-1, 0), "right": (1, 0), "top": (0, -1), "bottom": (0, 1)}


def tie_geometry(d, t):
    """(x, y) of the bar of a tie: the line runs TIE_LEN from the pin away from its block."""
    p = d.pin(t.end)
    dx, dy = TIE_DIR[p.side]
    return p.x + dx * TIE_LEN, p.y + dy * TIE_LEN


# ---------------------------------------------------------------------------------------------------------------------
# SVG


def text(x, y, s, size=12, anchor="start", fill=TEXT, weight=None):
    w = ' font-weight="%s"' % weight if weight else ""
    return '<text x="%s" y="%s" font-size="%s" text-anchor="%s" fill="%s"%s>%s</text>' % (
        num(x), num(y), num(size), anchor, fill, w, escape(s))


def wire_path(pts, hops):
    """SVG path data; hops = [(segment index, x)] on horizontal segments, drawn as a half circle over the other wire."""
    by_seg = {}
    for i, x in hops:
        by_seg.setdefault(i, []).append(x)
    d = ["M%s %s" % (num(pts[0][0]), num(pts[0][1]))]
    for i, ((x1, y1), (x2, y2)) in enumerate(segments(pts)):
        if i in by_seg:
            forward = x2 > x1
            for cx in sorted(by_seg[i], reverse=not forward):
                s = 1 if forward else -1
                d.append("L%s %s" % (num(cx - s * HOP_R), num(y1)))
                d.append("A%d %d 0 0 %d %s %s" % (HOP_R, HOP_R, 1 if forward else 0, num(cx + s * HOP_R), num(y1)))
        d.append("L%s %s" % (num(x2), num(y2)))
    return " ".join(d)


def svg_enclosure(e):
    return ['<g id="enclosure-%s">' % e.key,
            '<rect x="%s" y="%s" width="%s" height="%s" rx="14" fill="#fafafa" stroke="#78909c" stroke-width="1.5" '
            'stroke-dasharray="6 4"/>' % (num(e.x), num(e.y), num(e.w), num(e.h)),
            text(e.x + 12, e.y + 18, e.label, 12, "start", TEXT_SOFT, "bold"),
            "</g>"]


def svg_header(h):
    out = ['<rect x="%s" y="%s" width="%s" height="%s" rx="3" fill="#455a64" stroke="#90a4ae" stroke-width="1"/>' % (
        num(h.x), num(h.y), num(h.w), num(h.h))]
    for x, y in h.squares:
        out.append('<rect x="%s" y="%s" width="10" height="10" fill="#b0bec5" stroke="#78909c"/>' % (
            num(x - 5), num(y - 5)))
    out.append(text(h.cx, h.cy, h.caption, 11, h.anchor, "#ffffff", "bold"))
    return out


def svg_module(m):
    out = ['<g id="module-%s">' % m.key]
    out.append('<rect x="%s" y="%s" width="%s" height="%s" rx="10" fill="%s" stroke="#37474f" stroke-width="2"/>' % (
        num(m.x), num(m.y), num(m.w), num(m.h), m.fill))
    fg = "#ffffff" if m.dark else TEXT
    soft = "#b0bec5" if m.dark else TEXT_SOFT
    for h in m.headers:
        out += svg_header(h)
    ty = m.title_y if m.title_y is not None else m.y + m.h / 2
    cx = m.x + m.w / 2 if m.key != "board" else 235
    out.append(text(cx, ty, m.title, 15, "middle", fg, "bold"))
    for i, line in enumerate(m.lines):
        out.append(text(cx, ty + 18 + 15 * i, line, 11, "middle", soft))
    for k in m.pin_order:
        p = m.pins[k]
        col = soft if p.nc else fg
        weight = None if p.nc else "bold"
        if p.side == "left":
            out.append(text(p.x + 10, p.y + 4, p.label, 11, "start", col, weight))
        elif p.side == "right":
            out.append(text(p.x - 10, p.y + 4, p.label, 11, "end", col, weight))
        elif p.side == "top":
            out.append(text(p.x, p.y + 18, p.label, 11, "middle", col, weight))
        else:
            out.append(text(p.x, p.y - 10, p.label, 11, "middle", col, weight))
    out.append("</g>")
    return out


def svg_pins(m):
    out = []
    for k in m.pin_order:
        p = m.pins[k]
        if p.nc:
            out.append('<circle cx="%s" cy="%s" r="4" fill="#ffffff" stroke="%s" stroke-width="1.5"/>' % (
                num(p.x), num(p.y), GREY))
        else:
            out.append('<circle cx="%s" cy="%s" r="4.5" fill="%s" stroke="#5d4037" stroke-width="1"/>' % (
                num(p.x), num(p.y), PIN_GOLD))
    return out


def svg_pullup(d, p):
    y = pullup_y(d, p)
    x = p.x
    w = d.wire(p.wire)
    line = "#424242"
    bar = COLOURS[RAIL_COLOURS[p.to]]
    out = ['<g id="pullup-%s" data-wire="%s" data-value="%s" data-to="%s">' % (p.key, w.key, escape(p.value), p.to)]
    out.append('<line x1="%s" y1="%s" x2="%s" y2="%s" stroke="%s" stroke-width="2"/>' % (
        num(x), num(y), num(x), num(y - 8), line))
    out.append('<rect x="%s" y="%s" width="10" height="22" fill="#ffffff" stroke="%s" stroke-width="1.6"/>' % (
        num(x - 5), num(y - 30), line))
    out.append('<line x1="%s" y1="%s" x2="%s" y2="%s" stroke="%s" stroke-width="2"/>' % (
        num(x), num(y - 30), num(x), num(y - 36), line))
    out.append('<line x1="%s" y1="%s" x2="%s" y2="%s" stroke="%s" stroke-width="3"/>' % (
        num(x - 8), num(y - 36), num(x + 8), num(y - 36), bar))
    out.append(text(x, y - 40, p.to, 10, "middle", bar, "bold"))
    out.append(text(x + 9, y - 15, p.value, 10, "start", TEXT))
    out.append('<circle cx="%s" cy="%s" r="4" fill="%s"/>' % (num(x), num(y), COLOURS[w.colour]))
    out.append("</g>")
    return out


def svg_series(d, s):
    """A resistor drawn in the wire: a white box over the wire (hides it), the value above."""
    y = series_y(d, s)
    w = d.wire(s.wire)
    out = ['<g id="series-%s" data-wire="%s" data-value="%s">' % (s.key, w.key, escape(s.value))]
    out.append('<rect x="%s" y="%s" width="%d" height="%d" fill="#ffffff" stroke="#424242" stroke-width="1.6"/>' % (
        num(s.x - SERIES_W / 2), num(y - SERIES_H / 2), SERIES_W, SERIES_H))
    out.append(text(s.x, y - SERIES_H / 2 - 5, s.value, 10, "middle", TEXT))
    out.append("</g>")
    return out


def svg_tie(d, t):
    bx, by = tie_geometry(d, t)
    p = d.pin(t.end)
    col = COLOURS[RAIL_COLOURS[t.to]]
    out = ['<g id="tie-%s" data-pin="%s %s" data-to="%s">' % (t.key, escape(d.modules[t.end[0]].name), t.end[1],
                                                               t.to)]
    out.append('<line x1="%s" y1="%s" x2="%s" y2="%s" stroke="%s" stroke-width="3"/>' % (
        num(p.x), num(p.y), num(bx), num(by), col))
    if p.side in ("left", "right"):
        out.append('<line x1="%s" y1="%s" x2="%s" y2="%s" stroke="%s" stroke-width="3"/>' % (
            num(bx), num(by - 8), num(bx), num(by + 8), col))
        if p.side == "left":
            out.append(text(bx - 4, by + 4, t.to, 10, "end", col, "bold"))
        else:
            out.append(text(bx + 4, by + 4, t.to, 10, "start", col, "bold"))
    else:
        out.append('<line x1="%s" y1="%s" x2="%s" y2="%s" stroke="%s" stroke-width="3"/>' % (
            num(bx - 8), num(by), num(bx + 8), num(by), col))
        out.append(text(bx, by - 6 if p.side == "top" else by + 14, t.to, 10, "middle", col, "bold"))
    out.append("</g>")
    return out


def render_svg(d):
    hops = crossings(d)
    o = ['<?xml version="1.0" encoding="UTF-8"?>',
         '<!-- generated by tools/diagrams/mkdiagrams.py - do not edit by hand -->',
         '<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" viewBox="0 0 %d %d" font-family="%s">' % (
             d.width, d.height, d.width, d.height, FONT),
         '<title>%s</title>' % escape(d.heading),
         '<rect id="background" x="0" y="0" width="%d" height="%d" fill="#ffffff"/>' % (d.width, d.height),
         text(30, 36, d.title, 20, "start", TEXT, "bold"),
         text(30, 58, d.subtitle, 13, "start", TEXT_SOFT)]
    for e in d.enclosures:
        o += svg_enclosure(e)
    for k in d.module_order:
        o += svg_module(d.modules[k])
    o.append('<g id="wires" fill="none" stroke-width="3" stroke-linecap="round" stroke-linejoin="round">')
    for w in d.wires:
        o.append('<path id="wire-%s" data-net="%s" data-from="%s %s" data-to="%s %s" stroke="%s" d="%s"/>' % (
            w.key, escape(w.net), d.modules[w.a[0]].name, w.a[1], d.modules[w.b[0]].name, w.b[1],
            COLOURS[w.colour], wire_path(wire_points(d, w), hops[w.key])))
    o.append("</g>")
    for t in d.ties:
        o += svg_tie(d, t)
    for k in d.module_order:
        o += svg_pins(d.modules[k])
    for s in d.series:
        o += svg_series(d, s)
    for p in d.pullups:
        o += svg_pullup(d, p)
    y = d.height - 16 * len(d.legend) - 8
    for i, line in enumerate(d.legend):
        o.append(text(30, y + 16 * i, line, 12, "start", TEXT_SOFT))
    o.append("</svg>")
    return "\n".join(o) + "\n"


# ---------------------------------------------------------------------------------------------------------------------
# Markdown


def pullup_cell(d, w):
    """Pull-up column of the wire table: value and where the resistor sits."""
    ps = [p for p in d.pullups if p.wire == w.key]
    if not ps:
        return "-"
    return "; ".join(p.cell for p in ps)


def signal_cell(w):
    return w.signal + ("; %s" % w.note if w.note else "")


def render_md(d):
    """The pin table file docs/images/<name>.md: a header comment, then render_md_body()."""
    return ("<!-- generated by tools/diagrams/mkdiagrams.py from the same model as %s.svg - do not edit by hand -->\n\n"
            % d.name) + render_md_body(d)


def render_md_body(d):
    """Heading, intro, wire tables, ties, pull-up and series resistors, power and module check list (also spliced into
    docs/hardware.md)."""
    o = ["### " + d.heading, "", d.md_intro, "",
         "| # | Wire | Z80M board | Signal | Module pin | Pull-up |", "|---|---|---|---|---|---|"]
    outer = [w for w in d.wires if not w.inner()]
    inner = [w for w in d.wires if w.inner()]
    for i, w in enumerate(outer, 1):
        o.append("| %d | %s | %s | %s | %s: %s | %s |" % (
            i, w.colour, d.pin(w.a).cell, signal_cell(w), d.modules[w.b[0]].name, d.pin(w.b).cell, pullup_cell(d, w)))
    o.append("")
    if inner:
        o += ["**Inside the module**", "", "| # | Wire | From | Signal | To |", "|---|---|---|---|---|"]
        for i, w in enumerate(inner, len(outer) + 1):
            o.append("| %d | %s | %s: %s | %s | %s: %s |" % (
                i, w.colour, d.modules[w.a[0]].name, d.pin(w.a).cell, signal_cell(w), d.modules[w.b[0]].name,
                d.pin(w.b).cell))
        o.append("")
    o += [d.md_unconnected, ""]
    if d.ties:
        o += ["**Pins tied to 3.3 V or GND**", "",
              "Connect these chip pins straight to the module's 3.3 V or GND (no resistor, no wire to the board):",
              "", "| Chip pin | Connect to | Why | On the author's module |", "|---|---|---|---|"]
        for t in d.ties:
            o.append("| %s: %s | %s | %s | %s |" % (d.modules[t.end[0]].name, d.pin(t.end).cell,
                                                    "3.3 V" if t.to == "3V3" else "GND", t.why, t.board))
        o.append("")
    o += ["**Pull-up resistors**", ""]
    if d.pullups:
        o += ["| Line | Pull-up | Why | On the author's module |", "|---|---|---|---|"]
        for p in d.pullups:
            w = d.wire(p.wire)
            o.append("| %s (%s) | %s pull-up to %s | %s | %s |" % (
                w.net, w.a[1], p.value, "5 V" if p.to == "5V" else p.to, p.why, p.board_ref))
        o.append("")
    for para in d.md_pullups:
        o += [para, ""]
    if d.series:
        o += ["**Series resistor**", "", "| Line | Resistor | Why | On the author's module |", "|---|---|---|---|"]
        for s in d.series:
            w = d.wire(s.wire)
            o.append("| %s (%s) | %s in series | %s | %s |" % (w.net, w.a[1], s.value, s.why, s.board_ref))
        o.append("")
    o += ["**Power**", ""] + ["- " + s for s in d.md_power] + ["", "**Check your module**", ""]
    o += ["- **%s:** %s" % (t, s) for t, s in d.md_checks]
    return "\n".join(o) + "\n"


# ---------------------------------------------------------------------------------------------------------------------
# docs/hardware.md: the pin tables are copied between marker lines, so the guide shows them without a separate click


def block_markers(name):
    return ("<!-- %s: begin (generated by tools/diagrams/mkdiagrams.py - do not edit by hand) -->" % name,
            "<!-- %s: end -->" % name)


def splice_doc(text, blocks):
    """Replace the text between the marker lines of each diagram with its table. blocks = [(name, body)].
    Returns (new text, [names whose markers are missing])."""
    missing = []
    for name, body in blocks:
        begin, end = block_markers(name)
        i = text.find(begin)
        j = text.find(end, i + len(begin)) if i >= 0 else -1
        if i < 0 or j < 0:
            missing.append(name)
            continue
        text = text[:i + len(begin)] + "\n\n" + body + "\n" + text[j:]
    return text, missing


def doc_blocks():
    return [(d.name, render_md_body(d)) for d in (make() for make in DIAGRAMS)]


def read_text(path):
    with open(path, encoding="utf-8", newline="") as f:
        return f.read()


def update_doc(path):
    """Write the tables into the guide; returns the names whose markers are missing (nothing written for them)."""
    old = read_text(path)
    new, missing = splice_doc(old, doc_blocks())
    if new != old:
        with open(path, "w", encoding="utf-8", newline="\n") as f:
            f.write(new)
    return missing


# ---------------------------------------------------------------------------------------------------------------------


def generate(out_dir):
    os.makedirs(out_dir, exist_ok=True)
    names = []
    for make in DIAGRAMS:
        d = make()
        for ext, body in (("svg", render_svg(d)), ("md", render_md(d))):
            name = "%s.%s" % (d.name, ext)
            with open(os.path.join(out_dir, name), "w", encoding="utf-8", newline="\n") as f:
                f.write(body)
            names.append(name)
    return names


def check(ref_dir, doc=None):
    """Compare freshly generated files with ref_dir (and the tables in doc, if given). 0 = up to date, 1 = not."""
    if not os.path.isdir(ref_dir):
        print("directory missing: %s" % ref_dir)
        return 1
    with tempfile.TemporaryDirectory() as tmp:
        names = generate(tmp)
        bad = []
        for n in names:
            ref = os.path.join(ref_dir, n)
            with open(os.path.join(tmp, n), "rb") as f:
                new = f.read()
            try:
                with open(ref, "rb") as f:
                    old = f.read()
            except OSError:
                old = None
            if old != new:
                bad.append(n)
        stale = sorted(n for n in os.listdir(ref_dir)
                       if n.startswith("wiring-") and n.endswith((".svg", ".md")) and n not in names)
    doc_problems = []
    if doc is not None:
        if not os.path.isfile(doc):
            doc_problems.append("file missing: %s" % doc)
        else:
            old = read_text(doc)
            new, missing = splice_doc(old, doc_blocks())
            doc_problems += ["markers missing in %s: %s" % (doc, n) for n in missing]
            if new != old:
                doc_problems.append("tables out of date: %s" % doc)
    for n in bad:
        print("out of date: %s" % os.path.join(ref_dir, n))
    for n in stale:
        print("not generated any more: %s" % os.path.join(ref_dir, n))
    for s in doc_problems:
        print(s)
    if bad or stale or doc_problems:
        print("run: python3 tools/diagrams/mkdiagrams.py")
        return 1
    print("%d diagram files up to date%s" % (len(names), "" if doc is None else ", tables in %s too" % doc))
    return 0


def main(argv=None):
    ap = argparse.ArgumentParser(description="Generate the wiring diagrams (SVG) and pin tables (Markdown).")
    ap.add_argument("--out", default=DEFAULT_OUT, help="output directory (default: docs/images)")
    ap.add_argument("--doc", default=DEFAULT_DOC,
                    help="guide that gets the pin tables between its marker lines (default: docs/hardware.md); "
                         "'-' = none")
    ap.add_argument("--check", metavar="DIR", help="compare freshly generated files with DIR instead of writing")
    args = ap.parse_args(argv)
    doc = None if args.doc == "-" else args.doc
    if args.check:
        return check(args.check, doc)
    for n in generate(args.out):
        print(os.path.join(args.out, n))
    if doc is not None:
        missing = update_doc(doc)
        for n in missing:
            print("markers missing in %s: %s" % (doc, n))
        if missing:
            return 1
        print(doc)
    return 0


if __name__ == "__main__":
    sys.exit(main())
