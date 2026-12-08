#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 mindreset
# SPDX-License-Identifier: Apache-2.0
"""从 vendor 的 Lucide SVG 生成固件图标掩模。

中文：界面图标统一经此生成器输出。tools/icons/lucide/*.svg 是 Lucide 原图（ISC），
本脚本把它们的描边光栅化成 4bpp alpha 掩模，按板型输出 boards/<设备>/src/main/assets/ui_icons.h。
不依赖 cairosvg / svglib：路径解析、圆弧转三次贝塞尔、超采样描边都在这里实现，
所以任何机器上跑出来的字节完全一致。

English: The shared icon generator for the firmware. tools/icons/lucide/*.svg
are upstream Lucide artworks (ISC); this script strokes and rasterizes them into
4bpp alpha masks for boards/<board>/src/main/assets/ui_icons.h. No cairosvg or svglib dependency:
path parsing, arc-to-cubic conversion and supersampled stroking all live here, so
the output bytes are identical on every machine.

冻结：不要手改生成头或覆盖 main/assets/ui_icons.h 选择器；加图标改清单并按板型重跑。
Frozen: never hand-edit generated headers or replace the shared selector. Extend the list and
re-running this script.
"""
from __future__ import annotations

import math
import argparse
import json
import os
import re
import zlib
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw

ROOT = Path(__file__).resolve().parents[1]
SOURCE_DIR = ROOT / "tools/icons/lucide"
ANIMATE_DIR = ROOT / "tools/icons/animateicons"
PICO_NAV_DIR = ROOT / "tools/icons/pico-nav"

NAV_ICON_SOURCES = {
    "tabler-folder-up": ROOT / "tools/icons/tabler/folder-up.svg",
    "heroicons-adjustments-horizontal": ROOT / "tools/icons/heroicons/adjustments-horizontal.svg",
    "nav-shelf-book": ROOT / "tools/icons/phosphor/book-page-edge.svg",
    "nav-home-selected": PICO_NAV_DIR / "home-fill.svg",
    "nav-shelf-selected": PICO_NAV_DIR / "shelf-fill.svg",
    "nav-files-outline": PICO_NAV_DIR / "files-outline.svg",
    "nav-files-selected": PICO_NAV_DIR / "files-outline.svg",
    "nav-settings-selected": PICO_NAV_DIR / "settings-selected.svg",
    "nav-settings-midpoint": PICO_NAV_DIR / "settings-midpoint.svg",
}
PICO_NAV_STATES = (
    "nav-home-selected", "nav-shelf-selected", "nav-files-outline", "nav-files-selected",
    "nav-settings-selected", "nav-settings-midpoint",
)

def icon_source(name: str) -> Path:
    if name in NAV_ICON_SOURCES:
        return NAV_ICON_SOURCES[name]
    return (ANIMATE_DIR if name.startswith(("pager-", "animate-")) else SOURCE_DIR) / f"{name}.svg"
view_marker = ROOT / '.kiiko-source-view.json'
DEFAULT_BOARD = os.environ.get('KIIKO_BOARD') or (json.loads(view_marker.read_text())['board'] if view_marker.exists() else 'pico')
if DEFAULT_BOARD not in ('pico', 'metalio47'):
    raise ValueError('Unknown KIIKO_BOARD: ' + DEFAULT_BOARD)
HEADER = ROOT / 'boards' / DEFAULT_BOARD / 'src/main/assets/ui_icons.h'
PREVIEW = ROOT / f'docs/local/ui-icons-{DEFAULT_BOARD}-preview.png'

# 掩模边长。显示端最大画到 72px（电源弹窗的两枚大图标），其余都在 48px 以下，
# 所以每次绘制都是降采样，不会出现放大糊边。
# Mask side. The largest on-screen draw is 72 px (the two power-dialog marks) and
# everything else stays under 48 px, so every draw is a downscale with no upscale blur.
MASK_SIZE = 72
# 描边超采样倍率：先按 8 倍画，再 LANCZOS 缩回来做抗锯齿。
# Stroke supersampling: draw at 8x, then LANCZOS back down for antialiasing.
SUPERSAMPLE = 8
# Lucide 画布边长。/ Lucide canvas side.
VIEWBOX = 24.0
# 三次贝塞尔和圆弧的展平段数，够 384px 画布用。
# Flattening resolution for cubics and arcs; plenty for a 384px canvas.
CURVE_STEPS = 24

