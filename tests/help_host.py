#!/usr/bin/env python3
"""HELP on the PC: tools/mkhelp.py's self-test, then tests/help_host.c with the real help.c and UI code; every page
as a PNG (4x) in build/ui/help/, to look at before anything goes on a radio.

  python tests/help_host.py
  python tests/help_host.py --emergency <conf>   # with EMERGENCY_CONF's channels (PNGs then hold them: build/ is ignored)
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, 'src')
OUT = os.path.join(ROOT, 'build', 'ui', 'help')
sys.path.insert(0, os.path.join(ROOT, 'tests'))
from ui_preview import ppm_to_png  # noqa: E402


def main():
    if subprocess.run([sys.executable, os.path.join(ROOT, 'tools', 'mkhelp.py'), '--self-test'],
                      stdout=subprocess.DEVNULL).returncode:
        print('tools/mkhelp.py --self-test failed')
        return 1
    os.makedirs(OUT, exist_ok=True)
    for fn in os.listdir(OUT):
        os.remove(os.path.join(OUT, fn))
    gen = os.path.join(ROOT, 'build', 'ui', 'gen')
    os.makedirs(gen, exist_ok=True)
    subprocess.run([sys.executable, os.path.join(ROOT, 'tools', 'mkhelp.py'), os.path.join(ROOT, 'assets', 'help.txt'),
                    os.path.join(gen, 'help_text.h')]
                   + (['--emergency', sys.argv[sys.argv.index('--emergency') + 1]] if '--emergency' in sys.argv else []),
                   check=True)
    exe = os.path.join(ROOT, 'build', 'ui', 'help_host.exe')
    subprocess.run(['gcc', '-std=c11', '-O1', '-Wall', '-Wextra', '-Werror', '-Wno-attributes', '-DAPP_HELP_ENABLE=1',
                    '-I', gen, '-I', os.path.join(ROOT, 'tests', 'stubs'), '-I', SRC,
                    os.path.join(ROOT, 'tests', 'help_host.c'), os.path.join(SRC, 'app', 'help.c'),
                    os.path.join(SRC, 'ui', 'helper.c'), os.path.join(SRC, 'ui', 'font.c'),
                    os.path.join(SRC, 'ui', 'status.c'), os.path.join(SRC, 'ui', 'icons.c'), '-o', exe], check=True)
    r = subprocess.run([exe, OUT])
    for fn in sorted(os.listdir(OUT)):
        if fn.endswith('.ppm'):
            ppm_to_png(os.path.join(OUT, fn), os.path.join(OUT, fn[:-4] + '.png'))
            os.remove(os.path.join(OUT, fn))
    print('pages in %s' % os.path.relpath(OUT, ROOT))
    return r.returncode


if __name__ == '__main__':
    sys.exit(main())
