# SPDX-License-Identifier: GPL-2.0-or-later
"""Controller pictures for the launcher (and later the in-game OWL menu): our own vector art.

Each pad is drawn here in millimetres from the real controller's front-face proportions (body
outline, where every button sits, its size), so the files are small and every button is its own
group: <g id="btn-<SDL button name>" class="btn" data-label="...">, the name the pad map uses
(launcher BUTTONS/PAD_BUTTONS, runtime_pad.c), so the launcher highlights a binding's button by
name. No logos, no vendor art, no trademarked marks: plain shapes, letters and the four
geometric face symbols the game's own prompts show.

    python scripts/pad_art.py            writes launcher/web/img/pads/<pad>.svg
    python scripts/pad_art.py --check    fails when a written file differs from what it draws

The palette suits the dark launcher themes; the page recolours a highlighted button (.hl)."""
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / 'launcher' / 'web' / 'img' / 'pads'
PADS = ('ds4', 'dualsense', 'xbox', 'steam', 'switch2pro', 'generic')

STYLE = ('.body{fill:#222b33;stroke:#4a5763;stroke-width:.7}'
         '.panel{fill:#171d23}'
         '.well{fill:#141a1f;stroke:#333e48;stroke-width:.5}'
         '.cap{fill:#2f3a44;stroke:#61707d;stroke-width:.55}'
         '.sh{fill:#28323b;stroke:#55636f;stroke-width:.6}'
         '.rear{fill:#1b2228;stroke:#61707d;stroke-width:.55;stroke-dasharray:1.4 .9}'
         '.tp{fill:#283039;stroke:#5a6874;stroke-width:.55}'
         '.sym{fill:none;stroke:#c9d3dc;stroke-width:.75;stroke-linecap:round;stroke-linejoin:round}'
         '.lbl{fill:#c9d3dc;font:700 3.6px "Segoe UI",Arial,sans-serif;text-anchor:middle}'
         '.sm{font-size:2.5px;fill:#8d9ba6}'
         '.mute{fill:#3a4650}'
         '.dot{fill:#0f1418}'
         '.strip{fill:none;stroke:#3d6f93;stroke-width:.9;stroke-linecap:round}')


def n(v):
    """A coordinate, at most one decimal."""
    s = f'{v:.1f}'.rstrip('0').rstrip('.')
    return '0' if s == '-0' else s


def pts(*p):
    return ' '.join(f'{n(x)},{n(y)}' for x, y in p)


def mirrored_body(start, segments):
    """A symmetric outline: the right half from the top centre (start) to the bottom centre as
    cubic segments ((c1, c2, end) or a single end point for a line), then the same mirrored."""
    d = [f'M{pts(start)}']
    for seg in segments:
        d.append(f'L{pts(seg)}' if isinstance(seg[0], (int, float)) else f'C{pts(*seg)}')
    # Back up the left side: each segment reversed and mirrored.
    ends = [start] + [s if isinstance(s[0], (int, float)) else s[2] for s in segments]
    for i in range(len(segments) - 1, -1, -1):
        seg, before = segments[i], ends[i]
        m = lambda p: (-p[0], p[1])  # noqa: E731
        if isinstance(seg[0], (int, float)):
            d.append(f'L{pts(m(before))}')
        else:
            d.append(f'C{pts(m(seg[1]), m(seg[0]), m(before))}')
    return ''.join(d) + 'Z'


def rrect(x, y, w, h, r, cls, extra=''):
    """A rounded rectangle centred at (x, y)."""
    return (f'<rect class="{cls}" x="{n(x - w / 2)}" y="{n(y - h / 2)}" width="{n(w)}" height="{n(h)}"'
            f' rx="{n(r)}"{extra}/>')


def circle(x, y, r, cls):
    return f'<circle class="{cls}" cx="{n(x)}" cy="{n(y)}" r="{n(r)}"/>'


def text(x, y, s, cls='lbl'):
    s = s.replace('&', '&amp;').replace('<', '&lt;')
    return f'<text class="{cls}" x="{n(x)}" y="{n(y)}">{s}</text>'


def btn(name, label, *parts):
    return f'<g id="btn-{name}" class="btn" data-label="{label}">' + ''.join(parts) + '</g>'


