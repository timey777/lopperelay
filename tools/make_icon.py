#!/usr/bin/env python3
"""LoppeRelay 图标生成器：一份几何定义，吐出 SVG（Linux / 源文件）和各尺寸 PNG（安卓）。

用法：python tools/make_icon.py
产物：
  lopperelay-desktop/ui/icon.svg                     SVG 源素材（Linux 打包用）
  lopperelay-desktop/src/icon.ico                    Windows 程序图标（src/icon.rc 链进 exe）
  lopperelay-android/res/mipmap-*/ic_launcher.png    旧版图标（API < 26）
  lopperelay-android/res/mipmap-*/ic_launcher_fg.png 自适应图标前景（API >= 26）
  build/icon/lopperelay-512.png                      预览用

设计：品牌绿圆角块 + 白色双向箭头（⇄）—— "两台设备之间来回送东西"。
字形粗笔画、全圆角（杆是圆头、三角头三个角都倒圆），只用横向两笔，缩到 16px 仍然认得出。
"""

import io
import math
import os
import struct

from PIL import Image, ImageDraw

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# 主色：纯天蓝，整块平涂——不做上浅下深的渐变，也不加顶部白高光
SKY = (72, 168, 220)
WHITE = (255, 255, 255, 255)

SS = 8          # 超采样倍数：按 8 倍画再 LANCZOS 缩，边缘才干净
RADIUS = 0.260  # 圆角半径占边长比例（可爱风偏圆，比标准 0.225 再软一点）

# 字形几何（都按边长的比例写，改比例两端同时变）
# LEFT/RIGHT 是"墨迹边界"（含圆头端帽的外沿），不是杆的端点——
# 两支箭头共用同一对边界，上下才齐平。
GLYPH_SPAN = 0.90          # 字形占画布的比例：收小一点留白多，才像贴纸
GLYPH_LEFT, GLYPH_RIGHT = 0.133, 0.867
GLYPH_WEIGHT = 0.135      # 柄的粗细（竖直方向）
GLYPH_HEAD_LEN = 0.314    # 三角头沿箭头方向的长度（只影响胖瘦，不跟着高度变）
GLYPH_HEAD_H = 0.475      # 三角头的总高度（上下两个倒刺之间）
GLYPH_ROUND = 0.040       # 三角头三个角的圆角半径（可爱风：软，但倒刺还看得出来）
GLYPH_AXIS = 0.300        # 上半张里箭头的轴线：0.25 是半区正中，越大两支越靠中线

FOLD = 0.5  # 对折线落在画布水平中线上：画出来的那半正好占 50% 面积


def _hex(rgb):
    return "#%02x%02x%02x" % rgb


def solid_tile(size):
    """平涂底色：一个纯天蓝方块，没有渐变也没有顶部高光。"""
    return Image.new("RGBA", (size, size), SKY + (255,))


def rounded_mask(size, radius):
    mask = Image.new("L", (size, size), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, size - 1, size - 1], radius, fill=255)
    return mask


def _unit(dx, dy):
    d = math.hypot(dx, dy)
    return (0.0, 0.0) if d == 0 else (dx / d, dy / d)


def fillet_centers(pts, r):
    """凸多边形内缩 r：返回每个角上那段圆角的圆心。

    圆角 = 把每条边往里推 r，角上补一段半径 r 的圆弧；
    等价的画法是「圆心连线多边形 + 线宽 2r 的圆头描边」，
    判定和多边形本身共用一套数，导出 SVG 时也一样。
    """
    out = []
    n = len(pts)
    for i, v in enumerate(pts):
        ax = _unit(pts[i - 1][0] - v[0], pts[i - 1][1] - v[1])
        bx = _unit(pts[(i + 1) % n][0] - v[0], pts[(i + 1) % n][1] - v[1])
        half = math.acos(max(-1.0, min(1.0, ax[0] * bx[0] + ax[1] * bx[1]))) / 2
        bis = _unit(ax[0] + bx[0], ax[1] + bx[1])
        k = r / math.sin(half)  # 圆心沿角平分线往里走的距离
        out.append((v[0] + bis[0] * k, v[1] + bis[1] * k))
    return out


def head_vertices(x_tip, y, sign, head_len, head_h, round_r):
    """实心三角头的三个顶点：尖在 x_tip，两条斜边回到后方上下两个倒刺。

    倒圆角会把尖角往回收 r/sin(half) - r，所以原始尖点先往外多伸这么多，
    圆完之后墨迹正好落在 x_tip 上——不然尖头那头会比圆头那头短一截。
    """
    half = math.atan2(head_h / 2, head_len)  # 尖角的一半，随头的高宽比走
    apex_x = x_tip + sign * round_r * (1 / math.sin(half) - 1)
    base_x = apex_x - sign * head_len
    h = head_h / 2
    return [(apex_x, y), (base_x, y - h), (base_x, y + h)]


