# Writes BOM/Heli_Collective_BOM.xlsx: the parts list for one Heli Collective (HeliSR Rev 4.0 board, SearchHat
# Rev 1.0 board, Huey head Rev 5, MkIII base Rev 4) and the print list.
# The board's parts are checked against PCB/HeliSR/HeliSR_Rev4.0.kicad_pcb (the script stops if they disagree).
# Prices, USD, before shipping: from the Digi-Key and Mouser invoices (2026-10-23 to 2026-11-15) for the parts bought
# there, with their tariffs as charged; otherwise Mouser, Amazon and OSH Park listings checked 2026-11-11, with Mouser's
# US tariff estimate. Buy is the quantity used (whole packs where a seller sells only packs), so nothing extra is bought.
# usage: python tools/make_bom.py [out.xlsx]     (any Python 3 with openpyxl)
import os, re, shutil, sys, zipfile
from openpyxl import Workbook
from openpyxl.formatting.rule import FormulaRule
from openpyxl.styles import Alignment, Border, Font, PatternFill, Side
from openpyxl.utils import get_column_letter
from openpyxl.workbook.properties import CalcProperties

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "BOM", "Heli_Collective_BOM.xlsx")
BOARD_PCB = os.path.join(ROOT, "PCB", "HeliSR", "HeliSR_Rev4.0.kicad_pcb")
CHECKED = "2026-11-13"

# ---- parts ------------------------------------------------------------------------------------------------------
# part(where, qty used, description, manufacturer, mfr part, supplier, supplier part, price breaks, tariff, notes)
# Price breaks: [(qty, unit price)]. For Amazon and OSH Park the unit is the pack or order the listing sells (named in
# the description); pack says how many pieces it holds.
def part(where, qty, desc, mfr, mpn, sup, spn, breaks, tariff=0.0, notes="", pack=1, url=None):
    return dict(where=where, qty=qty, desc=desc, mfr=mfr, mpn=mpn, sup=sup, spn=spn, breaks=breaks, tariff=tariff,
                notes=notes, pack=pack, url=url)
def dk(where, qty, desc, mfr, mpn, spn, n, unit, notes="", tariff=0, breaks=None):
    """a Digi-Key line: unit each at n pieces (the invoice's price), or the listed price breaks; tariff as invoiced"""
    return part(where, qty, desc, mfr, mpn, "Digi-Key", spn, breaks or [(n, unit)], tariff, notes)
def mb(where, qty, desc, handle, variant, sku, price, notes=""):
    """a MonsterBolts pack of 10"""
    return part(where, qty, desc, "", "", "MonsterBolts", sku, [(1, price)], 0, notes, pack=10,
                url=f"https://monsterbolts.com/products/{handle}?variant={variant}")