def ps_symbol(kind, x, y, s):
    """The four geometric PlayStation face symbols (outline strokes), size s."""
    if kind == 'triangle':
        return f'<path class="sym" d="M{pts((x, y - s * .55), (x + s * .55, y + s * .4), (x - s * .55, y + s * .4))}Z"/>'
    if kind == 'circle':
        return f'<circle class="sym" cx="{n(x)}" cy="{n(y)}" r="{n(s * .5)}"/>'
    if kind == 'cross':
        a = s * .45
        return f'<path class="sym" d="M{pts((x - a, y - a))}L{pts((x + a, y + a))}M{pts((x + a, y - a))}L{pts((x - a, y + a))}"/>'
    a = s * .42
    return f'<rect class="sym" x="{n(x - a)}" y="{n(y - a)}" width="{n(2 * a)}" height="{n(2 * a)}"/>'


def colour_sym(svg, colour):
    return svg.replace('class="sym"', f'class="sym" style="stroke:{colour}"')


def faces(cx, cy, off, r, labels, kind='letters', colours=None):
    """Four face buttons around (cx, cy): labels for north, east, south, west."""
    out = []
    for name, (dx, dy), label in zip(('north', 'east', 'south', 'west'), ((0, -1), (1, 0), (0, 1), (-1, 0)), labels):
        x, y = cx + dx * off, cy + dy * off
        if kind == 'ps':
            sym = ps_symbol(label, x, y, r * 1.05)
            if colours:
                sym = colour_sym(sym, colours[label])
            shown = {'triangle': 'Triangle', 'circle': 'Circle', 'cross': 'Cross', 'square': 'Square'}[label]
        else:
            style = f' style="fill:{colours[label]}"' if colours else ''
            sym = f'<text class="lbl"{style} x="{n(x)}" y="{n(y + r * .42)}" font-size="{n(r * 1.15)}">{label}</text>'
            shown = label
        out.append(btn(name, shown, circle(x, y, r, 'cap'), sym))
    return ''.join(out)


def dpad_ps(cx, cy):
    """PlayStation d-pad: four separate arrow keys pointing at the centre, in a round well."""
    arm = ('M-3.5,-12.6L3.5,-12.6Q4.3,-12.6 4.3,-11.8L4.3,-6.2L0,-2.6L-4.3,-6.2L-4.3,-11.8'
           'Q-4.3,-12.6 -3.5,-12.6Z')
    out = [circle(cx, cy, 14.2, 'well')]
    for name, label, angle in (('dpup', 'Up', 0), ('dpright', 'Right', 90), ('dpdown', 'Down', 180), ('dpleft', 'Left', 270)):
        out.append(btn(name, label, f'<path class="cap" d="{arm}" transform="translate({n(cx)} {n(cy)}) rotate({angle})"/>'))
    return ''.join(out)


def dpad_cross(cx, cy, span, arm, well=None):
    """A one-piece cross d-pad; each arm is its own button (half the cross)."""
    out = [circle(cx, cy, well, 'well')] if well else []
    h, a = span / 2, arm / 2
    base = (f'M{n(-a)},{n(-h + 1)}Q{n(-a)},{n(-h)} {n(-a + 1)},{n(-h)}L{n(a - 1)},{n(-h)}Q{n(a)},{n(-h)} {n(a)},{n(-h + 1)}'
            f'L{n(a)},{n(-a)}L0,0L{n(-a)},{n(-a)}Z')
    for name, label, angle in (('dpup', 'Up', 0), ('dpright', 'Right', 90), ('dpdown', 'Down', 180), ('dpleft', 'Left', 270)):
        tri = f'<path class="sym" d="M0,{n(-h + 2.2)}l-1.3,2l2.6,0z" transform="translate({n(cx)} {n(cy)}) rotate({angle})"/>'
        out.append(btn(name, label, f'<path class="cap" d="{base}" transform="translate({n(cx)} {n(cy)}) rotate({angle})"/>',
                       tri.replace('class="sym"', 'class="sym" style="fill:#8d9ba6;stroke:none"')))
    out.append(circle(cx, cy, a * .55, 'well'))
    return ''.join(out)


