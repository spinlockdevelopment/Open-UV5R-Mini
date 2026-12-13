#!/usr/bin/env python3
"""HELP's pages (src/app/help.c) and the printed card, from assets/help.txt (its format is at its top).

    python tools/mkhelp.py assets/help.txt <out.h> [--emergency <conf>]          # make runs it
    python tools/mkhelp.py assets/help.txt --card <out.html> [--emergency <conf>]  # two-sided card, 5.5 x 8.5 in
    python tools/mkhelp.py --self-test

With an EMERGENCY_CONF the EMERGENCY topic lists its channels (name and MHz; the PIN line is never read past its
key). A card or header made with one holds those channels: keep it out of git, as the conf.
"""
import html
import os
import re
import sys

W = 21                                   # characters on a radio line (UI_PrintString scale 1, 6 px)
KEY_W, ACT_W, MHZ_W, NAME_W, TOPIC_W = 7, 13, 8, 12, 12
FRONT = 4                                # topics on the card's front; the rest go on the back


def emergency(conf):
    """[(mhz text, name)] from an EMERGENCY_CONF (mkemerg.py's format), PIN skipped."""
    out = []
    for raw in open(conf):
        line = raw.split('#', 1)[0].strip()
        if not line or re.match(r'pin\s*=', line, re.I):
            continue
        f = [x.strip() for x in line.split(',')]
        if len(f) != 5:
            raise ValueError('%s: not a channel line: %r' % (conf, line))
        mhz = '%.4f' % float(f[1])
        mhz = mhz.rstrip('0') if len(mhz.rstrip('0').split('.')[1]) > 3 else mhz[:-1]
        out.append((mhz, f[0].upper()))
    return out


def parse(text, conf=None):
    """[(name, purpose, [(kind, a, b)])]; ValueError on anything that will not fit the radio."""
    topics = []
    for n, raw in enumerate(text.splitlines(), 1):
        line = raw.rstrip()
        if not line or line.startswith('#'):
            continue
        m = re.match(r'\[([^\]]+)\]\s*(.*)$', line)
        if m:
            if len(m.group(1)) > TOPIC_W:
                raise ValueError('line %d: topic name over %d characters' % (n, TOPIC_W))
            topics.append((m.group(1), m.group(2), []))
            continue
        if not topics:
            raise ValueError('line %d: before the first [topic]' % n)
        rows = topics[-1][2]
        if line == '@EMERGENCY':
            ch = emergency(conf) if conf else []
            rows.extend(('f', a, b) for a, b in ch)
            if not ch:
                rows.append(('t', 'CHANNELS: IN THE APP', ''))
            continue
        kind, rest = line[:2], line[2:]
        if kind in ('k ', 'f '):
            if '|' not in rest:
                raise ValueError('line %d: needs "|"' % n)
            a, b = (x.strip() for x in rest.split('|', 1))
            wa, wb = (KEY_W, ACT_W) if kind == 'k ' else (MHZ_W, NAME_W)
            if len(a) > wa or len(b) > wb:
                raise ValueError('line %d: %r | %r over %d | %d characters' % (n, a, b, wa, wb))
            rows.append((kind[0], a, b))
        elif kind in ('t ', 'c '):
            if len(rest) > W:
                raise ValueError('line %d: text over %d characters' % (n, W))
            if kind == 'c ' and (not rows or rows[-1][0] not in 'tc'):
                raise ValueError('line %d: c must follow a t or c line' % n)
            rows.append((kind[0], rest, ''))
        else:
            raise ValueError('line %d: starts with neither k, f, t, c, [ nor @EMERGENCY' % n)
    for name, _, rows in topics:
        for _, a, b in rows:
            if any(not 32 <= ord(c) < 127 for c in a + b):
                raise ValueError('%s: only plain ASCII fits the radio font' % name)
    return topics