# HeliSR Rev 4.0: (refs, value, footprint) as in the board file, then what to buy
BOARD = [
    (("U1, U2", "74HC165", "SOIC-16_3.9x9.9mm_P1.27mm"),
     dk("U1, U2", 2, "Shift register, 74HC165, SOIC-16", "Texas Instruments", "SN74HC165DR", "296-8250-1-ND", 2, 0.50,
        "Front, under the Pro Micro: solder before the sockets")),
    (("RN1, RN2", "10k x8 bussed", "R_Array_SIP9"),
     dk("RN1, RN2", 2, "Resistor network, 8 x 10 kOhm bussed, SIP-9", "Bourns", "4609X-101-103LF",
        "4609X-101-103LF-ND", 2, 0.39, "Pin 1 (dot) is the common pin: square pad", 0.35)),
    (("C1, C2, C4", "100nF", "C_1206_3216Metric"),
     part("C1, C2, C4", 3, "Capacitor, 100 nF, 50 V, X7R, 1206", "Samsung", "CL31B104KBCNNNC", "Mouser",
          "187-CL31B104KBCNNNC", [(1, 0.14), (10, 0.08)], 0.12,
          "C1, C2 front; C4 back. The AS5600 boards' C1 is the same part")),
    (("C3", "22uF", "C_1206_3216Metric"),
     dk("C3", 1, "Capacitor, 22 uF, 10 V, X5R, 1206", "Samsung", "CL31A226KPHNNNE", "1276-1287-1-ND", 1, 0.47,
        "Front, between U1 and U2", 0.28)),
    (("U3", "PCA9546A", "SOIC-16_3.9x9.9mm_P1.27mm"),
     part("U3", 1, "I2C switch, 4 channels, SOIC-16 (narrow)", "Texas Instruments", "PCA9546ADR", "Mouser",
          "595-PCA9546ADR", [(1, 1.84), (10, 1.36)], 0, "Back")),
    (("R1-R8", "2.2k", "R_1206_3216Metric"),
     part("R1-R8", 8, "Resistor, 2.2 kOhm, 1 %, 1/4 W, 1206", "YAGEO", "RC1206FR-072K2L", "Mouser",
          "603-RC1206FR-072K2L", [(1, 0.10), (10, 0.025), (100, 0.017)], 0.08, "Back: I2C pull-ups, a pair per port")),
    (("R9-R11", "10k", "R_1206_3216Metric"),
     part("R9-R11", 3, "Resistor, 10 kOhm, 1 %, 1/4 W, 1206", "YAGEO", "RC1206FR-0710KL", "Mouser",
          "603-RC1206FR-0710KL", [(1, 0.10), (10, 0.025), (100, 0.017)], 0.08, "Back")),
    (("SW1", "PTS810 SJM 250 SMTR LFS", "SW_SPST_PTS810"),
     part("SW1", 1, "Tactile switch, SMD, 4.2 x 3.2 mm, 2.5 mm high, 250 gf (reset)", "C&K", "PTS810 SJM 250 SMTR LFS",
          "Mouser", "CK/PTS810-SJM-250-SMTR-LFS", [(1, 0.45), (10, 0.38)], 0.30,
          "Front, between AX1 and the corner hole: solder all four pads. Price not checked yet: Mouser didn't load "
          "on 2026-11-14")),
    (("J1, J2", None, "JST_SH_BM10B-SRSS-TB_1x10-1MP_P1.00mm_Vertical"),
     dk("J1, J2", 2, "JST SH header, 10 pins, 1.0 mm, SMD, top entry", "JST", "BM10B-SRSS-TBT",
        "455-BM10B-SRSS-TBTCT-ND", 2, 1.19, "Switch inputs IN1-IN8, IN9-IN16", 0.28)),
    (("J11-J14", None, "JST_SH_BM04B-SRSS-TB_1x04-1MP_P1.00mm_Vertical"),
     part("J11-J14", 4, "JST SH header, 4 pins, 1.0 mm, SMD, top entry", "JST", "BM04B-SRSS-TB(LF)(SN)", "Mouser",
          "306-BM04BSRSSTBLFSN", [(1, 0.53)], 0.30, "Sensor ports AX1-AX4: 1 SDA, 2 GND, 3 VCC, 4 SCL")),
    (("J7, J8", None, "PinSocket_1x12_P2.54mm_Vertical"),
     part("J7, J8", 2, "Low-profile pin header set, 2.54 mm, 1 x 40: 5 male (platinum-plated pins) + 5 female (tin), "
          "pack of 5 pairs", "DIYhz", "", "Amazon", "B07BS126FK", [(1, 9.99)], 0,
          "Cut two 12-pin sockets for J7/J8 and two 12-pin rows for the Pro Micro, in place of the pins it comes with: "
          "standard headers stand too tall for the USB cable. Solder the sockets last", pack=2)),
]