# 图标清单顺序保持 ABI；新增 AnimateIcons 分页图标放末尾。/ Preserve enum order; append approved AnimateIcons pager masks.
# Icon list; order defines the ui_icon_t enum. Each name must exist as a vendored SVG.
COMMON_ICONS = (
    "house",             # 底栏·首页 / nav home
    "library-big",       # 底栏·书架、书架样式 / nav shelf, shelf style
    "folder-open",       # 底栏·文件管理 / nav files
    "sliders-horizontal",# 底栏·设置 / nav settings
    "chevron-left",      # 返回 / back
    "chevron-up",        # 菜单把手·展开 / menu handle, open
    "chevron-down",      # 菜单把手·收起 / menu handle, close
    "wifi",              # 状态栏无线、无线连接 / status wifi, wireless setting
    "bluetooth",         # 蓝牙 / bluetooth
    "type",              # 系统字体 / system font
    "a-large-small",     # 系统字号 / system font size
    "ticket",            # 锁屏样式·阅读票根 / lock style ticket
    "eye-closed",          # 自动休眠锁屏 / auto sleep lock
    "lock",              # 锁屏密码 / lock screen password
    "clock",             # 日期与时间 / date and time
    "contrast",          # 系统对比度 / system contrast
    "copy",              # 保存与恢复 / save and restore
    "power",             # 关机睡眠 / shutdown and sleep
    "text-align-start",  # 状态栏签名 / status bar signature
    "refresh-cw",        # 首页强刷、阅读刷新设置 / home full refresh, reader refresh settings
    "zap",               # 电池充电闪电 / battery charging bolt
    "list",              # 阅读工具栏·目录 / reader toolbar, table of contents
    "bookmark",          # 阅读工具栏·书签（未保存）/ reader toolbar, bookmark
    "bookmark-check",    # 阅读工具栏·书签（已保存）/ reader toolbar, saved bookmark
    "chart-column",      # 阅读工具栏·阅读统计 / reader toolbar, reading statistics
    "folder",            # 文件管理·文件夹行 / file manager, folder row
    "file",              # 文件管理·文件行 / file manager, file row
    "rotate-cw",         # 电源弹窗·重启 / power dialog, restart
    "radio-tower",       # 传书页·创建热点 / transfer page, create hotspot
    "chevron-right",     # 书架下一页 / next shelf page
    "download",          # 系统升级 / system upgrade
    "cpu",               # BOOT 刷机 / boot flashing
    "book-open",         # 阅读设置 / reading settings
    "pager-chevron-first", # AnimateIcons / first page
    "pager-chevron-last",  # AnimateIcons / last page
    "animate-circle-chevron-left", # AnimateIcons / shared back
    "animate-bookmark-plus", # 阅读题头已收藏 / saved reader-header favorite
    "x",                 # 电源弹窗·取消 / power dialog, cancel
    "hard-drive", "file-image", "usb", "folder-input", "trash", "layout-grid", "search", "expand", "book", "book-bookmark", "palette", # 文件管理 / file hub
)

def icons_for_board(board):
    if board not in ('pico', 'metalio47'):
        raise ValueError('Unknown board: ' + board)
    split = COMMON_ICONS.index('pager-chevron-first')
    extra = ('sun', 'thermometer', 'lightbulb') if board == 'metalio47' else ('timer',)
    keyboard = ('arrow-big-up', 'delete', 'tabler-folder-up',
                'heroicons-adjustments-horizontal', 'nav-shelf-book') if board == 'pico' else ()
    bottom_keys = ('corner-down-left', 'arrow-up', 'arrow-down') if board == 'pico' else ()
    nav_states = PICO_NAV_STATES if board == 'pico' else ()
    return COMMON_ICONS[:split] + extra + COMMON_ICONS[split:] + keyboard + bottom_keys + nav_states

ICONS = icons_for_board(DEFAULT_BOARD)

_NUMBER = re.compile(r"[-+]?(?:\d*\.\d+|\d+\.?)(?:[eE][-+]?\d+)?")
_COMMAND = re.compile(r"[MmZzLlHhVvCcSsQqTtAa]")