def draw_arrow(draw, x_tail, x_tip, y, weight, head_len, head_h, round_r, color):
    """一根横放的箭头：圆头杆 + 圆角三角头。

    x_tail 是端帽的**外沿**、x_tip 是三角尖，两端都按墨迹算，
    所以上、下两支箭头传同一对边界就是左右齐平的。
    """
    r = weight / 2
    sign = 1 if x_tip > x_tail else -1
    cap = x_tail + sign * r
    draw.line([(cap, y), (x_tip - sign * head_len * 0.55, y)], fill=color, width=round(weight))
    draw.ellipse([cap - r, y - r, cap + r, y + r], fill=color)

    centers = fillet_centers(head_vertices(x_tip, y, sign, head_len, head_h, round_r), round_r)
    draw.polygon(centers, fill=color)
    for i, c in enumerate(centers):
        draw.line([c, centers[(i + 1) % len(centers)]], fill=color, width=round(round_r * 2))
        draw.ellipse([c[0] - round_r, c[1] - round_r, c[0] + round_r, c[1] + round_r], fill=color)


def draw_glyph(canvas, span_ratio=1.0):
    """在 canvas 正中画 ⇄：只画上半张，下半张绕中线转 180° 折出来。

    上半张正好是画布的上 50%，箭头在自己的这半里垂直居中；
    下半张不是画出来的，所以上下永远严丝合缝，不会再有零点几像素的错位。
    """
    size = canvas.size[0]
    span = size * span_ratio
    ox = oy = (size - span) / 2
    half_h = int(size * FOLD)

    top = Image.new("RGBA", (size, half_h), (0, 0, 0, 0))
    draw = ImageDraw.Draw(top)

    weight = span * GLYPH_WEIGHT
    head_len = span * GLYPH_HEAD_LEN
    head_h = span * GLYPH_HEAD_H
    round_r = span * GLYPH_ROUND
    left = ox + span * GLYPH_LEFT
    right = ox + span * GLYPH_RIGHT
    y = oy + span * GLYPH_AXIS  # 上半张里的轴线

    draw_arrow(draw, left, right, y, weight, head_len, head_h, round_r, WHITE)

    canvas.alpha_composite(top, (0, 0))
    canvas.alpha_composite(top.transpose(Image.ROTATE_180), (0, size - half_h))
    return canvas


def render_icon(size):
    """完整图标：纯色圆角方块 + 白色字形。

    扁平：没有渐变、没有顶部高光、没有投影，只有两个色块。
    """
    px = size * SS
    base = solid_tile(px)
    base.putalpha(rounded_mask(px, round(px * RADIUS)))
    glyph = draw_glyph(Image.new("RGBA", (px, px), (0, 0, 0, 0)), GLYPH_SPAN)
    return Image.alpha_composite(base, glyph).resize((size, size), Image.LANCZOS)


def render_foreground(size):
    """自适应图标前景：只有字形、透明底。系统会套自己的形状遮罩。"""
    px = size * SS
    # 字形横向占 GLYPH_SPAN * 73% ≈ 66%，正好压着自适应图标的 66% 安全圆
    glyph = draw_glyph(Image.new("RGBA", (px, px), (0, 0, 0, 0)), GLYPH_SPAN)
    return glyph.resize((size, size), Image.LANCZOS)


def svg_source():
    """和 PNG 同一套几何，1080 画布。"""
    s = 1080.0
    span = s * GLYPH_SPAN
    ox = oy = (s - span) / 2
    weight = span * GLYPH_WEIGHT
    head_len = span * GLYPH_HEAD_LEN
    head_h = span * GLYPH_HEAD_H
    round_r = span * GLYPH_ROUND
    left, right = ox + span * GLYPH_LEFT, ox + span * GLYPH_RIGHT
    y = oy + span * GLYPH_AXIS  # 上半张里的轴线

    def arrow(tail, tip, y):
        sign = 1 if tip > tail else -1
        r = weight / 2
        # SVG 的 round cap 会往端点外再长半个线宽，所以杆要从 cap 起笔，
        # 墨迹左/右边界才正好落在 tail 上，和 PIL 那版一致。
        cap = tail + sign * r
        # 圆角三角头：内缩 r 的三角形 + 线宽 2r 的圆角描边，等价于原三角形倒圆角
        pts = " ".join(
            f"{cx:.1f},{cy:.1f}"
            for cx, cy in fillet_centers(
                head_vertices(tip, y, sign, head_len, head_h, round_r), round_r
            )
        )
        return (
            f'<line x1="{cap:.1f}" y1="{y:.1f}" x2="{tip - sign * head_len * 0.55:.1f}" y2="{y:.1f}" '
            f'stroke="#ffffff" stroke-width="{weight:.1f}" stroke-linecap="round"/>'
            f'<polygon points="{pts}" fill="#ffffff" stroke="#ffffff" '
            f'stroke-width="{round_r * 2:.1f}" stroke-linejoin="round"/>'
        )

    arrows = (
        f'<g>{arrow(left, right, y)}</g>'
        f'<g transform="rotate(180 {s / 2:.0f} {s / 2:.0f})">{arrow(left, right, y)}</g>'
    )

    return f"""<svg xmlns="http://www.w3.org/2000/svg" width="512" height="512" viewBox="0 0 {s:.0f} {s:.0f}">
  <title>LoppeRelay</title>
  <rect width="{s:.0f}" height="{s:.0f}" rx="{s * RADIUS:.1f}" ry="{s * RADIUS:.1f}" fill="{_hex(SKY)}"/>
  {arrows}
</svg>
"""