def radio_line(kind, a, b):
    if kind == 'k':
        return (a.ljust(KEY_W + 1) + b).rstrip()
    if kind == 'f':                      # the action column where it fits; 8-figure MHz push it one along
        return ((a.ljust(KEY_W + 1) if len(a) <= KEY_W else a + ' ') + b).rstrip()
    return a


def c_str(s):
    return '"' + s.replace('\\', '\\\\').replace('"', '\\"').replace('\n', '\\n') + '"'


def header(topics):
    out = ['/* made by tools/mkhelp.py from assets/help.txt: do not edit */',
           '#define HELP_TOPICS %d' % len(topics),
           '/* each topic: its name, then its lines, "\\n" between */',
           'static const char *const HELP_NAME[HELP_TOPICS] = {']
    out += ['\t%s,' % c_str(name) for name, _, _ in topics]
    out += ['};', 'static const char *const HELP_TEXT[HELP_TOPICS] = {']
    for name, _, rows in topics:
        out.append('\t%s,' % c_str('\n'.join(radio_line(*r) for r in rows)))
    out += ['};', '']
    return '\n'.join(out)


CSS = """
@page { size: 5.5in 8.5in; margin: 0; }
* { box-sizing: border-box; }
html, body { margin: 0; padding: 0; }
body { font: 9.5pt/1.2 "Helvetica Neue", Helvetica, Arial, sans-serif; color: #111;
       -webkit-print-color-adjust: exact; print-color-adjust: exact; }
.side { width: 5.5in; height: 8.5in; padding: 0.2in 0.2in 0.16in; display: flex; flex-direction: column;
        break-after: page; overflow: hidden; }
.side:last-child { break-after: auto; }
header { display: flex; justify-content: space-between; align-items: baseline; border-bottom: 1.6pt solid #111;
         padding-bottom: 3pt; margin-bottom: 6pt; }
header h1 { font-size: 13pt; margin: 0; letter-spacing: 0.04em; }
header span { font-size: 7.5pt; color: #444; }
.cols { flex: 1; display: flex; gap: 0.14in; min-height: 0; }
.col { flex: 1; min-width: 0; }
section { border: 1pt solid #111; border-radius: 4pt; margin: 0 0 6pt; overflow: hidden; }
section h2 { margin: 0; padding: 2.5pt 5pt; font-size: 10.8pt; letter-spacing: 0.06em; color: #fff;
             display: flex; justify-content: space-between; align-items: baseline; gap: 4pt; }
section h2 small { font-size: 7.4pt; font-weight: normal; letter-spacing: 0; text-align: right; }
table { width: 100%; border-collapse: collapse; }
td { padding: 1.6pt 5pt; vertical-align: top; }
tr.k:nth-child(even) td, tr.f:nth-child(even) td { background: #eeeeee; }
td.key { width: 42%; white-space: nowrap; }
kbd { font: bold 8.2pt/1 Menlo, Consolas, monospace; border: 0.8pt solid #111; border-radius: 2.5pt;
      padding: 0.8pt 2.5pt; background: #fff; }
td.mhz { width: 42%; font: bold 9.2pt/1.2 Menlo, Consolas, monospace; white-space: nowrap; }
tr.sep td { border-top: 0.8pt solid #999; padding: 0; height: 0; }
tr.t td { font-size: 8.9pt; color: #222; }
footer { font-size: 7pt; color: #444; border-top: 0.8pt solid #999; padding-top: 3pt;
         display: flex; justify-content: space-between; gap: 6pt; }
"""
COLORS = {'KEYS': '#111111', 'APPS': '#4a4a4a', 'PAGER': '#b3261e', 'RADIO': '#1b5e20', 'EMERGENCY': '#c43e00',
          'WEATHER': '#0d47a1', 'FM RADIO': '#6a1b9a', 'HELP': '#37474f'}