# ---------------------------------------------------------------- SVG 解析 / SVG parsing

class _PathReader:
    """SVG 路径串游标。

    中文：圆弧的 large-arc 和 sweep 是单字符标志位，SVG 允许连写成 `00` 或 `01`，
    所以这两个必须按字符读，不能当数字一起分词（zap.svg 就用了 `0 00-2.474`）。
    其余参数仍按数字扫描，处理 `1.5.5`、`-3`、`.5` 这类紧凑写法。

    English: An arc's large-arc and sweep are single-character flags and SVG lets
    them run together as `00` or `01`, so they must be read character by character
    instead of being tokenized as numbers (zap.svg writes `0 00-2.474`). All other
    parameters are scanned as numbers, which covers compact forms like `1.5.5`.
    """

    def __init__(self, d: str) -> None:
        self.d = d
        self.i = 0

    def _skip(self) -> None:
        while self.i < len(self.d) and self.d[self.i] in " \t\r\n,":
            self.i += 1

    def eof(self) -> bool:
        self._skip()
        return self.i >= len(self.d)

    def at_command(self) -> bool:
        self._skip()
        return self.i < len(self.d) and _COMMAND.match(self.d[self.i]) is not None

    def command(self) -> str:
        self._skip()
        letter = self.d[self.i]
        self.i += 1
        return letter

    def number(self) -> float:
        self._skip()
        match = _NUMBER.match(self.d, self.i)
        if match is None:
            raise ValueError(
                f"expected a number at {self.i}: {self.d[self.i:self.i + 12]!r}"
            )
        self.i = match.end()
        return float(match.group())

    def flag(self) -> bool:
        self._skip()
        if self.i < len(self.d) and self.d[self.i] in "01":
            self.i += 1
            return self.d[self.i - 1] == "1"
        raise ValueError(
            f"expected an arc flag at {self.i}: {self.d[self.i:self.i + 12]!r}"
        )


def _arc_to_cubics(
    x1: float, y1: float, rx: float, ry: float, phi_deg: float,
    large_arc: bool, sweep: bool, x2: float, y2: float,
) -> list[tuple[float, float, float, float, float, float]]:
    """SVG 椭圆弧转三次贝塞尔（规范 F.6.5）。返回 (c1x,c1y,c2x,c2y,x,y) 列表。"""
    if rx == 0 or ry == 0:
        return [(x1, y1, x2, y2, x2, y2)]
    rx, ry = abs(rx), abs(ry)
    phi = math.radians(phi_deg)
    cos_phi, sin_phi = math.cos(phi), math.sin(phi)

    # 步骤 1：把端点变到椭圆坐标系。
    dx2, dy2 = (x1 - x2) / 2.0, (y1 - y2) / 2.0
    x1p = cos_phi * dx2 + sin_phi * dy2
    y1p = -sin_phi * dx2 + cos_phi * dy2

    # 步骤 2：半径不足时按比例放大。
    lam = (x1p * x1p) / (rx * rx) + (y1p * y1p) / (ry * ry)
    if lam > 1.0:
        scale = math.sqrt(lam)
        rx *= scale
        ry *= scale

    # 步骤 3：求圆心。
    num = rx * rx * ry * ry - rx * rx * y1p * y1p - ry * ry * x1p * x1p
    den = rx * rx * y1p * y1p + ry * ry * x1p * x1p
    factor = math.sqrt(max(0.0, num / den)) if den else 0.0
    if large_arc == sweep:
        factor = -factor
    cxp = factor * rx * y1p / ry
    cyp = -factor * ry * x1p / rx
    cx = cos_phi * cxp - sin_phi * cyp + (x1 + x2) / 2.0
    cy = sin_phi * cxp + cos_phi * cyp + (y1 + y2) / 2.0

    # 步骤 4：起止角。
    def angle(ux: float, uy: float, vx: float, vy: float) -> float:
        dot = ux * vx + uy * vy
        norm = math.hypot(ux, uy) * math.hypot(vx, vy)
        if norm == 0:
            return 0.0
        value = max(-1.0, min(1.0, dot / norm))
        sign = -1.0 if (ux * vy - uy * vx) < 0 else 1.0
        return sign * math.acos(value)

    theta1 = angle(1.0, 0.0, (x1p - cxp) / rx, (y1p - cyp) / ry)
    delta = angle(
        (x1p - cxp) / rx, (y1p - cyp) / ry,
        (-x1p - cxp) / rx, (-y1p - cyp) / ry,
    )
    if not sweep and delta > 0:
        delta -= 2 * math.pi
    elif sweep and delta < 0:
        delta += 2 * math.pi

    # 步骤 5：按不超过 90 度一段切分，每段用标准三次贝塞尔逼近。
    segments = max(1, int(math.ceil(abs(delta) / (math.pi / 2.0))))
    step = delta / segments
    alpha = 4.0 / 3.0 * math.tan(step / 4.0)

    def point(t: float) -> tuple[float, float]:
        cos_t, sin_t = math.cos(t), math.sin(t)
        return (
            cx + rx * cos_t * cos_phi - ry * sin_t * sin_phi,
            cy + rx * cos_t * sin_phi + ry * sin_t * cos_phi,
        )

    def derivative(t: float) -> tuple[float, float]:
        cos_t, sin_t = math.cos(t), math.sin(t)
        return (
            -rx * sin_t * cos_phi - ry * cos_t * sin_phi,
            -rx * sin_t * sin_phi + ry * cos_t * cos_phi,
        )

    cubics = []
    theta = theta1
    for _ in range(segments):
        theta_next = theta + step
        px, py = point(theta)
        qx, qy = point(theta_next)
        dx1, dy1 = derivative(theta)
        dx3, dy3 = derivative(theta_next)
        cubics.append((
            px + alpha * dx1, py + alpha * dy1,
            qx - alpha * dx3, qy - alpha * dy3,
            qx, qy,
        ))
        theta = theta_next
    return cubics


