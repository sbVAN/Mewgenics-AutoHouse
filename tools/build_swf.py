"""Generate AutoHouse Flash SWF UI assets and matching C hitbox layout header.

SWF binary encoder adapted from Auto Furniture / Improved Inventory (MIT, copyright 2026 anitosq).
"""
from __future__ import annotations

from pathlib import Path
import struct

ROOT = Path(__file__).resolve().parents[1]

PAPER_FILL = (232, 225, 206, 255)
CARD_FILL = (224, 217, 198, 255)
CALCULATE_FILL = (224, 219, 177, 255)
APPLY_FILL = (187, 212, 170, 255)
CORAL_FILL = (228, 188, 176, 255)
TAB_ACTIVE_FILL = (214, 205, 182, 255)
INK = (54, 50, 42, 255)

LAUNCHER_HITS = [(0, 0, 150, 34)]
PANEL_HITS = [(626, 6, 42, 40)] + [(18 + i * 162, 52, 156, 34) for i in range(4)]

STRAT_HITS = (
    [(18, 6 + i * 54, 376, 46) for i in range(5)]
    + [(412, 6 + i * 48, 250, 40) for i in range(5)]
    + [(18 + i * 163, 336, 154, 40) for i in range(4)]
)
PREV_HITS = [(518, 2, 144, 32), (518, 354, 144, 34)]
CAT_HITS = [(18, 350, 56, 36), (84, 350, 56, 36)]
CULL_HITS = [
    (18, 350, 46, 36),
    (70, 350, 46, 36),
    (194, 350, 96, 36),
    (298, 350, 96, 36),
    (402, 350, 150, 36),
    (560, 350, 102, 36),
]
CAT_ROW_HITS = [(18, 0, 570, 35), (592, 4, 62, 27)]


class Bits:
    def __init__(self) -> None:
        self.bits: list[int] = []

    def put(self, value: int, count: int) -> None:
        self.bits.extend((value >> i) & 1 for i in reversed(range(count)))

    def bytes(self) -> bytes:
        self.bits.extend([0] * (-len(self.bits) % 8))
        return bytes(
            sum(self.bits[i + j] << (7 - j) for j in range(8))
            for i in range(0, len(self.bits), 8)
        )


def bit_width(*values: int) -> int:
    return max(2, max(abs(v).bit_length() + 1 for v in values))


def swf_rect(x0: int, y0: int, x1: int, y1: int) -> bytes:
    b = Bits()
    n = bit_width(x0, y0, x1, y1)
    b.put(n, 5)
    for v in (x0, x1, y0, y1):
        b.put(v, n)
    return b.bytes()


def swf_tag(code: int, body: bytes = b"") -> bytes:
    n = len(body)
    return struct.pack("<H", code * 64 + min(n, 63)) + (
        struct.pack("<I", n) if n >= 63 else b""
    ) + body


