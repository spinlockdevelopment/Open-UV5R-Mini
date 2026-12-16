#!/usr/bin/env python3
"""PAGER's alert on the PC: tests/pager_alert_host.c with the real pager.c and UI code; screens as PNGs (4x) in
build/ui/pager/.

  python tests/pager_alert_host.py
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, 'src')
OUT = os.path.join(ROOT, 'build', 'ui', 'pager')
sys.path.insert(0, os.path.join(ROOT, 'tests'))
from ui_preview import ppm_to_png  # noqa: E402


def main():
    os.makedirs(OUT, exist_ok=True)
    for fn in os.listdir(OUT):
        os.remove(os.path.join(OUT, fn))
    exe = os.path.join(ROOT, 'build', 'ui', 'pager_alert_host.exe')
    subprocess.run(['gcc', '-std=c11', '-O1', '-Wall', '-Wextra', '-Werror', '-Wno-attributes', '-DAPP_PAGER_ENABLE=1',
                    '-I', os.path.join(ROOT, 'tests', 'stubs'), '-I', SRC,
                    os.path.join(ROOT, 'tests', 'pager_alert_host.c'),
                    os.path.join(SRC, 'ui', 'helper.c'), os.path.join(SRC, 'ui', 'font.c'),
                    os.path.join(SRC, 'ui', 'status.c'), os.path.join(SRC, 'ui', 'icons.c'), '-o', exe], check=True)
    r = subprocess.run([exe, OUT])
    for fn in sorted(os.listdir(OUT)):
        if fn.endswith('.ppm'):
            ppm_to_png(os.path.join(OUT, fn), os.path.join(OUT, fn[:-4] + '.png'))
            os.remove(os.path.join(OUT, fn))
    print('screens in %s' % os.path.relpath(OUT, ROOT))
    return r.returncode


if __name__ == '__main__':
    sys.exit(main())