def _flatten_cubic(
    x0: float, y0: float, c1x: float, c1y: float,
    c2x: float, c2y: float, x1: float, y1: float,
) -> list[tuple[float, float]]:
    """三次贝塞尔均匀取样，丢掉起点（调用方已经有了）。"""
    points = []
    for i in range(1, CURVE_STEPS + 1):
        t = i / CURVE_STEPS
        u = 1.0 - t
        a, b, c, d = u * u * u, 3 * u * u * t, 3 * u * t * t, t * t * t
        points.append((
            a * x0 + b * c1x + c * c2x + d * x1,
            a * y0 + b * c1y + c * c2y + d * y1,
        ))
    return points


def parse_path(d: str) -> list[tuple[list[tuple[float, float]], bool]]:
    """把 d 解析成子路径列表；每项是 (点列, 是否闭合)。"""
    reader = _PathReader(d)
    subpaths: list[tuple[list[tuple[float, float]], bool]] = []
    current: list[tuple[float, float]] = []
    x = y = 0.0
    start_x = start_y = 0.0
    prev_c2: tuple[float, float] | None = None
    prev_q: tuple[float, float] | None = None
    command = ""

    def flush(closed: bool) -> None:
        nonlocal current
        # 单点且不闭合的子路径是噪声，丢掉；闭合子路径哪怕只有一点也不丢。
        # A single unclosed point is noise; keep every closed subpath.
        if len(current) > 1 or (current and closed):
            subpaths.append((current, closed))
        current = []

    while not reader.eof():
        if reader.at_command():
            command = reader.command()
            if command.upper() == "Z":
                flush(True)
                x, y = start_x, start_y
                current = []
                prev_c2 = prev_q = None
                # Z 不接受参数，不能隐式重复。/ Z takes no arguments and never repeats implicitly.
                command = ""
                continue
        elif not command:
            raise ValueError("path data does not start with a command")

        relative = command.islower()
        letter = command.upper()

        if letter == "M":
            mx, my = reader.number(), reader.number()
            if relative:
                mx, my = x + mx, y + my
            flush(False)
            x = start_x = mx
            y = start_y = my
            current = [(x, y)]
            # M 之后的坐标对按 L 处理。/ Coordinate pairs after M behave as L.
            command = "l" if relative else "L"
            continue

        if letter == "L":
            lx, ly = reader.number(), reader.number()
            if relative:
                lx, ly = x + lx, y + ly
            x, y = lx, ly
            current.append((x, y))
        elif letter == "H":
            hx = reader.number()
            x = x + hx if relative else hx
            current.append((x, y))
        elif letter == "V":
            vy = reader.number()
            y = y + vy if relative else vy
            current.append((x, y))
        elif letter == "C":
            c1x, c1y = reader.number(), reader.number()
            c2x, c2y = reader.number(), reader.number()
            ex, ey = reader.number(), reader.number()
            if relative:
                c1x, c1y = x + c1x, y + c1y
                c2x, c2y = x + c2x, y + c2y
                ex, ey = x + ex, y + ey
            current.extend(_flatten_cubic(x, y, c1x, c1y, c2x, c2y, ex, ey))
            prev_c2, prev_q = (c2x, c2y), None
            x, y = ex, ey
        elif letter == "S":
            c2x, c2y = reader.number(), reader.number()
            ex, ey = reader.number(), reader.number()
            if relative:
                c2x, c2y = x + c2x, y + c2y
                ex, ey = x + ex, y + ey
            c1x, c1y = (2 * x - prev_c2[0], 2 * y - prev_c2[1]) if prev_c2 else (x, y)
            current.extend(_flatten_cubic(x, y, c1x, c1y, c2x, c2y, ex, ey))
            prev_c2, prev_q = (c2x, c2y), None
            x, y = ex, ey
        elif letter == "Q":
            qx, qy = reader.number(), reader.number()
            ex, ey = reader.number(), reader.number()
            if relative:
                qx, qy = x + qx, y + qy
                ex, ey = x + ex, y + ey
            c1x, c1y = x + 2.0 / 3.0 * (qx - x), y + 2.0 / 3.0 * (qy - y)
            c2x, c2y = ex + 2.0 / 3.0 * (qx - ex), ey + 2.0 / 3.0 * (qy - ey)
            current.extend(_flatten_cubic(x, y, c1x, c1y, c2x, c2y, ex, ey))
            prev_q, prev_c2 = (qx, qy), None
            x, y = ex, ey
        elif letter == "T":
            ex, ey = reader.number(), reader.number()
            if relative:
                ex, ey = x + ex, y + ey
            qx, qy = (2 * x - prev_q[0], 2 * y - prev_q[1]) if prev_q else (x, y)
            c1x, c1y = x + 2.0 / 3.0 * (qx - x), y + 2.0 / 3.0 * (qy - y)
            c2x, c2y = ex + 2.0 / 3.0 * (qx - ex), ey + 2.0 / 3.0 * (qy - ey)
            current.extend(_flatten_cubic(x, y, c1x, c1y, c2x, c2y, ex, ey))
            prev_q, prev_c2 = (qx, qy), None
            x, y = ex, ey
        elif letter == "A":
            rx, ry = reader.number(), reader.number()
            rotation = reader.number()
            large, sweep = reader.flag(), reader.flag()
            ex, ey = reader.number(), reader.number()
            if relative:
                ex, ey = x + ex, y + ey
            for c1x, c1y, c2x, c2y, px, py in _arc_to_cubics(
                x, y, rx, ry, rotation, large, sweep, ex, ey
            ):
                current.extend(_flatten_cubic(x, y, c1x, c1y, c2x, c2y, px, py))
                x, y = px, py
            prev_c2 = prev_q = None
        else:
            raise ValueError(f"unsupported path command {command!r}")

    flush(False)
    return subpaths