class Movie:
    def __init__(self) -> None:
        self.tags = [swf_tag(71, b"fonts.swf\0\1\0\0\0")]
        self.next = 1
        self.exports: list[tuple[int, str]] = []

    def polygon(self, points: list[tuple[float, float]], color: tuple[int, int, int, int]) -> int:
        ident = self.next
        self.next += 1
        b = Bits()
        b.put(1, 4)
        b.put(0, 4)
        coords = [(round(x * 20), round(y * 20)) for x, y in points]
        x, y = coords[0]
        b.put(0, 1)
        b.put(3, 5)
        n = bit_width(x, y)
        b.put(n, 5)
        b.put(x, n)
        b.put(y, n)
        b.put(1, 1)
        for nx, ny in coords[1:] + coords[:1]:
            dx, dy = nx - x, ny - y
            if dx or dy:
                n = bit_width(dx, dy)
                assert n <= 17
                b.put(3, 2)
                b.put(n - 2, 4)
                b.put(1, 1)
                b.put(dx, n)
                b.put(dy, n)
            x, y = nx, ny
        b.put(0, 6)
        bounds = swf_rect(
            min(p[0] for p in coords),
            min(p[1] for p in coords),
            max(p[0] for p in coords),
            max(p[1] for p in coords),
        )
        self.tags.append(
            swf_tag(32, struct.pack("<H", ident) + bounds + b"\1\0" + bytes(color) + b"\0" + b.bytes())
        )
        return ident

    def box(self, x: float, y: float, w: float, h: float, color: tuple[int, int, int, int]) -> int:
        return self.polygon([(x, y), (x + w, y), (x + w, y + h), (x, y + h)], color)

    def paper(self, x: float, y: float, w: float, h: float, fill: tuple[int, int, int, int] = PAPER_FILL) -> list[int]:
        edge = [
            (x + 1, y + 1),
            (x + w * 0.42, y),
            (x + w - 2, y + 1),
            (x + w, y + h - 3),
            (x + w - 2, y + h),
            (x + w * 0.36, y + h - 1),
            (x, y + h - 2),
        ]
        return [
            self.polygon([(a + 1, b + 2) for a, b in edge], (38, 33, 24, 55)),
            self.polygon(edge, INK),
            self.polygon(
                [
                    (x + 3, y + 3),
                    (x + w * 0.42, y + 2),
                    (x + w - 4, y + 3),
                    (x + w - 2, y + h - 4),
                    (x + w - 4, y + h - 2),
                    (x + 2, y + h - 4),
                ],
                fill,
            ),
        ]

    def field(self, x: int, y: int, w: int, h: int, size: int, initial: str = "", align: int = 0, wrap: bool = False) -> int:
        ident = self.next
        self.next += 1
        flags = 0x8000 | 0x0800 | 0x0400 | 0x0080 | 0x0020 | 0x0010 | 0x0001
        if wrap:
            flags |= 0x4000 | 0x2000
        body = struct.pack("<H", ident) + swf_rect(x * 20, y * 20, (x + w) * 20, (y + h) * 20)
        body += struct.pack(">H", flags) + b"Edmundm\0" + struct.pack("<H", size * 20) + bytes(INK)
        body += struct.pack("<BHHHh", align, 0, 0, 0, 0) + b"\0" + initial.encode("ascii") + b"\0"
        self.tags.append(swf_tag(37, body))
        return ident

    def sprite(self, name: str, parts: list[int | tuple[int, str]], export: bool = True) -> int:
        ident = self.next
        self.next += 1
        body = struct.pack("<HH", ident, 1)
        for depth, part in enumerate(parts, 1):
            if isinstance(part, tuple):
                value, instance = part
                assert len(instance) <= 15, f"Instance name > 15 chars: {instance}"
                body += swf_tag(26, b"\x26" + struct.pack("<HH", depth, value) + b"\0" + instance.encode("ascii") + b"\0")
            else:
                body += swf_tag(26, b"\6" + struct.pack("<HH", depth, part) + b"\0")
        self.tags.append(swf_tag(39, body + swf_tag(1) + swf_tag(0)))
        if export:
            self.exports.append((ident, name))
        return ident

    def feedback(self, parts: list[int | tuple[int, str]], rectangles: list[tuple[int, int, int, int]]) -> list[int | tuple[int, str]]:
        for i, (x, y, w, h) in enumerate(rectangles):
            for state in range(3):
                name = f"fx{state}_{i}"
                color = (232, 225, 206, 175) if state == 2 else (54, 50, 42, 45 if state else 17)
                shapes = [self.box(x + 2, y + 2, w - 4, h - 4, color)]
                if state < 2:
                    shapes.append(self.box(x + 4, y + h - 5, w - 8, 2, (54, 50, 42, 170 if state else 105)))
                parts.append((self.sprite(name, shapes, export=False), name))
        return parts

    def write(self, path: Path) -> None:
        exports = struct.pack("<H", len(self.exports)) + b"".join(
            struct.pack("<H", i) + n.encode("ascii") + b"\0" for i, n in self.exports
        )
        body = (
            swf_rect(0, 0, 12800, 7200)
            + struct.pack("<HH", 24 * 256, 1)
            + swf_tag(69, struct.pack("<I", 8))
            + b"".join(self.tags)
            + swf_tag(76, exports)
            + swf_tag(1)
            + swf_tag(0)
        )
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(b"FWS\x0a" + struct.pack("<I", len(body) + 8) + body)