def stick(name, label, x, y, well, cap):
    return circle(x, y, well, 'well') + btn(name, label, circle(x, y, cap, 'cap'),
                                           f'<circle class="sym" style="stroke:#4c5a66" cx="{n(x)}" cy="{n(y)}" r="{n(cap * .72)}"/>',
                                           text(x, y + 1.2, label, 'lbl sm'))


def shoulders(x0, x1, y_bumper, label_b, label_t, mirror_labels, t_inset=3, t_h=9, b_h=6, b_r=2.8):
    """Triggers (behind) and bumpers above the top edge, x0..x1 on the right side (mirrored)."""
    out = []
    for side, sign in (('left', -1), ('right', 1)):
        bl = mirror_labels[0] if side == 'left' else mirror_labels[1]
        tl = mirror_labels[2] if side == 'left' else mirror_labels[3]
        cx = sign * (x0 + x1) / 2
        tw, bw = x1 - x0 - 2 * t_inset, x1 - x0
        ty = y_bumper - b_h / 2 - t_h / 2 + 1.6
        trig = (f'<path class="sh" d="M{n(cx - tw / 2)},{n(ty + t_h / 2)}L{n(cx - tw / 2)},{n(ty - t_h / 2 + 3.6)}'
                f'Q{n(cx - tw / 2)},{n(ty - t_h / 2)} {n(cx - tw / 2 + 3.6)},{n(ty - t_h / 2)}L{n(cx + tw / 2 - 3.6)},{n(ty - t_h / 2)}'
                f'Q{n(cx + tw / 2)},{n(ty - t_h / 2)} {n(cx + tw / 2)},{n(ty - t_h / 2 + 3.6)}L{n(cx + tw / 2)},{n(ty + t_h / 2)}Z"/>')
        out.append(btn(f'{side}trigger', tl, trig, text(cx, ty - t_h / 2 + 3.9, tl, 'lbl sm')))
        out.append(btn(f'{side}shoulder', bl, rrect(cx, y_bumper, bw, b_h, b_r, 'sh'), text(cx, y_bumper + 1, bl, 'lbl sm')))
    return ''.join(out)


def small(name, label, x, y, w, h, r, caption=None, cap_dy=-4.2, cls='cap', inner=''):
    parts = [rrect(x, y, w, h, r, cls), inner]
    if caption:
        parts.append(text(x, y + cap_dy, caption, 'lbl sm'))
    return btn(name, label, *parts)


def svg(name, title, view, *body):
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="{view}" data-pad="{name}" role="img">'
            f'<title>{title}</title><style>{STYLE}</style>' + ''.join(body) + '</svg>\n')


# --- the pads (millimetres; x from the centre, y down from the top edge of the face) ---

def ds4():
    body = mirrored_body((0, 1.2), [
        (40, 0.6), ((52, 0.2), (62, -0.6), (69.5, 3.6)), ((76.5, 7.6), (79, 15), (79, 25)),
        ((79, 40), (80.5, 60), (77.5, 79)), ((76, 90.5), (68.5, 96.5), (61, 94.5)),
        ((54, 92.5), (49, 84.5), (44.5, 75)), ((38.5, 65), (31, 62), (20, 62.5)),
        ((10, 63), (5, 64), (0, 64))])
    colours = {'triangle': '#4fbf9a', 'circle': '#e06a6a', 'cross': '#7fa8e6', 'square': '#d98cc4'}
    return svg('ds4', 'DualShock 4', '-100 -24 200 130',
               shoulders(42, 70, -1.2, 'L1', 'L2', ('L1', 'R1', 'L2', 'R2')),
               f'<path class="body" d="{body}"/>',
               btn('touchpad', 'Touchpad', rrect(0, 14.5, 52, 26, 4, 'tp'), text(0, 16, 'TOUCHPAD', 'lbl sm')),
               small('back', 'Share', -32.5, 7, 3, 7.2, 1.5, 'SHARE', 7.8),
               small('start', 'Options', 32.5, 7, 3, 7.2, 1.5, 'OPTIONS', 7.8),
               dpad_ps(-50, 24.5),
               faces(50, 24.5, 10.2, 5.3, ('triangle', 'circle', 'cross', 'square'), 'ps', colours),
               ''.join(circle(x, 32.5, .55, 'dot') for x in (-3, -1.5, 0, 1.5, 3)),
               stick('leftstick', 'L3', -21.5, 48, 12.2, 9.4), stick('rightstick', 'R3', 21.5, 48, 12.2, 9.4),
               btn('guide', 'PS', circle(0, 40, 4.4, 'cap'), text(0, 41.1, 'PS', 'lbl sm')))