def _rounded_rect_points(
    x: float, y: float, w: float, h: float, rx: float, ry: float
) -> list[tuple[float, float]]:
    """圆角矩形轮廓转点列（顺时针）。"""
    rx = min(rx, w / 2.0)
    ry = min(ry, h / 2.0)
    points: list[tuple[float, float]] = []
    corners = (
        (x + w - rx, y + ry, -math.pi / 2.0, 0.0),
        (x + w - rx, y + h - ry, 0.0, math.pi / 2.0),
        (x + rx, y + h - ry, math.pi / 2.0, math.pi),
        (x + rx, y + ry, math.pi, 1.5 * math.pi),
    )
    for cx, cy, a0, a1 in corners:
        for step in range(CURVE_STEPS + 1):
            angle = a0 + (a1 - a0) * step / CURVE_STEPS
            points.append((cx + rx * math.cos(angle), cy + ry * math.sin(angle)))
    return points


def _ellipse_points(cx: float, cy: float, rx: float, ry: float) -> list[tuple[float, float]]:
    """椭圆轮廓转点列。"""
    return [
        (cx + rx * math.cos(2 * math.pi * i / 96),
         cy + ry * math.sin(2 * math.pi * i / 96))
        for i in range(96)
    ]


def _attributes(text: str) -> dict[str, str]:
    # SVG 线段使用 x1/y1/x2/y2；数字是属性名的一部分。
    # SVG lines use x1/y1/x2/y2; digits belong to the attribute name.
    return dict(re.findall(r'([a-zA-Z_:][a-zA-Z0-9_.:-]*)="([^"]*)"', text))