def build(out_root: Path | None = None) -> tuple[Path, Path]:
    if out_root is None:
        out_root = ROOT / "build" / "AutoHouse"
    m = Movie()

    # 1. Modal shade
    m.sprite("AHShade", [m.box(-1600, -1000, 3200, 2000, (0, 0, 0, 90))])

    # 2. Top-bar launcher pill button (150x34)
    l_parts: list[int | tuple[int, str]] = m.paper(0, 0, 150, 34, fill=CALCULATE_FILL)
    l_parts += [(m.field(6, 5, 138, 26, 18, "AutoHouse", align=2), "label")]
    m.sprite("AHLauncher", m.feedback(l_parts, LAUNCHER_HITS))

    # 3. Main Panel Frame (680x560)
    p_parts: list[int | tuple[int, str]] = m.paper(0, 0, 680, 560)
    p_parts += [
        (m.field(18, 10, 590, 34, 24, "AutoHouse"), "title"),
        m.field(634, 8, 28, 34, 24, "X", align=2),
    ]
    for i in range(4):
        x = 18 + i * 162
        p_parts += m.paper(x, 52, 156, 34, fill=TAB_ACTIVE_FILL)
        p_parts += [(m.field(x + 4, 57, 148, 26, 18, f"Tab{i}", align=2), f"tab{i}")]
    p_parts += [
        m.box(18, 92, 644, 1, (54, 50, 42, 95)),
        m.box(18, 492, 644, 1, (54, 50, 42, 95)),
        (m.field(18, 498, 644, 52, 17, "Ready", wrap=True), "status"),
    ]
    m.sprite("AHPanel", m.feedback(p_parts, PANEL_HITS))

    # 4. Tab 0: Strategy & Options overlay (680x390, placed at y+98)
    s_parts: list[int | tuple[int, str]] = []
    for i in range(5):
        y = 6 + i * 54
        s_parts += m.paper(18, y, 376, 46, fill=CARD_FILL)
        s_parts += m.paper(26, y + 11, 22, 22)
        s_parts += [
            (m.field(27, y + 9, 20, 24, 19, "", align=2), f"srad{i}"),
            (m.field(56, y + 3, 330, 22, 17, f"S{i}"), f"snam{i}"),
            (m.field(56, y + 24, 330, 18, 13, ""), f"sdsc{i}"),
        ]
    for i in range(5):
        y = 6 + i * 48
        s_parts += m.paper(412, y + 6, 26, 26)
        s_parts += [
            (m.field(414, y + 5, 22, 26, 20, "", align=2), f"ochk{i}"),
            (m.field(446, y + 7, 216, 26, 17, f"Opt{i}"), f"olbl{i}"),
        ]
    s_parts += m.paper(412, 250, 250, 72, fill=CARD_FILL)
    s_parts += [(m.field(420, 256, 234, 60, 15, "", wrap=True), "shnt")]
    btn_cfg = [
        ("b_calc", CALCULATE_FILL, "Calc"),
        ("b_apply", APPLY_FILL, "Apply"),
        ("b_undo", PAPER_FILL, "Undo"),
        ("b_poop", PAPER_FILL, "Poop"),
    ]
    for idx, (inst, fill, init_lbl) in enumerate(btn_cfg):
        x = 18 + idx * 163
        s_parts += m.paper(x, 336, 154, 40, fill=fill)
        s_parts += [(m.field(x + 4, 342, 146, 28, 19, init_lbl, align=2), inst)]
    m.sprite("AHTabStrat", m.feedback(s_parts, STRAT_HITS))

    # 5. Tab 1: Plan Preview overlay (680x390, placed at y+98)
    pv_parts: list[int | tuple[int, str]] = [
        (m.field(18, 5, 492, 28, 17, ""), "psummary"),
    ]
    pv_parts += m.paper(518, 2, 144, 32, fill=APPLY_FILL)
    pv_parts += [(m.field(522, 6, 136, 24, 17, "Apply", align=2), "p_apply")]
    pv_parts += [(m.field(18, 358, 492, 28, 14, ""), "p_hint")]
    pv_parts += m.paper(518, 354, 144, 34, fill=CALCULATE_FILL)
    pv_parts += [(m.field(522, 359, 136, 24, 16, "Culls", align=2), "p_cull")]
    m.sprite("AHTabPrev", m.feedback(pv_parts, PREV_HITS))

    # Room preview row sprite (644x58)
    rr_parts: list[int | tuple[int, str]] = m.paper(18, 0, 644, 58, fill=CARD_FILL)
    rr_parts += [
        (m.field(28, 4, 240, 24, 17, ""), "r_title"),
        (m.field(270, 4, 382, 24, 15, "", align=1), "r_cats"),
        (m.field(28, 30, 624, 24, 15, ""), "r_stats"),
    ]
    m.sprite("AHPrevRow", rr_parts)

    # 6. Tab 2: Discard recommendations overlay (680x390, placed at y+98)
    cu_parts: list[int | tuple[int, str]] = [
        (m.field(18, 4, 34, 24, 15, ""), "h_lock"),
        (m.field(56, 4, 156, 24, 15, ""), "h_name"),
        (m.field(216, 4, 74, 24, 15, ""), "h_stat"),
        (m.field(294, 4, 62, 24, 15, ""), "h_mut"),
        (m.field(360, 4, 50, 24, 15, ""), "h_coi"),
        (m.field(414, 4, 174, 24, 15, ""), "h_note"),
        (m.field(592, 4, 66, 24, 15, "", align=2), "h_act"),
        m.box(18, 28, 644, 1, (54, 50, 42, 75)),
        (m.field(18, 166, 644, 34, 19, "", align=2), "empty"),
    ]
    for x, d_pts in [
        (18, [(46, 359), (35, 368), (46, 377), (42, 380), (27, 368), (42, 356)]),
        (70, [(88, 359), (99, 368), (88, 377), (92, 380), (107, 368), (92, 356)]),
    ]:
        cu_parts += m.paper(x, 350, 46, 36)
        cu_parts.append(m.polygon(d_pts, INK))
    cu_parts += [(m.field(122, 355, 66, 28, 16, "1 / 1", align=2), "page")]
    for bx, bw, bfill, binst in [
        (194, 96, PAPER_FILL, "b_selall"),
        (298, 96, CALCULATE_FILL, "b_prot"),
        (402, 150, CORAL_FILL, "b_cull"),
        (560, 102, PAPER_FILL, "b_clr"),
    ]:
        cu_parts += m.paper(bx, 350, bw, 36, fill=bfill)
        cu_parts += [(m.field(bx + 4, 356, bw - 8, 26, 15, "", align=2), binst)]
    m.sprite("AHTabCull", m.feedback(cu_parts, CULL_HITS))

    # 7. Tab 3: Protection management overlay (680x390, placed at y+98)
    cl_parts: list[int | tuple[int, str]] = [
        (m.field(18, 4, 34, 24, 15, ""), "h_lock"),
        (m.field(56, 4, 156, 24, 15, ""), "h_name"),
        (m.field(216, 4, 74, 24, 15, ""), "h_stat"),
        (m.field(294, 4, 62, 24, 15, ""), "h_mut"),
        (m.field(360, 4, 50, 24, 15, ""), "h_coi"),
        (m.field(414, 4, 174, 24, 15, ""), "h_note"),
        (m.field(592, 4, 66, 24, 15, "", align=2), "h_act"),
        m.box(18, 28, 644, 1, (54, 50, 42, 75)),
        (m.field(18, 166, 644, 34, 19, "", align=2), "empty"),
    ]
    for x, d_pts in [
        (18, [(51, 359), (40, 368), (51, 377), (47, 380), (32, 368), (47, 356)]),
        (84, [(107, 359), (118, 368), (107, 377), (111, 380), (126, 368), (111, 356)]),
    ]:
        cl_parts += m.paper(x, 350, 56, 36)
        cl_parts.append(m.polygon(d_pts, INK))
    cl_parts += [
        (m.field(150, 355, 160, 28, 17, "1 / 1"), "page"),
        (m.field(314, 356, 348, 26, 15, "", align=1), "c_hint"),
    ]
    m.sprite("AHTabCats", m.feedback(cl_parts, CAT_HITS))

    # Cat list row sprite (644x35, placed at x, y - (130 + i*39)*s)
    cr_parts: list[int | tuple[int, str]] = m.paper(18, 0, 644, 35, fill=CARD_FILL)
    cr_parts += m.paper(24, 4, 26, 26)
    cr_parts += [
        (m.field(26, 4, 22, 26, 18, "", align=2), "lock"),
        (m.field(56, 5, 156, 24, 15, ""), "name"),
        (m.field(216, 5, 74, 24, 15, ""), "stats"),
        (m.field(294, 5, 62, 24, 15, ""), "mut"),
        (m.field(360, 5, 50, 24, 15, ""), "coi"),
        (m.field(414, 5, 174, 24, 14, ""), "note"),
    ]
    cr_parts += m.paper(592, 4, 62, 27, fill=CORAL_FILL)
    cr_parts += [(m.field(594, 6, 58, 23, 14, "", align=2), "act")]
    m.sprite("AHCatRow", m.feedback(cr_parts, CAT_ROW_HITS))

    swf_path = out_root / "swfs" / "auto_house.swf"
    m.write(swf_path)
    append_path = out_root / "swfs" / "swflist.gon.append"
    append_path.write_text("game [ auto_house.swf ]\n", encoding="ascii")

    csv_dir = out_root / "data" / "text"
    csv_dir.mkdir(parents=True, exist_ok=True)
    (csv_dir / "combined.csv.append").write_text(
        "field1,field2,field3,field4,field5,field6,field7,field8,field9,field10,field11,field12\n"
        "KEY,en,notes,sp,fr,de,it,pt-br,ru,ko,ja,zh-cn\n"
        "AUTO_HOUSE_NAME,Auto House,Mod name,Auto House,Auto House,Auto House,Auto House,Auto House,Auto House,Auto House,Auto House,全屋智能统筹\n",
        encoding="utf-8",
    )

    layout_h = ROOT / "build" / "ah_ui_layout.h"
    layout_lines = [
        "/* Auto-generated by tools/build_swf.py. Do not edit by hand. */",
        "#ifndef AH_UI_LAYOUT_H",
        "#define AH_UI_LAYOUT_H",
        "typedef struct { double x, y, w, h; } AHUIBox;",
    ]
    for name, boxes in [
        ("ah_launcher_boxes", LAUNCHER_HITS),
        ("ah_panel_boxes", PANEL_HITS),
        ("ah_strat_boxes", STRAT_HITS),
        ("ah_prev_boxes", PREV_HITS),
        ("ah_cat_boxes", CAT_HITS),
        ("ah_cull_boxes", CULL_HITS),
        ("ah_cat_row_boxes", CAT_ROW_HITS),
    ]:
        layout_lines.append(
            f"static const AHUIBox {name}[] = {{"
            + ",".join("{" + ",".join(map(str, b)) + "}" for b in boxes)
            + "};"
        )
    layout_lines.append("#endif")
    layout_h.write_text("\n".join(layout_lines) + "\n", encoding="ascii")

    print(f"Built {swf_path} ({swf_path.stat().st_size} bytes)")
    return swf_path, append_path


if __name__ == "__main__":
    build()
