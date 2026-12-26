# SPDX-License-Identifier: GPL-3.0-or-later
"""Writes Rootspace's picture, a terminal prompt, as launcher drawables and SVGs.
Shapes match app/src/dev/irulune/rootspace/BootAnimation.java. usage: python3 tools/gen_logo.py"""
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CHEVRON, CURSOR = "M32,40L48,54L32,68", "M54,68L76,68"


def paths(fmt, chevron, cursor):
    return fmt.format(CHEVRON, chevron) + "\n" + fmt.format(CURSOR, cursor)


def drawable(a, b):
    body = paths('    <path android:pathData="{0}" android:strokeColor="{1}" android:strokeWidth="7"\n'
                 '        android:strokeLineCap="round" android:strokeLineJoin="round" />', a, b)
    return ('<?xml version="1.0" encoding="utf-8"?>\n<!-- Written by tools/gen_logo.py. -->\n'
            '<vector xmlns:android="http://schemas.android.com/apk/res/android"\n'
            '    android:width="108dp" android:height="108dp"\n'
            '    android:viewportWidth="108" android:viewportHeight="108">\n' + body + '\n</vector>\n')


def svg(blink):
    body = paths('<path d="{0}" fill="none" stroke="{1}" stroke-width="7" stroke-linecap="round" '
                 'stroke-linejoin="round"/>', "#3DDC84", "#F5F5F7")
    if blink:
        head, tail = body.rsplit("/>", 1)
        body = head + '><animate attributeName="opacity" values="1;0" calcMode="discrete" dur="1s" ' \
            'repeatCount="indefinite"/></path>' + tail
    return ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 108 108" role="img" aria-label="Rootspace">\n'
            '<rect width="108" height="108" rx="24" fill="#111318"/>\n' + body + '\n</svg>\n')


for name, text in (("app/res/drawable/ic_launcher_foreground.xml", drawable("#3DDC84", "#F5F5F7")),
                   ("app/res/drawable/ic_launcher_monochrome.xml", drawable("#FFFFFF", "#FFFFFF")),
                   ("assets/rootspace-logo.svg", svg(False)), ("assets/rootspace-boot.svg", svg(True))):
    with open(os.path.join(ROOT, name), "w") as f:
        f.write(text)