SECTIONS = [
    ("HeliSR Rev 4.0 board", [p for _, p in BOARD] + [
        part("PCB", 1, "HeliSR Rev 4.0 bare PCB, 2 layers, 1.6 mm, 39.3 x 33.6 mm (OSH Park makes 3)", "", "", "OSH Park",
             "", [(1, 10.20)], 0, "Upload PCB/HeliSR/HeliSR_Rev4.0_Gerbers.zip"),
        part("J7, J8", 1, "Pro Micro 5 V / 16 MHz (ATmega32U4), USB-C, with header pins", "OSOYOO", "", "Amazon",
             "B0B81FGBLY", [(1, 11.99)], 0, "Plugs into J7/J8; runs the HeliSR firmware. Fit the low-profile pins, not its own"),
        dk("Solder paste", 1, "Solder paste, low temperature, no clean, syringe", "Chip Quik", "NC191LT10",
           "315-NC191LT10-ND", 1, 7.95, "Optional: the board can be hand soldered"),
    ]),
    ("SearchHat Rev 1.0 board (SEARCH CONT hat)", [
        part("SW1", 1, "8-direction stick switch with centre push", "ALPS Alpine", "RKJXM1015004", "Mouser",
             "688-RKJXM1015004", [(1, 10.07), (10, 9.47)], 0, "Directions to IN9-IN12, centre push to IN15"),
        part("J1", 1, "JST SH header, 6 pins, 1.0 mm, SMD, side entry", "JST", "SM06B-SRSS-TB(LF)(SN)", "Mouser",
             "306-M06BSRSSTBLFSNPP", [(1, 0.68), (10, 0.579)], 0.30, "Back of the board"),
        part("PCB", 1, "SearchHat Rev 1.0 bare PCB, 2 layers, 1.6 mm, 22 x 29 mm (OSH Park makes 3)", "", "", "OSH Park",
             "", [(1, 4.95)], 0, "Upload PCB/SearchHat/SearchHat_Rev1.0_Gerbers.zip"),
    ]),
    ("Wiring", [
        dk("J1, J2", 1, "JST SR jumper, 10 positions, 10 in (254 mm)", "JST", "A10SR10SR30K254A", "455-3671-ND", 1,
           3.17, "Cut in half: one pigtail for J1, one for J2"),
        dk("AX1, AX4", 2, "JST SR jumper, 4 positions, 6 in (152 mm), 1:N", "JST", "A04SR04SR30K152B", "455-3014-ND",
           2, 1.53, "Must be 1:N (the B part), not 1:1. AX4: whole, sensor board to port. AX1: cut in half for the "
           "base's lead"),
        dk("AX1 lead", 1, "Flat ribbon cable, 4 conductors, black, 1 m (3.28 ft)", "Adafruit", "3889", "1528-2692-ND",
           1, 1.95, "Spliced between the two halves of the AX1 jumper, each wire to the wire in the same position"),
        part("SearchHat J1", 1, "JST SR jumper, 6 positions, 8 in (203 mm)", "JST", "A06SR06SR30K203A", "Mouser",
             "306-A06SR06SR30K203A", [(1, 1.85), (10, 1.57)], 0, "Cut in half; one end to J1, the wires to J2's loom"),
        part("Splices", 1, "Heat shrink tubing, 2.4 mm (3/32 in), 2:1, black, stick", "TE Connectivity",
             "RNF-100-3/32-BK-STK", "Mouser", "650-RNF100332", [(1, 2.00)], 0,
             "Over each wire of the AX1 lead's and the USB cable's splices"),
        dk("USB", 1, "USB 2.0 cable, USB-A to USB-C, 2 m", "Stewart Connector", "SC-2CAK020M", "380-SC-2CAK020M-ND",
           1, 7.33, "Cut about 15 cm from the C plug; splice it back on inside the head", 0.10),
    ]),
    ("AS5600 sensor boards (2: AX1 in the base, AX4 in the head)", [
        dk("U1", 2, "Magnetic angle sensor, AS5600, SOIC-8", "ams OSRAM", "AS5600-ASOM", "AS5600-ASOMCT-ND", 2, 3.03),
        dk("C1", 2, "Capacitor, 100 nF, 50 V, X7R, 1206", "Samsung", "CL31B104KBCNNNC", "1276-1017-1-ND", 10, 0.08,
           "The HeliSR's C1, C2, C4 part", 0.10, [(2, 0.14), (10, 0.08)]),
        dk("C2", 2, "Capacitor, 1 uF, 16 V, X7R, 1206, about 1.15 mm thick", "YAGEO", "CC1206JKX7R7BB105",
           "311-1924-1-ND", 10, 0.285, "Any 1 uF X7R 1206, 10 V up, no taller than 1.25 mm",
           breaks=[(1, 0.48), (10, 0.285)]),
        dk("J1", 2, "JST SH header, 4 pins, 1.0 mm, SMD, top entry", "JST", "BM04B-SRSS-TB", "455-BM04B-SRSS-TBCT-ND",
           2, 0.53, "On the back, for the 1:N jumper", 0.28),
        dk("Magnets", 2, "Magnet, 6 x 2.5 mm, diametric, NdFeB N35SH", "Radial Magnets", "9049", "469-1075-ND", 2, 0.78,
           "One in the base's sensor cover, one in the head's magnet shaft. Diametric: an axial one won't work", 0.26),
        part("PCB", 1, "AS5600 Rev 1.0 bare PCB, 2 layers, 1.6 mm, 23.24 mm square (OSH Park makes 3)", "", "",
             "OSH Park", "", [(1, 4.19)], 0, "Upload PCB/AS5600/AS5600_Rev1.0_Gerbers.zip"),
    ]),
    ("Huey head: switches", [
        dk("IN3-IN6", 2, "Toggle switch, SPDT, ON-OFF-ON, M12 bushing", "APEM", "639H/2", "679-1223-ND", 2, 8.47,
           "LDG LT EXT / RETR, SL ON / STOW"),
        dk("IN1, IN2", 1, "Toggle switch, SPDT, (ON)-OFF-(ON), M12 bushing", "APEM", "637H/2", "679-1219-ND", 1, 8.02,
           "GOV RPM INCR / DECR"),
        dk("IN7", 1, "Toggle switch, ON-ON, M12 bushing", "APEM", "636H/2", "679-1217-ND", 1, 7.55, "LDG LT ON"),
        dk("IN8", 1, "Push button, 12 mm, SPST-NO momentary, black", "Same Sky", "PB4-M-BK-D-67",
           "2223-PB4-M-BK-D-67-ND", 1, 2.52, "STOP REL (on J1)", 0.26),
        dk("IN14", 1, "Tactile switch, 6 x 6 mm, 5 mm high, through hole", "TE Connectivity", "1825910-6", "450-1650-ND",
           5, 0.13, "Starter trigger", 0.29, [(1, 0.12), (10, 0.108)]),
    ]),
    ("Huey head: hardware", [
        dk("HeliSR board", 4, "Spacer, M3, 4 mm, PVC", "Bivar", "SRS-4-4MM", "SRS-4-4MM-ND", 4, 0.10,
           "Between the rear wall and the board"),
        part("Throttle grip", 4, "O-ring, 24 mm ID x 2 mm, nitrile, pack of 50", "FOCMKEAS", "", "Amazon", "B0BWWBTL4N",
             [(1, 6.89)], 0, "Grease lightly with silicone grease", pack=50),
        part("Trigger", 1, "Pen spring, 4 mm OD x 50 mm, pack of 10", "uxcell", "", "Amazon", "B0GCZGNBYH",
             [(1, 6.99)], 0, "Cut to about 13 mm", pack=10),
    ]),
    ("MkIII base Rev 4", [
        part("Pivot", 2, "Ball bearing 6808-2RS, 40 x 52 x 7 mm, double sealed, pack of 2", "HARFINGTON", "6808-2RS",
             "Amazon", "B0CGM4BY2K", [(1, 8.99)], 0, "Any 6808-2RS fits", pack=2),
        part("Tube", 1, "Carbon fibre tube, wrapped, 25 mm OD x 23 mm ID x 500 mm, pack of 2", "MECCANIXITY", "",
             "Amazon", "B0CFFT1B31", [(1, 27.49)], 0, "Used whole, uncut", pack=2),
        part("Strut", 1, "Gas strut, 6 in eye to eye, 45 N, pack of 2", "X AUTOHAUX", "", "Amazon", "B0CY267GFY",
             [(1, 13.69)], 0, "Cylinder end on the anchor", pack=2),
        part("Socket mouth", 1, "Hose clamp, worm drive, 25-40 mm", "", "", "Local", "", None, 0, ""),
        part("Brake (optional)", 1, "Compression spring, up to 10 mm OD, 0.8-1.0 mm wire, 10-15 mm long", "", "",
             "Local", "", None, 0, "Optional: softens the brake knob. The built collective has none"),
        part("Brake strap", 1, "Felt, self-adhesive, 1.5 mm thick, at least 51 x 16 mm", "", "", "Local", "", None, 0,
             "Cut 51 x 16 mm"),
    ]),
    ("Screws and nuts (MonsterBolts, packs of 10)", [
        mb("SearchHat board (4), trigger pull stop seat (1), AS5600 board in the lever (4)", 9,
           "M2 x 8 flat head machine screw, Phillips (DIN 965), black oxide", "mach-phil-flat-blk-m2", 21222469795923,
           "Mach + Flat - B/O M02 x 008.0010", 1.01, "Phillips: no small pack of M2 countersunk with a hex or star drive"),
        mb("HeliSR board (4), base side covers (8)", 12, "M3 x 12 flat head socket cap screw, 12.9, black oxide",
           "socket-flat-b12-9-m3", 36254218188, "FHCS - B12.9 M03 x 012.0010", 1.46),
        mb("Head panels (8)", 8, "M3 x 16 flat head socket cap screw, 12.9, black oxide", "socket-flat-b12-9-m3",
           36254218444, "FHCS - B12.9 M03 x 016.0010", 1.53),
        mb("Trigger pivot (1)", 1, "M3 x 25 flat head socket cap screw, 12.9, black oxide", "socket-flat-b12-9-m3",
           36254218700, "FHCS - B12.9 M03 x 025(PT).0010", 2.36),
        mb("Friction collar (1)", 1, "M4 x 12 flat head socket cap screw, 12.9, black oxide", "socket-flat-b12-9-m4",
           36289629452, "FHCS - B12.9 M04 x 012.0010", 1.33),
        mb("Strut eyes (2), strut collar clamp (1)", 3, "M4 x 16 flat head socket cap screw, 12.9, black oxide",
           "socket-flat-b12-9-m4", 36289629580, "FHCS - B12.9 M04 x 016.0010", 1.29),
        mb("Lever, tube lock, shell, brake hinge", 5, "M4 x 35 socket head cap screw, 12.9, black oxide",
           "socket-cap-b12-9-m4", 35989100940, "SHCS - B12.9 M04 x 035(PT).0010", 1.99),
        mb("Lever, tube lock, shell, brake hinge", 5, "M4 x 50 socket head cap screw, 12.9, black oxide",
           "socket-cap-b12-9-m4", 35989101196, "SHCS - B12.9 M04 x 050(PT).0010", 2.79),
        mb("Brake knob (1)", 1, "M5 x 35 hex cap bolt, full thread, A2 stainless", "hex-bolt-a2-m5", 36455646284,
           "Hex Cap - SA2 M05 x 035.0010", 2.82, "Stainless: not sold in black"),
        mb("Tube boss (1)", 1, "M5 x 8 socket set screw, cup point, 14.9, black oxide", "socket-set-cup-b14-9-m5",
           36353852300, "Set - B14.9 M05 x 008.0010", 0.96, "Pins the tube in the head"),
        mb("Trigger pull stop (1)", 1, "M3 x 4 socket set screw, cup point, 14.9, black oxide", "socket-set-cup-b14-9-m3",
           36345375372, "Set - B14.9 M03 x 004.0010", 1.02),
        mb("HeliSR board (4)", 4, "M3 hex nut, DIN 934, class 10 steel", "nuts-din934-b10-9", 40341891317843,
           "Nuts - D934 B10 M03.0010", 0.80),
        mb("Friction collar (1), strut eyes (2), strut collar clamp (1), M4 socket head screws (10)", 14,
           "M4 hex nut, DIN 934, class 10 steel", "nuts-din934-b10-9", 27845486837843, "Nuts - D934 B10 M04.0010", 0.64),
        mb("Brake strap (1)", 1, "M5 hex nut, DIN 934, class 10 steel", "nuts-din934-b10-9", 27845486968915,
           "Nuts - D934 B10 M05.0010", 0.69),
    ]),
    ("Supplies and tools", [
        part("Bearings", 1, "White lithium grease", "", "", "Local", "", None),
        part("O-rings", 1, "Silicone grease", "", "", "Local", "", None),
        part("Magnets", 1, "Super glue (cyanoacrylate) gel", "", "", "Local", "", None),
        part("AS5600 board (head)", 1, "Hot glue", "", "", "Local", "", None, 0),
        part("Screws", 1, "Threadlocker, blue (medium strength)", "", "", "Local", "", None),
    ]),
]