def _number(attrs: dict[str, str], key: str, default: float = 0.0) -> float:
    try:
        return float(attrs[key])
    except (KeyError, ValueError):
        return default


def element_subpaths(tag: str, attrs: dict[str, str]) -> list[tuple[list[tuple[float, float]], bool]]:
    """把一个 SVG 元素统一成点列子路径。"""
    if tag == "path":
        return parse_path(attrs.get("d", ""))
    if tag == "circle":
        return [(_ellipse_points(
            _number(attrs, "cx"), _number(attrs, "cy"), _number(attrs, "r"), _number(attrs, "r")
        ), True)]
    if tag == "ellipse":
        return [(_ellipse_points(
            _number(attrs, "cx"), _number(attrs, "cy"),
            _number(attrs, "rx"), _number(attrs, "ry")
        ), True)]
    if tag == "line":
        return [([
            (_number(attrs, "x1"), _number(attrs, "y1")),
            (_number(attrs, "x2"), _number(attrs, "y2")),
        ], False)]
    if tag in ("polyline", "polygon"):
        raw = [float(v) for v in _NUMBER.findall(attrs.get("points", ""))]
        points = list(zip(raw[0::2], raw[1::2]))
        return [(points, tag == "polygon")]
    if tag == "rect":
        rx = _number(attrs, "rx", 0.0) or _number(attrs, "ry", 0.0)
        ry = _number(attrs, "ry", 0.0) or rx
        return [(_rounded_rect_points(
            _number(attrs, "x"), _number(attrs, "y"),
            _number(attrs, "width"), _number(attrs, "height"), rx, ry
        ), True)]
    raise ValueError(f"unsupported SVG element <{tag}>")


def parse_svg(text: str) -> tuple[float, bool, list[tuple[str, dict[str, str]]]]:
    """Read the root paint and drawable elements."""
    svg = text[text.index("<svg"):]
    root = _attributes(svg[:svg.index(">") + 1])
    stroke_width = float(root.get("stroke-width", "2"))
    solid = root.get("fill") == "currentColor" and root.get("stroke", "none") == "none"
    elements = [
        (match.group(1), _attributes(match.group(0)))
        for match in re.finditer(r"<(path|circle|ellipse|line|polyline|polygon|rect)\b[^>]*>", svg)
    ]
    if not elements:
        raise ValueError("no drawable elements")
    return stroke_width, solid, elements


# ---------------------------------------------------------------- 光栅化 / Rasterizing

def render_svg(source: Path, *, filled: bool = False, stroke: float | None = None) -> Image.Image:
    """Rasterize stroked icons and solid icons made of independent contours."""
    stroke_width, solid, elements = parse_svg(source.read_text(encoding="utf-8"))
    if stroke is not None:
        stroke_width = stroke
    solid = solid or filled

    side = MASK_SIZE * SUPERSAMPLE
    scale = side / VIEWBOX
    width = max(1, int(round(stroke_width * scale)))
    canvas = Image.new("L", (side, side), 0)
    draw = ImageDraw.Draw(canvas)
    radius = width / 2.0

    for tag, attrs in elements:
        for points, closed in element_subpaths(tag, attrs):
            if not points:
                continue
            device = [(px * scale, py * scale) for px, py in points]
            if solid:
                if len(device) >= 3:
                    draw.polygon(device, fill=255)
                continue
            if len(device) == 1 or (
                len(device) == 2
                and math.dist(device[0], device[1]) < radius
            ):
                # 「M12 20h.01」这类退化子路径是圆头点。/ A degenerate subpath is a round dot.
                cx, cy = device[0]
                draw.ellipse((cx - radius, cy - radius, cx + radius, cy + radius), fill=255)
                continue
            path = device + [device[0]] if closed else device
            draw.line(path, fill=255, width=width, joint="curve")
            if not closed:
                # 平头改圆头，和 Lucide 的 stroke-linecap="round" 一致。
                # Round caps, matching Lucide's stroke-linecap="round".
                for cx, cy in (device[0], device[-1]):
                    draw.ellipse((cx - radius, cy - radius, cx + radius, cy + radius), fill=255)

    return canvas.resize((MASK_SIZE, MASK_SIZE), Image.Resampling.LANCZOS)