# the card: [side][column] = topic names; anything not placed goes at the end of the back's right column
LAYOUT = [[['KEYS', 'APPS', 'HELP'], ['PAGER', 'RADIO']], [['EMERGENCY'], ['WEATHER', 'FM RADIO']]]
KEEP = {'PTT', 'PIN', 'TX', 'RDS', 'MHZ', 'HZ', 'LN', 'GA', 'MURS', 'GMRS', 'FRS', 'FM', 'NOAA', 'OK', 'A/B', 'F',
        '#NN', 'PAGER', 'RADIO', 'EMERGENCY', 'WEATHER', 'HELP', 'APPS', 'MENU', 'EXIT', 'LAMP', 'TST'}


def keycaps(key):
    """'DOWN 3S' -> <kbd>DOWN</kbd> hold 3 s; 'F UP' -> <kbd>F</kbd> <kbd>UP</kbd>; '# TAP' -> <kbd>#</kbd> tap."""
    out = []
    for p in key.split(' '):
        m = re.fullmatch(r'(\d)S', p)
        if m and out:
            out.append('hold %s s' % m.group(1))
        elif p == 'TAP':
            out.append('tap')
        else:
            out.append('<kbd>%s</kbd>' % html.escape(p))
    return ' '.join(out)


def nice(s):
    """Radio capitals to sentence case for the card; names, units and key names stay as the radio shows them."""
    words, start = [], True
    for w in s.split(' '):
        bare = w.strip('.,:;()+=')
        if bare in KEEP or any(c.isdigit() for c in bare) or len(bare) <= 1:
            w = w.replace('MHZ', 'MHz').replace('HZ', 'Hz').replace('TST', 'test')
        else:
            w = w.lower()
            if start:
                w = w[:1].upper() + w[1:]
        words.append(w)
        if w:
            start = w.endswith('.')
    return ' '.join(words)


def section(name, purpose, rows):
    out = ['<section><h2 style="background:%s">%s<small>%s</small></h2><table>'
           % (COLORS.get(name, '#333'), html.escape(name), html.escape(purpose))]
    last, text = None, []

    def flush():
        if text:
            out.append('<tr class="t"><td colspan="2">%s</td></tr>' % html.escape(nice(' '.join(text))))
            del text[:]

    for kind, a, b in rows:
        group = 't' if kind in 'tc' else kind
        if kind != 'c':
            flush()
        if last and group != last:
            out.append('<tr class="sep"><td colspan="2"></td></tr>')
        last = group
        if kind == 'k':
            out.append('<tr class="k"><td class="key">%s</td><td>%s</td></tr>' % (keycaps(a), html.escape(nice(b))))
        elif kind == 'f':
            out.append('<tr class="f"><td class="mhz">%s</td><td>%s</td></tr>' % (html.escape(a), html.escape(b)))
        else:
            text.append(a.strip())
    flush()
    out.append('</table></section>')
    return '\n'.join(out)


def card(topics, label=''):
    by = {t[0]: t for t in topics}
    placed = {n for side in LAYOUT for col in side for n in col}
    layout = [[list(col) for col in side] for side in LAYOUT]
    layout[-1][-1] += [t[0] for t in topics if t[0] not in placed]
    body = []
    for i, side in enumerate(layout):
        body.append('<div class="side"><header><h1>UV-5R MINI QUICK CARD</h1><span>%s</span></header>'
                    '<div class="cols">' % html.escape(label or ('FRONT' if i == 0 else 'BACK')))
        for col in side:
            body.append('<div class="col">%s</div>' % ''.join(section(*by[n]) for n in col if n in by))
        body.append('</div><footer><span>Hold <b>MENU</b> 3 s: app list. Hold <b>LAMP</b>: keys on this screen. '
                    'The <b>HELP</b> app has all of this card.</span><span>%d/2</span></footer></div>' % (i + 1))
    return ('<!DOCTYPE html><html><head><meta charset="utf-8"><title>UV-5R Mini quick card</title><style>%s</style>'
            '</head><body>%s</body></html>' % (CSS, '\n'.join(body)))