def dualsense():
    body = mirrored_body((0, 0), [
        (30, 0), ((46, -0.2), (60, -1.2), (68.5, 3)), ((76.5, 7), (80.5, 15.5), (80.5, 27)),
        ((80.5, 43), (84.5, 62), (82.5, 80)), ((80.5, 94), (70.5, 100.5), (61, 97.5)),
        ((52, 94.5), (47, 85.5), (42, 75.5)), ((37, 66.5), (28.5, 64), (18, 64)), ((8, 64), (4, 65), (0, 65))])
    panel = mirrored_body((0, 26), [
        ((20, 26), (30, 10), (40, 9)), ((56, 7), (70, 9), (72, 22)), ((74, 34), (70, 44), (60, 48)),
        ((52, 52), (44, 64), (36, 64)), ((26, 64), (8, 64.5), (0, 64.5))])
    pad = ('M-31,0L31,0L30,22Q29.5,27.5 24,28.5Q12,30 0,30Q-12,30 -24,28.5Q-29.5,27.5 -30,22Z')
    colours = None
    return svg('dualsense', 'DualSense', '-100 -24 200 132',
               shoulders(41, 71, -1.8, 'L1', 'L2', ('L1', 'R1', 'L2', 'R2'), t_h=10),
               f'<path class="body" d="{body}"/>', f'<path class="panel" d="{panel}"/>',
               btn('touchpad', 'Touchpad', f'<path class="tp" d="{pad}"/>', text(0, 16, 'TOUCHPAD', 'lbl sm')),
               '<path class="strip" d="M-30.8,3L-30,21.5M30.8,3L30,21.5"/>',
               small('back', 'Create', -36, 6, 3, 6.6, 1.5, 'CREATE', 8.2),
               small('start', 'Options', 36, 6, 3, 6.6, 1.5, 'OPTIONS', 8.2),
               dpad_ps(-51, 27),
               faces(51, 27, 10.2, 5.3, ('triangle', 'circle', 'cross', 'square'), 'ps', colours),
               stick('leftstick', 'L3', -23, 51.5, 12.4, 9.5), stick('rightstick', 'R3', 23, 51.5, 12.4, 9.5),
               btn('guide', 'PS', rrect(0, 45.5, 8.4, 6, 3, 'cap'), text(0, 46.6, 'PS', 'lbl sm')),
               small('misc1', 'Mute', 0, 54, 7, 2.6, 1.3, 'MIC', 5.2, 'cap mute'))


def xbox():
    body = mirrored_body((0, 3.2), [
        ((8, 3.2), (14, 1.2), (22, 0.6)), (42, 0.6), ((56, -0.4), (66, 3.2), (71, 10)),
        ((75, 16), (77.5, 24), (77.5, 32)), ((77.5, 46), (80.5, 64), (77, 80.5)),
        ((75, 92), (64.5, 97.5), (56, 92.5)), ((49, 88.5), (45, 80.5), (40.5, 72.5)),
        ((36, 66.5), (28, 64.5), (16, 65.5)), ((8, 66.5), (4, 67), (0, 67))])
    colours = {'A': '#7cc46a', 'B': '#e06a62', 'X': '#6ea4e6', 'Y': '#e8c25a'}
    return svg('xbox', 'Xbox Series controller', '-100 -24 200 130',
               shoulders(28, 68, -1.4, 'LB', 'LT', ('LB', 'RB', 'LT', 'RT'), t_inset=6, t_h=10, b_r=3),
               f'<path class="body" d="{body}"/>',
               stick('leftstick', 'LS', -41, 25.5, 12.3, 9.5),
               dpad_cross(-21, 50.5, 18.5, 6.6, well=11.4),
               stick('rightstick', 'RS', 21, 50.5, 12.3, 9.5),
               faces(41, 25.5, 9.4, 5, ('Y', 'B', 'A', 'X'), 'letters', colours),
               btn('guide', 'Guide', circle(0, 11.5, 6.2, 'cap'), circle(0, 11.5, 4.2, 'well')),
               btn('back', 'View', circle(-11.5, 27, 3, 'cap'), text(-11.5, 22.3, 'VIEW', 'lbl sm')),
               btn('start', 'Menu', circle(11.5, 27, 3, 'cap'), text(11.5, 22.3, 'MENU', 'lbl sm')),
               small('misc1', 'Share', 0, 33, 5.6, 3.6, 1.6, 'SHARE', 5.4))


