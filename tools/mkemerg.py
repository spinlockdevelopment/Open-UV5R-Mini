#!/usr/bin/env python3
"""EMERGENCY's channels and PIN (src/app/emerg.c) from a local file that is never committed, to a C header.

    python tools/mkemerg.py <conf> <out.h>        # make EMERGENCY_CONF=<conf> runs it
    python tools/mkemerg.py --self-test

The conf file, one item a line, '#' starts a comment:

    pin = 123456                                  # 4 to 8 digits; only its SHA-256 goes into the image
    # name,       receive MHz, offset MHz, tone,  scan
    EXAMPLE-A,    146.9400,    -0.600,     100.0, 1
    EXAMPLE-B,    462.6000,    +5.000,     D023N, 1
    SIMPLEX,      146.5500,    0,          -,     0

name: up to 12 characters. offset: transmit = receive + offset (0 = simplex). tone: CTCSS Hz (both ways), DCS as
D023N / D023I, or - for none. scan: 1 = in the scan list until the radio saves its own, 0 = not.

The PIN only keeps casual hands off the transmitter: anyone with the image can read the hash and try every PIN, or
patch the check out. Never commit the conf file or a header made from it.
"""
import hashlib
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MAX_CH = 32                       # emerg.c keeps the scan list in 32 bits
PIN_PREFIX = b'UV5RM-EMERG:'      # emerg.c hashes the same prefix before the digits
# Licensed public-safety dispatch (workspace AGENTS.md, absolute): never a channel here, receive or transmit.
DISPATCH = (15916500, 15140000, 15481500, 16733500, 15401000, 15898500)   # 10 Hz; with their inputs


def tones():
    src = open(os.path.join(ROOT, 'src', 'radio', 'tones.c')).read()
    dcs = re.search(r'TONE_DcsCodes\[[^]]*\]\s*=\s*\{([^}]*)\}', src).group(1)
    ctc = re.search(r'TONE_Ctcss\[[^]]*\]\s*=\s*\{([^}]*)\}', src).group(1)
    return [int(x, 8) for x in re.findall(r'\d+', dcs)], [int(x) for x in re.findall(r'\d+', ctc)]


def freq(text, what):
    if not re.fullmatch(r'[+-]?\d+(\.\d{1,5})?', text):
        raise ValueError('%s: %r is not MHz' % (what, text))
    neg = text.startswith('-')
    whole, _, frac = text.lstrip('+-').partition('.')
    v = int(whole) * 100000 + int((frac + '00000')[:5])
    return -v if neg else v


def ok_rx(f):                     # radio.h FREQ_OK: 18-660 and 840-1300 MHz
    return 1800000 <= f <= 66000000 or 84000000 <= f <= 130000000


def tone(text, dcs, ctc):
    if text == '-':
        return 0
    m = re.fullmatch(r'D(\d{3})([NI])', text.upper())
    if m:
        code = int(m.group(1), 8)
        if code not in dcs:
            raise ValueError('DCS %s is not a DCS code this radio has' % m.group(1))
        return dcs.index(code) + 1 + (len(dcs) if m.group(2) == 'I' else 0)
    t = round(float(text) * 10)
    if t not in ctc:
        raise ValueError('CTCSS %s Hz is not a tone this radio has' % text)
    return t


def parse(text):
    dcs, ctc = tones()
    pin, chans = None, []
    for n, line in enumerate(text.splitlines(), 1):
        line = line.split('#', 1)[0].strip()
        if not line:
            continue
        try:
            m = re.fullmatch(r'pin\s*=\s*(\S*)', line, re.I)
            if m:
                if not re.fullmatch(r'\d{4,8}', m.group(1)):
                    raise ValueError('pin: 4 to 8 digits')
                pin = m.group(1)
                continue
            f = [x.strip() for x in line.split(',')]
            if len(f) != 5:
                raise ValueError('name, receive MHz, offset MHz, tone, scan')
            name, rx, off, t, scan = f[0].upper(), freq(f[1], 'receive'), freq(f[2], 'offset'), f[3], f[4]
            if not name or len(name) > 12 or not all(32 <= ord(c) < 127 for c in name):
                raise ValueError('name: 1 to 12 plain characters')
            tx = rx + off
            if not ok_rx(rx) or not ok_rx(tx):
                raise ValueError('outside the radio (18-660, 840-1300 MHz)')
            if rx in DISPATCH or tx in DISPATCH:
                raise ValueError('a public-safety dispatch frequency: never an EMERGENCY channel')
            if scan not in ('0', '1'):
                raise ValueError('scan: 0 or 1')
            chans.append((name, rx, tx, tone(t, dcs, ctc), int(scan)))
        except ValueError as e:
            raise SystemExit('mkemerg: line %d: %s' % (n, e))
    if pin is None:
        raise SystemExit('mkemerg: no "pin = <4-8 digits>" line')
    if not 1 <= len(chans) <= MAX_CH:
        raise SystemExit('mkemerg: 1 to %d channels, not %d' % (MAX_CH, len(chans)))
    return pin, chans


def header(pin, chans):
    h = hashlib.sha256(PIN_PREFIX + pin.encode()).digest()
    mask = sum(1 << i for i, c in enumerate(chans) if c[4])
    o = ['/* made by tools/mkemerg.py from a local file: never commit */',
         '#define EMERG_N %d' % len(chans), '#define EMERG_SCAN0 0x%08Xu' % mask,
         'static const EmCh_t EMERG_CH[EMERG_N] = {']
    o += ['\t{ %du, %du, %d, "%s" },' % (rx, tx, t, name.replace('\\', '\\\\').replace('"', '\\"'))
          for name, rx, tx, t, _ in chans]
    o += ['};', 'static const uint8_t EMERG_PIN_HASH[32] = { %s };' % ', '.join('0x%02X' % b for b in h), '']
    return '\n'.join(o)


def self_test():
    good = 'pin = 2468\nA, 147.0150, +0.6, 141.3, 1\nB, 462.575, +5, D023N, 0\nC, 146.52, 0, -, 1\n'
    pin, ch = parse(good)
    assert pin == '2468' and ch[0][1:4] == (14701500, 14761500, 1413) and ch[1][2] == 46757500 and ch[1][3] == 1
    assert ch[2][2] == 14652000 and 'EMERG_SCAN0 0x00000005u' in header(pin, ch)
    for bad in ('A, 147.0150, +0.6, 141.3, 1\n',                     # no pin
                'pin = 12\nA, 147.0150, 0, -, 1\n',                 # short pin
                'pin = 1234\nA, 159.165, 0, -, 1\n',                # Ln FIRE
                'pin = 1234\nA, 151.400, +2.61, -, 1\n',            # Ga FIRE
                'pin = 1234\nA, 151.4001, +2.6099, -, 1\n',         # into Ga FIRE's input (154.010)
                'pin = 1234\nA, 462.575, +5, D011N, 1\n',           # not a DCS code
                'pin = 1234\nA, 147.0, 0, 141.0, 1\n',              # not a CTCSS tone
                'pin = 1234\nA, 700.0, 0, -, 1\n'):                 # outside the radio
        try:
            parse(bad)
        except SystemExit:
            continue
        raise AssertionError('accepted: %r' % bad)
    print('mkemerg self-test: ok')


if __name__ == '__main__':
    if sys.argv[1:] == ['--self-test']:
        self_test()
    elif len(sys.argv) == 3:
        out = header(*parse(open(sys.argv[1]).read()))
        os.makedirs(os.path.dirname(os.path.abspath(sys.argv[2])), exist_ok=True)
        open(sys.argv[2], 'w').write(out)
    else:
        raise SystemExit(__doc__)
