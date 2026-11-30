#!/usr/bin/env python3
"""Draws Collector's installer art, in the layout of the other dmajorsound installers (Ahh 1.1.2):
  installer/mac_dmg/background.png and background@2x.png   the disk image window (640 x 420)
  installer/win/welcome-icon-100/200.bmp                     Collector icon on the welcome page (72 / 144)
  installer/win/small-100/200.bmp                            Collector icon top right of the following pages
  installer/win/wizard-100/200.bmp                           Collector icon in the middle of the last page
  installer/win/Collector.ico                                        the setup's own icon
The disk image uses Mulish, the font of the tools themselves. The Collector icon comes from resources/Collector_icon_1024.png
(drawn from resources/Collector_icon.svg). Usage: python3 tools/make_installer_art.py"""
import os
from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
FONTS = os.path.join(ROOT, "resources", "fonts")
ICON = Image.open(os.path.join(ROOT, "resources", "Collector_icon_1024.png")).convert("RGBA")
LOGO = Image.open(os.path.join(ROOT, "resources", "logo.png")).convert("RGBA")
BLUE, LINE, TEXT, GREY = (74, 144, 217), (228, 229, 232), (27, 28, 31), (118, 120, 129)
NAME, SUB = "Collector", "Every dmajorsound tool, always the newest"

def icon(px):
    return ICON.resize((px, px), Image.LANCZOS)

def dmg(s):                        # s = 1 or 2 (Retina)
    S = 4 * s                      # drawn 4x larger, then scaled down: smooth edges
    W, H = 640 * S, 420 * S
    im = Image.new("RGB", (W, H), "white"); d = ImageDraw.Draw(im)
    f = lambda w, px: ImageFont.truetype(os.path.join(FONTS, f"Mulish-{w}.ttf"), int(px * S))
    u = lambda v: int(round(v * S))
    # Collector icon, name, subtitle, rule
    ic = icon(u(30)); im.paste(ic, (u(24), u(19)), ic)
    tf, sf = f("Bold", 21), f("Regular", 13)
    d.text((u(64), u(34)), NAME, font=tf, fill=TEXT, anchor="lm")
    tw = d.textlength(NAME, font=tf)
    d.text((u(64) + tw + u(10), u(35.5)), SUB, font=sf, fill=GREY, anchor="lm")
    d.rectangle((u(24), u(62), u(616), u(62.5)), fill=LINE)
    # 1 over Collector -> Applications (an arrow between them), 2 over Blocked?, a line before it
    nf = f("Bold", 12)
    for cx, n in ((240, "1"), (530, "2")):
        d.ellipse((u(cx - 11.25), u(89 - 11.25), u(cx + 11.25), u(89 + 11.25)), fill=BLUE)
        d.text((u(cx), u(89.5)), n, font=nf, fill="white", anchor="mm")
    ay = 160                                      # the drag arrow, between the icons at x 150 and 330
    d.line((u(200), u(ay), u(278), u(ay)), fill=BLUE, width=u(2))
    d.polygon([(u(282), u(ay)), (u(272), u(ay - 6)), (u(272), u(ay + 6))], fill=BLUE)
    d.rectangle((u(430), u(90), u(430.5), u(220)), fill=LINE)
    # the steps
    stf, snf = f("Regular", 13), f("Bold", 10.5)
    steps = [(262, "1", ["Drag Collector into Applications."]),
             (284, "2", ["Open Collector from Applications. macOS says it can’t be opened? Click Done, then",
                         "double-click Blocked? Open Privacy & Security, scroll down, click Open Anyway."]),
             (328, "3", ["Open Collector again and choose Open. From now on, it looks after your tools."])]
    for y, n, lines in steps:
        d.ellipse((u(33 - 9.25), u(y - 9.25), u(33 + 9.25), u(y + 9.25)), fill=BLUE)
        d.text((u(33), u(y + 0.4)), n, font=snf, fill="white", anchor="mm")
        for i, t in enumerate(lines):
            d.text((u(52), u(y + i * 20)), t, font=stf, fill=TEXT, anchor="lm")
    d.text((u(24), u(394)), "Collector is free and not signed by Apple, so macOS asks once. Collector needs an internet connection.",
           font=f("Regular", 10.5), fill=GREY, anchor="lm")
    im = im.resize((640 * s, 420 * s), Image.LANCZOS)
    # the dmajorsound logo top right: 36 high, right edge at 616, top at 16 (doubled on Retina)
    lh = 36 * s; lw = round(LOGO.width * lh / LOGO.height)
    logo = LOGO.resize((lw, lh), Image.LANCZOS)
    im.paste(logo, (616 * s - lw, 16 * s), logo)
    return im

def on_white(size, ipx, pos):
    im = Image.new("RGB", size, "white"); ic = icon(ipx)
    im.paste(ic, pos, ic); return im

out = os.path.join(ROOT, "installer", "mac_dmg")
os.makedirs(out, exist_ok=True)
dmg(1).save(os.path.join(out, "background.png"), optimize=True)
dmg(2).save(os.path.join(out, "background@2x.png"), optimize=True)
w = os.path.join(ROOT, "installer", "win")
os.makedirs(w, exist_ok=True)
for s in (1, 2):
    on_white((72 * s, 72 * s), 72 * s, (0, 0)).save(os.path.join(w, f"welcome-icon-{100 * s}.bmp"))
    on_white((55 * s, 58 * s), 46 * s, (round(4.5 * s), 6 * s)).save(os.path.join(w, f"small-{100 * s}.bmp"))
    on_white((164 * s, 314 * s), 84 * s, (40 * s, 115 * s)).save(os.path.join(w, f"wizard-{100 * s}.bmp"))
icon(256).save(os.path.join(w, "Collector.ico"), sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])
print("written")