PRINTED = [
    ("Head", "Head/stl/HueyHeadR5-GripBearingCoupons.stl", 1, "Fit test: print first, flat, labels up"),
    ("Head", "Head/stl/HueyHeadR5-ORingCoupon.stl", 1, "Fit test for the grip's O-rings: upright"),
    ("Head", "Head/stl/HueyHeadR5-SensorSeatCoupon.stl", 1, "Fit test for the AS5600 sensor board: print first"),
    ("Head", "Head/stl/HueyHeadR5-Body.stl", 1, "On its rear wall, tree supports under the neck, knob and tube bore"),
    ("Head", "Head/stl/HueyHeadR5-LowerPanel-Black.stl + -WhiteText.stl", 1, "Front face down, two colours"),
    ("Head", "Head/stl/HueyHeadR5-UpperPanel-Black.stl + -WhiteText.stl", 1, "Front face down, two colours"),
    ("Head", "Head/stl/HueyHeadR5-Trigger.stl", 1, "On either flat side"),
    ("Head", "Head/stl/HueyHeadR5-Hat-Cap.stl", 1, "Base down"),
    ("Head", "Head/stl/HueyHeadR5-ThrottleGrip.stl", 1, "Upright, bottom end down, no supports"),
    ("Head", "Head/stl/HueyHeadR5-FrictionCollar.stl", 1, "Bottom face down"),
    ("Head", "Head/stl/HueyHeadR5-Pinion.stl", 1, "Shoulder up"),
    ("Head", "Head/stl/HueyHeadR5-MagnetShaft.stl", 1, "Cap face down"),
    ("Base", "Base/stl/coupons/ (all four)", 1, "Fit tests: print these first"),
    ("Base", "Base/stl/frame.stl", 1, "Plate down"),
    ("Base", "Base/stl/shell.stl", 1, "Top down; support only the knob's seat"),
    ("Base", "Base/stl/lever_sensor.stl", 1, "On its joint face; support only the up-stop lug"),
    ("Base", "Base/stl/lever_cable.stl", 1, "On its joint face; support only the up-stop lug"),
    ("Base", "Base/stl/lever_dowel.stl", 4, "Standing on end"),
    ("Base", "Base/stl/cover_cable.stl, cover_sensor.stl", 1, "One each, outer face down"),
    ("Base", "Base/stl/strap.stl", 1, "On its side, nut slot up, no supports"),
    ("Base", "Base/stl/strut_collar.stl", 1, "Standing on one end"),
    ("Base", "Base/stl/drill_guide.stl", 1, "A tool for drilling the tube: standing on its closed end"),
    ("Base", "Base/stl/brake_knob.stl", 1, "Underside down"),
]

