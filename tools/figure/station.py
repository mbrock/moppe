"""Bake the trailhead instrument and enamel panels with Pillow."""
from math import cos, sin, tau
from pathlib import Path
from random import Random

from PIL import Image, ImageDraw, ImageFont

root = Path(__file__).resolve().parents[2]
atlas = Image.new('RGB', (1024, 1024), '#101e26')
rng = Random(71)
ink, grid, sea = '#11212b', '#29505a', '#5fb5b8'
white, green, amber = '#e6eee1', '#82edbb', '#ffb749'


def label(x, y, text, size=12, color=white):
    font = ImageFont.truetype(root / 'fonts/Geomini-SemiBold.ttf', size)
    d.text((x, y), text, font=font, fill=color, anchor='lm')


def scope(x, y, r):
    for i in range(1, 5):
        a = i*r/4
        d.ellipse((x-a, y-a, x+a, y+a), outline=grid if i < 4 else sea)
    for i in range(36):
        c, s = cos(i*tau/36), sin(i*tau/36)
        a = 0 if i % 3 == 0 else r-4
        d.line((x+c*a, y+s*a, x+c*r, y+s*r), grid)
    for i in range(30):
        a = (i-60)*tau/360
        d.line((x, y, x+r*cos(a), y+r*sin(a)), (31, 65+i*3, 68+i*2), 2)
    d.line((x, y, x+r*.866, y-r*.5), green, 2)
    for i in range(6):
        a, b = rng.uniform(0, tau), rng.uniform(.28, .84)*r
        u, v = x+b*cos(a), y+b*sin(a)
        d.rectangle((u-2, v-2, u+2, v+2), amber)
        label(u+5, v-5, f'T{i+1}', 9, amber)


# The remaining screens are dark substrates for the live Slug display.
screen = Image.new('RGB', (512, 288), ink)
d = ImageDraw.Draw(screen)
d.rectangle((4, 4, 507, 30), grid)
label(14, 17, 'MOPPE    /    station.lua', 15)
for j, line in enumerate(('local station = require("station")', '',
                          'function update(time)', '    local tracks = station.scan()',
                          '    for id, track in pairs(tracks) do',
                          '        if track.active then',
                          '            display(id, track.position)', '        end',
                          '    end', 'end', '', 'return update')):
    label(17, 48+j*18, f'{j+1:02}', 12, sea)
    label(51, 48+j*18, line, 15, green if j % 3 else amber)
label(15, 269, '>  ready', 12, green)
atlas.paste(screen, (512, 0))

d = ImageDraw.Draw(atlas)
d.rectangle((0, 768, 1023, 919), '#15343b')
scope(85, 844, 61)
label(179, 844, 'RADARSTATION', 86)
label(876, 844, '03', 90, amber)
for i in range(5):
    x = 512+100*i
    d.rectangle((x, 924, x+99, 1023), '#e6debc')
    label(x+10, 974, f'0{i+1}', 61, ink)

# 18 by 6, 52 pixels per key. The near mesh samples individual legends;
# the distant key bed takes the whole plate in a single quad.
rows = [
    'Esc F1 F2 F3 F4 F5 F6 F7 F8 F9 F10 F11 F12 Prt Scr Brk Ins Del',
    '§ 1 2 3 4 5 6 7 8 9 0 + ´ ← Hom 7 8 9',
    'Tab Q W E R T Y U I O P Å ¨ Ret PgU 4 5 6',
    'Cap A S D F G H J K L Ö Ä * Ent PgD 1 2 3',
    'Shift < Z X C V B N M , . - Shift ↑ End 0 . +',
    'Ctrl Fn Alt Space _ _ _ _ _ _ Alt Ctrl ← ↓ → / * Ent',
]
for row, names in enumerate(rows):
    assert len(names.split()) == 18
    for col, name in enumerate(names.split()):
        if name == '_':
            continue
        x, y = 52*col, 320+52*row
        width = 52*(7 if name == 'Space' else 1)
        base = '#b2c1bc' if row == 0 or len(name) > 1 else '#e5e1cf'
        if (row, col) in ((0, 0), (3, 13), (5, 17)):
            base = amber
        d.rounded_rectangle((x+2, y+2, x+width-3, y+49), 6, base)
        if name in '←↑→↓':
            # Geomini has no arrow glyphs.
            dx, dy = [(-1, 0), (0, -1), (1, 0), (0, 1)]['←↑→↓'.index(name)]
            cx, cy = x+25, y+25
            d.line((cx-13*dx, cy-13*dy, cx+12*dx, cy+12*dy), ink, 3)
            d.line([(cx+9*dy, cy-9*dx), (cx+12*dx, cy+12*dy),
                    (cx-9*dy, cy+9*dx)], ink, 3)
        elif name != 'Space':
            label(x+8, y+24, name, 22 if len(name) == 1 else 12, ink)

d.rectangle((0, 640, 349, 759), '#faf0ce')
label(26, 651, 'RADARSTATION  03    /    LOGG', 18, ink)
for y in range(661, 759, 9):
    d.line((10, y, 338, y), '#819da2')
for x in (22, 89, 269):
    d.line((x, 661, x, 754), '#c18369', 2)

atlas.save(root / 'textures/station.tga', compression='tga_rle')