def render_icon(name: str) -> Image.Image:
    source = icon_source(name)
    mask = render_svg(source)
    if name == "nav-home-selected":
        house = ImageChops.lighter(mask, render_svg(icon_source("house")))
        return ImageChops.subtract(house, render_svg(PICO_NAV_DIR / "home-door.svg"))
    if name == "nav-shelf-selected":
        return ImageChops.lighter(mask, render_svg(icon_source("nav-shelf-book")))
    if name in ("nav-files-outline", "nav-files-selected"):
        if name == "nav-files-selected":
            mask = ImageChops.lighter(mask, render_svg(source, filled=True))
        arrow = PICO_NAV_DIR / "files-arrow.svg"
        # 保留箭头周围一圈窄留白。/ Leave a narrow transparent gap around the arrow.
        return ImageChops.lighter(ImageChops.subtract(mask, render_svg(arrow, stroke=3.15)), render_svg(arrow))
    return mask


def pack_4bpp(image: Image.Image) -> list[int]:
    """8 位 alpha 量化为 4bpp：高四位是左像素，低四位是右像素。0=透明，15=实心。"""
    values = [max(0, min(15, round(v * 15 / 255))) for v in (image.get_flattened_data() if hasattr(image, 'get_flattened_data') else image.getdata())]
    return [(values[i] << 4) | values[i + 1] for i in range(0, len(values), 2)]


# ---------------------------------------------------------------- 输出 / Emitting

def deflate_masks(masks: dict[str, list[int]]) -> bytes:
    """整表拼接后按 zlib 最高级别压缩。/ Concatenate every mask and zlib-compress at level 9."""
    return zlib.compress(bytes(b for packed in masks.values() for b in packed), 9)


def emit_header(masks: dict[str, list[int]]) -> None:
    compressed = deflate_masks(masks)
    lines = [
        "/*",
        " * SPDX-FileCopyrightText: 2026 mindreset",
        " * SPDX-License-Identifier: Apache-2.0",
        " *",
        " * 中文：由 tools/gen_ui_icons.py 从 tools/icons 下的 SVG 生成，勿手改。",
        " * 4bpp alpha 掩模，每像素 0=透明、15=实心，左上角起逐行、两个像素一字节。",
        " *",
        " * English: Generated by tools/gen_ui_icons.py from the SVG sources vendored in",
        " * tools/icons; do not edit by hand. 4bpp alpha masks, 0 = transparent",
        " * and 15 = solid, row-major from the top-left, two pixels per byte.",
        " * 定义 KIIKO_UI_ICONS_DEFLATE 时整表以 zlib 压缩存放；否则保留原始掩模数组。",
        " * With KIIKO_UI_ICONS_DEFLATE the table is stored zlib-compressed; otherwise the raw masks remain.",
        " *",
        " * 冻结：图标来自 Lucide（ISC）与 AnimateIcons（MIT/ISC），署名见 THIRD_PARTY_NOTICES.md。",
        " * Frozen: icons come from Lucide (ISC) and AnimateIcons (MIT/ISC); see THIRD_PARTY_NOTICES.md.",
        " */",
        "#pragma once",
        "#include <stdint.h>",
        "",
        f"#define UI_ICON_MASK_SIZE {MASK_SIZE}",
        "#define UI_ICON_MASK_BYTES (UI_ICON_MASK_SIZE * UI_ICON_MASK_SIZE / 2)",
        "",
        "typedef enum {",
    ]
    for name in masks:
        source = icon_source(name).relative_to(ROOT / "tools/icons").with_suffix("")
        lines.append(f"    UI_ICON_{name.replace('-', '_').upper()},  // {source.as_posix()}")
    lines += [
        "    UI_ICON_COUNT,",
        "} ui_icon_t;",
        "",
        "/// 取一枚图标的掩模；返回 NULL 表示掩模不可用，调用方跳过绘制。",
        "/// Return one icon's mask; NULL means it is unavailable and the caller skips drawing.",
        "#if KIIKO_UI_ICONS_DEFLATE",
        "// 整表按 zlib 压缩存放，首次取用时由 main/ui/ui_icons.c 解压到 PSRAM。",
        "// The whole table is stored zlib-compressed; main/ui/ui_icons.c inflates it into PSRAM on first use.",
        f"#define UI_ICON_DEFLATE_BYTES {len(compressed)}",
        "static const uint8_t ui_icon_deflate[UI_ICON_DEFLATE_BYTES] = {",
    ]
    for start in range(0, len(compressed), 20):
        row = ", ".join(f"0x{byte:02x}" for byte in compressed[start:start + 20])
        lines.append(f"    {row},")
    lines += [
        "};",
        "const uint8_t *ui_icon_mask(ui_icon_t icon);",
        "#else",
        "static const uint8_t ui_icon_masks[UI_ICON_COUNT][UI_ICON_MASK_BYTES] = {",
    ]
    for name, packed in masks.items():
        lines.append(f"    {{  // {name}")
        for start in range(0, len(packed), 20):
            row = ", ".join(f"0x{byte:02x}" for byte in packed[start:start + 20])
            lines.append(f"        {row},")
        lines.append("    },")
    lines += [
        "};",
        "static inline const uint8_t *ui_icon_mask(ui_icon_t icon) {",
        "    return icon >= 0 && icon < UI_ICON_COUNT ? ui_icon_masks[icon] : 0;",
        "}",
        "#endif",
    ]
    HEADER.write_text("\n".join(lines) + "\n", encoding="utf-8")