def switch2pro():
    body = mirrored_body((0, 2), [
        (44, 1.2), ((56, 0.2), (66, 2.4), (71, 8.4)), ((76, 14.4), (78.5, 24), (78.5, 32.5)),
        ((78.5, 48), (81.5, 66), (78.5, 82)), ((76.5, 94), (65.5, 98.5), (57, 93.5)),
        ((50, 89.5), (46, 80.5), (41, 71.5)), ((37, 65), (28, 63.5), (16, 64.2)), ((8, 64.6), (4, 65), (0, 65))])
    return svg('switch2pro', 'Switch 2 Pro Controller', '-100 -24 200 140',
               shoulders(30, 69, -1.4, 'L', 'ZL', ('L', 'R', 'ZL', 'ZR'), t_inset=5, t_h=10, b_r=3),
               f'<path class="body" d="{body}"/>',
               stick('leftstick', 'LS', -42, 26, 12, 9.3),
               dpad_cross(-21, 50.5, 18, 6.2, well=11),
               stick('rightstick', 'RS', 21, 50.5, 12, 9.3),
               faces(42, 26, 9.3, 4.8, ('X', 'A', 'B', 'Y'), 'letters'),
               btn('back', 'Minus', circle(-15.5, 11.5, 2.7, 'cap'), '<path class="sym" d="M-16.9,11.5L-14.1,11.5"/>'),
               btn('start', 'Plus', circle(15.5, 11.5, 2.7, 'cap'), '<path class="sym" d="M14.1,11.5L16.9,11.5M15.5,10.1L15.5,12.9"/>'),
               small('misc1', 'Capture', -9.5, 22, 4.6, 4.6, 1, None, 0, 'cap', circle(-9.5, 22, 1.3, 'well')),
               btn('guide', 'Home', circle(9.5, 22, 3.1, 'cap'), '<path class="sym" d="M8.1,22.6L9.5,21.2L10.9,22.6M8.6,22.1L8.6,23.4L10.4,23.4L10.4,22.1"/>'),
               btn('misc2', 'C', circle(0, 30.5, 2.6, 'cap'), text(0, 31.6, 'C', 'lbl sm')),
               small('left_paddle1', 'GL', -60, 104, 13, 6, 3, None, 0, 'rear', text(-60, 105.2, 'GL', 'lbl sm')),
               small('right_paddle1', 'GR', 60, 104, 13, 6, 3, None, 0, 'rear', text(60, 105.2, 'GR', 'lbl sm')),
               text(0, 105.3, 'BACK BUTTONS', 'lbl sm'))


