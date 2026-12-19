#!/usr/bin/env python3
"""FM RADIO's and WEATHER's keys on the PC: tests/fm_keys_host.c with the real fmradio.c, weather.c and UI code.

  python tests/fm_keys_host.py
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, 'src')


def main():
    os.makedirs(os.path.join(ROOT, 'build', 'ui'), exist_ok=True)
    exe = os.path.join(ROOT, 'build', 'ui', 'fm_keys_host.exe')
    subprocess.run(['gcc', '-std=c11', '-O1', '-Wall', '-Wextra', '-Werror', '-Wno-attributes', '-DAPP_FM_ENABLE=1',
                    '-DAPP_WEATHER_ENABLE=1', '-I', os.path.join(ROOT, 'tests', 'stubs'), '-I', SRC,
                    os.path.join(ROOT, 'tests', 'fm_keys_host.c'),
                    os.path.join(SRC, 'ui', 'helper.c'), os.path.join(SRC, 'ui', 'font.c'),
                    os.path.join(SRC, 'ui', 'status.c'), os.path.join(SRC, 'ui', 'icons.c'), '-o', exe], check=True)
    return subprocess.run([exe]).returncode


if __name__ == '__main__':
    sys.exit(main())