# ---- check the board's parts against the board file -------------------------------------------------------------
def footprints(path):
    s = open(path, encoding="utf-8").read()
    out, i = {}, 0
    while (i := s.find("\n\t(footprint ", i)) >= 0:
        d, j, q = 0, i + 1, False
        while True:                                  # find the matching paren, skipping quoted strings
            ch = s[j]
            if q:
                if ch == "\\": j += 1
                elif ch == '"': q = False
            elif ch == '"': q = True
            elif ch == "(": d += 1
            elif ch == ")":
                d -= 1
                if d == 0: break
            j += 1
        fp = s[i + 2:j + 1]; i = j                    # from "(footprint" to its closing paren
        ref = re.search(r'\(property "Reference" "([^"]*)"', fp).group(1)
        if "(exclude_from_bom" in fp or re.search(r"\(attr [^)]*exclude_from_bom", fp): continue
        out[ref] = (re.match(r'\(footprint "(?:[^":]*:)?([^"]+)"', fp).group(1),
                    re.search(r'\(property "Value" "([^"]*)"', fp).group(1))
    return out
def expand(refs):
    r = []
    for p in refs.split(", "):
        m = re.fullmatch(r"([A-Z]+)(\d+)-[A-Z]*(\d+)", p)
        r += [f"{m.group(1)}{k}" for k in range(int(m.group(2)), int(m.group(3)) + 1)] if m else [p]
    return r