def steam():
    body = mirrored_body((0, 3), [
        (50, 2), ((64, 1), (76, 3), (82, 10)), ((87, 16), (88.5, 26), (88.5, 34)),
        ((88.5, 50), (90.5, 68), (86.5, 82)), ((83.5, 93), (72.5, 96.5), (65, 90.5)),
        ((59, 85.5), (56, 77.5), (52, 70.5)), ((48, 64), (36, 62.5), (22, 62.5)), ((10, 62.5), (4, 63), (0, 63))])
    return svg('steam', 'Steam Controller (2026)', '-104 -24 208 140',
               shoulders(54, 84, -0.8, 'L1', 'L2', ('L1', 'R1', 'L2', 'R2'), t_inset=3, t_h=9.5),
               f'<path class="body" d="{body}"/>',
               dpad_cross(-68, 23, 15.5, 5.4, well=9.6),
               stick('leftstick', 'L3', -43.5, 21, 10.8, 8.4), stick('rightstick', 'R3', 43.5, 21, 10.8, 8.4),
               faces(68, 23, 7.6, 4.2, ('Y', 'B', 'A', 'X'), 'letters'),
               rrect(-41, 46.5, 29, 28, 6.5, 'well'), rrect(41, 46.5, 29, 28, 6.5, 'well'),
               btn('left_trackpad', 'Left trackpad', rrect(-41, 46.5, 26.5, 25.5, 5.5, 'tp'), text(-41, 47.6, 'TRACKPAD', 'lbl sm')),
               btn('right_trackpad', 'Right trackpad', rrect(41, 46.5, 26.5, 25.5, 5.5, 'tp'), text(41, 47.6, 'TRACKPAD', 'lbl sm')),
               small('back', 'View', -20.5, 9.5, 5.4, 3.4, 1.7, 'VIEW', -3.2),
               small('start', 'Menu', 20.5, 9.5, 5.4, 3.4, 1.7, 'MENU', -3.2),
               small('guide', 'Steam', 0, 31, 10.5, 6.5, 2.4, None, 0, 'cap', text(0, 32.1, 'STEAM', 'lbl sm')),
               small('misc1', 'Quick access', 0, 42, 7, 3.4, 1.7, None, 0, 'cap',
                     ''.join(circle(x, 42, .5, 'dot') for x in (-1.6, 0, 1.6))),
               small('left_paddle1', 'L4', -72, 102, 12, 5.6, 2.8, None, 0, 'rear', text(-72, 103.2, 'L4', 'lbl sm')),
               small('left_paddle2', 'L5', -56, 107, 12, 5.6, 2.8, None, 0, 'rear', text(-56, 108.2, 'L5', 'lbl sm')),
               small('right_paddle1', 'R4', 72, 102, 12, 5.6, 2.8, None, 0, 'rear', text(72, 103.2, 'R4', 'lbl sm')),
               small('right_paddle2', 'R5', 56, 107, 12, 5.6, 2.8, None, 0, 'rear', text(56, 108.2, 'R5', 'lbl sm')),
               text(0, 105.3, 'GRIP BUTTONS', 'lbl sm'))


def generic():
    body = mirrored_body((0, 4), [
        ((10, 4), (18, 1.5), (30, 1.5)), (44, 1.5), ((58, 1.5), (68, 6), (72, 14)),
        ((76, 22), (78, 34), (77, 48)), ((76, 64), (76, 78), (70, 86)), ((64, 93), (54, 92), (49, 84)),
        ((45, 77), (40, 66), (28, 64)), ((16, 62), (6, 64), (0, 64))])
    return svg('generic', 'Controller', '-100 -24 200 126',
               shoulders(30, 66, -0.4, 'LB', 'LT', ('LB', 'RB', 'LT', 'RT'), t_inset=5, t_h=9.5),
               f'<path class="body" d="{body}"/>',
               dpad_cross(-46, 26, 18, 6.4, well=11),
               faces(46, 26, 9.4, 4.9, ('Y', 'B', 'A', 'X'), 'letters'),
               stick('leftstick', 'LS', -22, 47, 11.6, 9), stick('rightstick', 'RS', 22, 47, 11.6, 9),
               small('back', 'Back', -12, 22, 6.4, 3.2, 1.6, 'BACK', -3.2),
               small('start', 'Start', 12, 22, 6.4, 3.2, 1.6, 'START', -3.2),
               btn('guide', 'Guide', circle(0, 12, 4.4, 'cap')))


DRAW = {'ds4': ds4, 'dualsense': dualsense, 'xbox': xbox, 'steam': steam, 'switch2pro': switch2pro,
        'generic': generic}


def main(argv):
    check = '--check' in argv
    OUT.mkdir(parents=True, exist_ok=True)
    stale = []
    for name in PADS:
        data = DRAW[name]().encode('utf-8')
        path = OUT / f'{name}.svg'
        if check:
            if not path.is_file() or path.read_bytes() != data:
                stale.append(path.name)
        else:
            path.write_bytes(data)
            print(f'{path.name}: {len(data)} bytes')
    if stale:
        print('out of date: ' + ', '.join(stale))
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