def self_test():
    bad = 0

    def check(what, ok):
        nonlocal bad
        print('%s %s' % ('ok  ' if ok else 'FAIL', what))
        bad += not ok

    t = parse('[A] p\nk MENU 3S | APP LIST\nf 462.6375 | 4 GMRS\nt HELLO\n@EMERGENCY\n')
    check('parse', t[0][0] == 'A' and len(t[0][2]) == 4)
    check('key line 21', radio_line('k', 'DOWN 3S', 'TEST MODE ONN') == 'DOWN 3S TEST MODE ONN')
    check('freq line', radio_line('f', '462.6375', '4 GMRS') == '462.6375 4 GMRS')
    check('freq column', radio_line('f', '159.165', 'LN FIRE') == '159.165 LN FIRE')
    check('no conf line', t[0][2][3] == ('t', 'CHANNELS: IN THE APP', ''))
    for src, what in (('k TOOLONGKEY | X', 'long key'), ('[A]\nk A | 12345678901234', 'long action'),
                      ('[A]\nt ' + 'X' * 22, 'long text'), ('[A]\nk A B', 'no bar'), ('[A]\nq x', 'bad kind'),
                      ('[A]\nt café', 'non-ASCII')):
        try:
            parse(src)
            check('refuse ' + what, False)
        except ValueError:
            check('refuse ' + what, True)
    import tempfile
    with tempfile.NamedTemporaryFile('w', suffix='.conf', delete=False) as f:
        f.write('pin = 999999\n# c\nSIMPLEX, 146.5500, 0, -, 0\nRPT, 462.6375, +5.000, 100.0, 1\n')
    ch = emergency(f.name)
    os.unlink(f.name)
    check('conf channels', ch == [('146.550', 'SIMPLEX'), ('462.6375', 'RPT')])
    h = header(t)
    check('header', 'HELP_TOPICS 1' in h and '"MENU 3S APP LIST\\n462.6375 4 GMRS' in h)
    check('pin never in output', '999999' not in header(parse('[E] x\n@EMERGENCY\n')) )
    here = os.path.dirname(os.path.abspath(__file__))
    real = parse(open(os.path.join(here, '..', 'assets', 'help.txt')).read())
    check('assets/help.txt parses, %d topics' % len(real), len(real) >= 8)
    check('card renders', '<section>' in card(real) and card(real).count('class="side"') == 2)
    check('nice keeps MHz', nice('87.9 - 107.9 MHZ.') == '87.9 - 107.9 MHz.')
    check('nice sentences', nice('PTT TALKS ONLY IN RADIO. LEAVING LOCKS TX.') == 'PTT talks only in RADIO. Leaving locks TX.')
    check('c joins on the card', 'Ab cd.' in section('X', '', [('t', 'AB', ''), ('c', 'CD.', '')]))
    try:
        parse('[A]\nc ORPHAN')
        check('refuse orphan c', False)
    except ValueError:
        check('refuse orphan c', True)
    check('every topic on the card', all(card(real).count('>%s<small>' % t[0]) == 1 for t in real))
    print('%d failed' % bad)
    return 1 if bad else 0


def main(argv):
    if argv[1:] == ['--self-test']:
        return self_test()
    args = argv[1:]
    conf = None
    if '--emergency' in args:
        i = args.index('--emergency')
        conf = args[i + 1] or None
        del args[i:i + 2]
    out_card = None
    if '--card' in args:
        i = args.index('--card')
        out_card = args[i + 1]
        del args[i:i + 2]
    if len(args) != (1 if out_card else 2):
        print(__doc__)
        return 2
    topics = parse(open(args[0]).read(), conf)
    if out_card:
        open(out_card, 'w').write(card(topics))
    else:
        open(args[1], 'w').write(header(topics))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