def emit_preview(masks: dict[str, list[int]]) -> None:
    """给人工验收用的对照图：真实尺寸 + 放大两档。"""
    PREVIEW.parent.mkdir(parents=True, exist_ok=True)
    columns = 5
    cell_w, cell_h = 200, 200
    rows = (len(masks) + columns - 1) // columns
    sheet = Image.new("RGB", (columns * cell_w, rows * cell_h), "white")
    for index, name in enumerate(masks):
        alpha = Image.new("L", (MASK_SIZE, MASK_SIZE))
        alpha.putdata([v * 17 for v in _unpack(masks[name], MASK_SIZE * MASK_SIZE)])
        ink = Image.new("RGB", (MASK_SIZE, MASK_SIZE), "white")
        ink.paste((30, 30, 30), (0, 0), alpha)
        big = ink.resize((112, 112), Image.Resampling.LANCZOS)
        small = ink.resize((40, 40), Image.Resampling.LANCZOS)
        col, row = index % columns, index // columns
        sheet.paste(big, (col * cell_w + 18, row * cell_h + 16))
        sheet.paste(small, (col * cell_w + 142, row * cell_h + 60))
    sheet.save(PREVIEW)


def _unpack(packed: list[int], count: int) -> list[int]:
    values = []
    for byte in packed:
        values.extend((byte >> 4, byte & 0x0F))
    return values[:count]


def main() -> None:
    global HEADER, PREVIEW, ICONS
    parser = argparse.ArgumentParser(description='Generate board artwork without replacing the shared selector header')
    parser.add_argument('--board', choices=('pico', 'metalio47', 'all'), default=DEFAULT_BOARD)
    args = parser.parse_args()
    for board in (('pico', 'metalio47') if args.board == 'all' else (args.board,)):
        ICONS = icons_for_board(board)
        HEADER = ROOT / 'boards' / board / 'src/main/assets/ui_icons.h'
        PREVIEW = ROOT / f'docs/local/ui-icons-{board}-preview.png'
        missing = [n for n in ICONS if not icon_source(n).exists()]
        if missing:
            raise SystemExit('missing vendored sources: ' + ', '.join(missing))
        masks = {name: pack_4bpp(render_icon(name)) for name in ICONS}
        emit_header(masks)
        emit_preview(masks)
        print(f"{HEADER.relative_to(ROOT)}: {len(masks)} icons, "
              f"{len(masks) * len(next(iter(masks.values())))} bytes of mask data")
        print(PREVIEW.relative_to(ROOT))


if __name__ == "__main__":
    main()