def write_ico(path, sizes):
    """写多尺寸 .ico（每个尺寸单独渲染，缩到 16px 时边缘才干净）。

    用 PNG 压缩条目（Vista 起支持），比 BMP 条目省一半体积；
    width/height 字段是 1 字节，256 要写 0——这是 ICO 格式的老约定。
    """
    images = []
    for s in sizes:
        buf = io.BytesIO()
        render_icon(s).save(buf, "PNG")
        images.append((s, buf.getvalue()))

    header = struct.pack("<HHH", 0, 1, len(images))
    offset = 6 + 16 * len(images)
    entries, payload = b"", b""
    for s, data in images:
        dim = 0 if s >= 256 else s
        entries += struct.pack("<BBBBHHII", dim, dim, 0, 0, 1, 32, len(data),
                               offset + len(payload))
        payload += data
    with open(path, "wb") as f:
        f.write(header + entries + payload)


def main():
    ui_dir = os.path.join(ROOT, "lopperelay-desktop", "ui")
    os.makedirs(ui_dir, exist_ok=True)
    with open(os.path.join(ui_dir, "icon.svg"), "w", encoding="utf-8") as f:
        f.write(svg_source())

    legacy = {"mdpi": 48, "hdpi": 72, "xhdpi": 96, "xxhdpi": 144, "xxxhdpi": 192}
    foreground = {"mdpi": 108, "hdpi": 162, "xhdpi": 216, "xxhdpi": 324, "xxxhdpi": 432}

    res = os.path.join(ROOT, "lopperelay-android", "res")
    for density, size in legacy.items():
        d = os.path.join(res, f"mipmap-{density}")
        os.makedirs(d, exist_ok=True)
        render_icon(size).save(os.path.join(d, "ic_launcher.png"))
        render_foreground(size * 108 // 48).save(os.path.join(d, "ic_launcher_fg.png"))

    # 自适应图标用到的两个 XML（前景/背景分层，API 26+ 才认）
    anydpi = os.path.join(res, "mipmap-anydpi-v26")
    os.makedirs(anydpi, exist_ok=True)
    with open(os.path.join(anydpi, "ic_launcher.xml"), "w", encoding="utf-8") as f:
        f.write(
            '<?xml version="1.0" encoding="utf-8"?>\n'
            '<adaptive-icon xmlns:android="http://schemas.android.com/apk/res/android">\n'
            '    <background android:drawable="@color/ic_launcher_bg" />\n'
            '    <foreground android:drawable="@mipmap/ic_launcher_fg" />\n'
            '</adaptive-icon>\n'
        )
    values = os.path.join(res, "values")
    os.makedirs(values, exist_ok=True)
    with open(os.path.join(values, "colors.xml"), "w", encoding="utf-8") as f:
        f.write(
            '<?xml version="1.0" encoding="utf-8"?>\n'
            '<resources>\n'
            f'    <color name="ic_launcher_bg">{_hex(SKY)}</color>\n'
            '</resources>\n'
        )

    preview_dir = os.path.join(ROOT, "build", "icon")
    os.makedirs(preview_dir, exist_ok=True)
    render_icon(512).save(os.path.join(preview_dir, "lopperelay-512.png"))

    # Windows 程序图标：桌面 / 资源管理器 / 任务栏看的都是它（由 src/icon.rc 链进 exe）
    ico_path = os.path.join(ROOT, "lopperelay-desktop", "src", "icon.ico")
    write_ico(ico_path, [16, 20, 24, 32, 40, 48, 64, 128, 256])
    print("icon.svg + android mipmaps + icon.ico written")


if __name__ == "__main__":
    main()
