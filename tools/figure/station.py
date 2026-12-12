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


def trace(x, y, w, h, color):
    for i in range(0, w, 24):
        d.line((x+i, y, x+i, y+h), grid)
    for i in range(5):
        d.line((x, y+h*i/4, x+w, y+h*i/4), grid)
    phase = rng.random()*tau
    d.line([(x+i, y+h*(.5+.24*sin(i*.043+phase)+.14*sin(i*.12)
                       +rng.uniform(-.1, .1))) for i in range(w)], color)


def channels(x, y, w):
    for i, name in enumerate(('AZIMUT', 'HÖJD', 'AVSTÅND', 'SIGNAL')):
        v = y+32*i
        label(x, v, name, 11, sea)
        for j in range(w//6):
            d.rectangle((x+6*j, v+10, x+6*j+3, v+16),
                        grid if j*6 > w*(.85-.12*i) else green)


for i, title in enumerate(('PPI    /    SEKTOR  03', 'MOPPE    /    station.lua',
                           'SPEKTRUM    /    VHF', 'TELEMETRI    /    LÄNK')):
    screen = Image.new('RGB', (512, 288), ink)
    d = ImageDraw.Draw(screen)
    d.rectangle((4, 4, 507, 30), grid)
    label(14, 17, title, 15)
    label(421, 17, '●   ONLINE', 12, green)
    if i == 0:
        scope(140, 157, 112)
        channels(300, 52, 190)
        trace(300, 190, 190, 74, green)
    elif i == 1:
        for j, line in enumerate(('local station = require("station")', '',
                                  'function update(time)', '    local tracks = station.scan()',
                                  '    for id, track in pairs(tracks) do',
                                  '        if track.active then',
                                  '            display(id, track.position)', '        end',
                                  '    end', 'end', '', 'return update')):
            label(17, 48+j*18, f'{j+1:02}', 12, sea)
            label(51, 48+j*18, line, 15, green if j % 3 else amber)
        label(15, 269, '>  ready', 12, green)
        trace(353, 50, 143, 64, sea)
        channels(353, 143, 143)
    elif i == 2:
        trace(14, 48, 484, 91, amber)
        for j in range(160):
            h = rng.randrange(5, 36)+75*abs(sin(j*.09))**20
            d.line((16+3*j, 259, 16+3*j, 259-h), green if h > 40 else sea, 2)
        label(15, 273, '110 MHz                                     120 MHz                                     130 MHz')
    else:
        for j, col in enumerate((sea, green, amber)):
            label(16, 49+j*80, f'RX   0{j+1}', 13, col)
            trace(85, 42+j*80, 410, 66, col)
    atlas.paste(screen, (512*(i % 2), 288*(i//2)))

d = ImageDraw.Draw(atlas)
scope(512, 672, 87)
for i, name in enumerate(('VÄST', 'MITT', 'ÖST')):
    label(20, 608+i*59, f'0{i+1}   {name}', 15, sea)
    trace(110, 591+i*59, 268, 44, (sea, green, amber)[i])
label(655, 604, 'FLYGLÄGE    /    03', 22)
channels(655, 632, 345)
d.rectangle((0, 768, 1023, 919), '#15343b')
scope(85, 844, 61)
label(179, 844, 'RADARSTATION', 86)
label(876, 844, '03', 90, amber)
for i in range(5):
    x = 512+100*i
    d.rectangle((x, 924, x+99, 1023), '#e6debc')
    label(x+10, 974, f'0{i+1}', 61, ink)

for row in range(5):
    for col in range(18):
        x, y = 6+28*col, 925+19*row
        if row == 4 and 4 <= col <= 9:
            continue
        width = 191 if row == 4 and col == 3 else 23
        color = amber if (row, col) in ((0, 0), (2, 14)) else '#a7afac'
        d.rectangle((x, y, x+width, y+15), color)
        d.line((x, y, x+width, y), white)
        d.line((x+5, y+5, x+9, y+5), ink)

atlas.save(root / 'textures/station.tga', compression='tga_rle')