fps = footprints(BOARD_PCB)
listed = [r for (refs, _, _), _ in BOARD for r in expand(refs)]
assert sorted(listed) == sorted(fps) and len(set(listed)) == len(listed), sorted(set(fps) ^ set(listed))
for (refs, value, fpname), p in BOARD:
    assert p["qty"] == len(expand(refs)), refs
    for ref in expand(refs):
        assert fps[ref][0] == fpname and (value is None or fps[ref][1] == value), (ref, fps[ref], fpname, value)

# ---- how many to buy: the quantity used, in whole packs ----------------------------------------------------------
def buy(p):
    if not p["breaks"]: return None, None
    n = -(-p["qty"] // p["pack"])
    units = [u for q, u in p["breaks"] if q <= n]
    assert units, ("no price for", n, p["desc"])
    return n, units[-1]

# ---- spreadsheet -------------------------------------------------------------------------------------------------
F = lambda **k: Font(name="Arial", size=k.pop("size", 10), **k)
thin = Side(style="thin", color="BFBFBF"); box = Border(left=thin, right=thin, top=thin, bottom=thin)
wrap, centre = Alignment(wrap_text=True, vertical="top"), Alignment(horizontal="center", vertical="top")
USD, USD3, PCT = '"$"#,##0.00', '"$"#,##0.00#', "0%"
NAVY, SECT = "1F3864", "D9E1F2"
LINKS = {"Mouser": "https://www.mouser.com/ProductDetail/", "Amazon": "https://www.amazon.com/dp/",
         "OSH Park": "https://oshpark.com/", "Digi-Key": "https://www.digikey.com/en/products/result?keywords="}

def header(ws, cols, widths, row):
    for c, (h, w) in enumerate(zip(cols, widths), 1):
        cell = ws.cell(row, c, h); cell.font = F(bold=True, color="FFFFFF"); cell.fill = PatternFill("solid", fgColor=NAVY)
        cell.alignment = Alignment(vertical="center", wrap_text=True); cell.border = box
        ws.column_dimensions[cell.column_letter].width = w
    ws.row_dimensions[row].height = 30
def title(ws, text, note, ncol):
    ws["A1"] = text; ws["A1"].font = F(bold=True, size=14)
    ws["A2"] = note; ws["A2"].font = F(italic=True, color="595959"); ws["A2"].alignment = wrap
    ws.merge_cells(start_row=2, start_column=1, end_row=2, end_column=ncol); ws.row_dimensions[2].height = 40
    ws.page_setup.orientation = "landscape"; ws.page_setup.fitToWidth = 1; ws.page_setup.fitToHeight = 0
    ws.sheet_properties.pageSetUpPr.fitToPage = True
def section(ws, r, text, ncol):
    ws.cell(r, 1, text).font = F(bold=True)
    for c in range(1, ncol + 1): ws.cell(r, c).fill = PatternFill("solid", fgColor=SECT); ws.cell(r, c).border = box
    ws.merge_cells(start_row=r, start_column=1, end_row=r, end_column=ncol)

# Tick boxes: classic form checkboxes (VML), which OpenOffice, LibreOffice and every Excel open. Each is linked to a
# hidden cell past the last column (TRUE when ticked); a conditional format strikes the line through.
TICKS = {}
def tick(ws, r, ncol):
    col = get_column_letter(ncol + 1)
    ws.cell(r, ncol + 1, False); ws.column_dimensions[col].hidden = True
    TICKS.setdefault(ws.title, []).append((r, f"'{ws.title}'!${col}${r}"))
def strike_when_ticked(ws, r0, r1, ncol):
    ws.conditional_formatting.add(f"A{r0}:{get_column_letter(ncol)}{r1}", FormulaRule(
        formula=[f"${get_column_letter(ncol + 1)}{r0}=TRUE"], stopIfTrue=False, font=Font(strike=True, color="808080")))
def add_checkboxes(path, sheetnames):
    REL = "http://schemas.openxmlformats.org/officeDocument/2006/relationships"
    def vml(k, ticks):
        out = ['<xml xmlns:v="urn:schemas-microsoft-com:vml" xmlns:o="urn:schemas-microsoft-com:office:office" '
               'xmlns:x="urn:schemas-microsoft-com:office:excel">',
               f'<o:shapelayout v:ext="edit"><o:idmap v:ext="edit" data="{k}"/></o:shapelayout>',
               '<v:shapetype id="_x0000_t201" coordsize="21600,21600" o:spt="201" path="m,l,21600r21600,l21600,xe">'
               '<v:stroke joinstyle="miter"/><v:path shadowok="f" o:extrusionok="f" strokeok="f" fillok="f" '
               'o:connecttype="rect"/><o:lock v:ext="edit" shapetype="t"/></v:shapetype>']
        for j, (r, ref) in enumerate(ticks):
            out.append(f'<v:shape id="_x0000_s{k * 1024 + 1 + j}" type="#_x0000_t201" style="position:absolute;'
                       'margin-left:0;margin-top:0;width:24pt;height:14pt;z-index:1;visibility:visible" filled="f" '
                       'fillcolor="window [65]" stroked="f" strokecolor="windowText [64]" o:insetmode="auto">'
                       '<v:textbox style="mso-direction-alt:auto" o:singleclick="f"><div style="text-align:left"></div>'
                       '</v:textbox><x:ClientData ObjectType="Checkbox">'
                       f'<x:Anchor>0, 12, {r - 1}, 2, 0, 36, {r - 1}, 19</x:Anchor><x:SizeWithCells/>'
                       '<x:AutoFill>False</x:AutoFill><x:AutoLine>False</x:AutoLine><x:TextVAlign>Top</x:TextVAlign>'
                       f'<x:FmlaLink>{ref}</x:FmlaLink><x:NoThreeD/></x:ClientData></v:shape>')
        out.append("</xml>")
        return "\n".join(out)
    sheets = {f"xl/worksheets/sheet{i + 1}.xml": (i + 1, TICKS[t]) for i, t in enumerate(sheetnames) if t in TICKS}
    tmp = path + ".tmp"
    with zipfile.ZipFile(path) as zin, zipfile.ZipFile(tmp, "w", zipfile.ZIP_DEFLATED) as zout:
        names = zin.namelist()
        for item in zin.infolist():
            data = zin.read(item.filename)
            if item.filename in sheets:
                data = data.decode("utf-8").replace("</worksheet>", f'<legacyDrawing xmlns:r="{REL}" r:id="rIdTick"/>'
                                                    "</worksheet>").encode("utf-8")
            elif item.filename == "[Content_Types].xml":
                data = data.decode("utf-8").replace("</Types>", '<Default Extension="vml" ContentType="application/'
                                                    'vnd.openxmlformats-officedocument.vmlDrawing"/></Types>').encode("utf-8")
            elif item.filename.startswith("xl/worksheets/_rels/"):
                continue                                       # written below
            zout.writestr(item, data)
        for sheet, (k, ticks) in sheets.items():
            zout.writestr(f"xl/drawings/vmlDrawing{k}.vml", vml(k, ticks))
            rels = sheet.replace("worksheets/", "worksheets/_rels/") + ".rels"
            t = (zin.read(rels).decode("utf-8") if rels in names else
                 '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n<Relationships xmlns="http://schemas.'
                 'openxmlformats.org/package/2006/relationships"></Relationships>')
            zout.writestr(rels, t.replace("</Relationships>", f'<Relationship Id="rIdTick" Type="{REL}/vmlDrawing" '
                                          f'Target="../drawings/vmlDrawing{k}.vml"/></Relationships>'))
        for rels in names:
            if rels.startswith("xl/worksheets/_rels/") and rels.replace("_rels/", "")[:-5] not in sheets:
                zout.writestr(rels, zin.read(rels))
    shutil.move(tmp, path)

wb = Workbook(); wb.calculation = CalcProperties(fullCalcOnLoad=True)
ws = wb.active; ws.title = "BOM"
COLS = ["Done", "Where", "Qty used", "Part", "Manufacturer", "Mfr part number", "Supplier", "Supplier part number",
        "Buy", "Unit price", "Tariff", "Total", "Notes"]
NC = len(COLS)
title(ws, "Heli Collective - bill of materials",
      "Everything to buy for one collective: Buy is the quantity used (packs where a seller sells only packs). Prices "
      "in USD before shipping, from the 2026 Digi-Key and Mouser invoices where bought, otherwise listings checked "
      f"{CHECKED}. Tariff is what was charged, or Mouser's US estimate; Total includes it. "
      "Tick Done to strike a line through.", NC)
HR = 4; header(ws, COLS, [6, 18, 7, 44, 15, 22, 13, 22, 6, 9, 7, 10, 40], HR)
r, first_item = HR, HR + 1
for sec, items in SECTIONS:
    r += 1; section(ws, r, sec, NC)
    for p in items:
        r += 1
        n, unit = buy(p)
        vals = ["", p["where"], p["qty"], p["desc"], p["mfr"], p["mpn"], p["sup"], p["spn"], n, unit,
                p["tariff"] if p["sup"] in ("Mouser", "Digi-Key") else None,
                f"=I{r}*J{r}*(1+K{r})" if n else None,
                p["notes"]]
        for c, v in enumerate(vals, 1):
            cell = ws.cell(r, c, v); cell.font = F(); cell.alignment = wrap; cell.border = box
        for c in (1, 3, 9, 11): ws.cell(r, c).alignment = centre
        ws.cell(r, 10).number_format = USD3; ws.cell(r, 12).number_format = USD; ws.cell(r, 11).number_format = PCT
        url = p["url"] or (LINKS.get(p["sup"], "") + p["spn"] if p["sup"] in LINKS else None)
        if url and (p["spn"] or p["sup"] == "OSH Park"):
            cell = ws.cell(r, 8 if p["spn"] else 7); cell.hyperlink = url
            cell.font = F(color="0563C1", underline="single")
        tick(ws, r, NC)
last = r
strike_when_ticked(ws, first_item, last, NC)
r += 2
ws.cell(r, 11, "Total").font = F(bold=True)
ws.cell(r, 12, f"=SUM(L{first_item}:L{last})").font = F(bold=True); ws.cell(r, 12).number_format = USD
ws.cell(r, 1, "The Local lines are unpriced: buy them at a hardware store.").font = F(italic=True, color="595959")
ws.merge_cells(start_row=r, start_column=1, end_row=r, end_column=9)
ws.freeze_panes = f"C{HR + 1}"; ws.print_title_rows = f"{HR}:{HR}"

ws2 = wb.create_sheet("Printed parts")
title(ws2, "Heli Collective - printed parts", "Print the fit-test coupons first. Paths are from the repository root. "
      "Tick Done to strike a line through.", 5)
header(ws2, ["Done", "Assembly", "File", "Qty", "How to print"], [6, 10, 62, 6, 60], 4)
for i, (asm, f, q, note) in enumerate(PRINTED, 1):
    for c, v in enumerate(["", asm, f, q, note], 1):
        cell = ws2.cell(4 + i, c, v); cell.font = F(); cell.alignment = wrap; cell.border = box
    ws2.cell(4 + i, 4).alignment = centre
    tick(ws2, 4 + i, 5)
strike_when_ticked(ws2, 5, 4 + len(PRINTED), 5)
ws2.freeze_panes = "A5"

wb.save(OUT)
add_checkboxes(OUT, wb.sheetnames)
print(f"{len(fps)} board parts checked; {sum(len(i) for _, i in SECTIONS)} BOM lines; wrote {OUT}")
