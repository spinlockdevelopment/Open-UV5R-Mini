#!/usr/bin/env python3
"""HELP's pages (src/app/help.c) and the printed card, from assets/help.txt (its format is at its top).

    python tools/mkhelp.py assets/help.txt <out.h> [--emergency <conf>]          # make runs it
    python tools/mkhelp.py assets/help.txt --card <out.html> [--emergency <conf>] [--title 'NAME']
                                                   # one letter sheet: two fold-over cards, 4.25 x 5.5 in a side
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
PAGE_LINES = 11                          # a HELP page (src/app/help.c PAGE_LINES): keep the two equal


def emergency(conf):
    """[(mhz, name, offset, tone)] from an EMERGENCY_CONF (mkemerg.py's format), PIN skipped. offset '+0.6', '+5' or ''
    (simplex); tone '141.3' (CTCSS), 'D311N' (DCS) or ''."""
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
        off = float(f[2])
        off = ('%+.3f' % off).rstrip('0').rstrip('.') if off else ''
        tone = '' if f[3] == '-' else f[3].upper()
        out.append((mhz, f[0].upper(), off, tone))
    return out


def emergency_line(line):
    """For the self-test: one conf channel line through emergency()."""
    import tempfile
    with tempfile.NamedTemporaryFile('w', suffix='.conf', delete=False) as f:
        f.write(line + '\n')
    try:
        return emergency(f.name)[0]
    finally:
        os.unlink(f.name)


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
            for mhz, name, off, tone in ch:      # a repeater's offset and tone: an x row after its f row
                rows.append(('f', mhz, name))
                if off or tone:
                    rows.append(('x', off, tone))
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
    if kind == 'x':                      # under the name: offset, then T + CTCSS Hz or the DCS code
        return (' ' * (KEY_W + 1) + a.ljust(6) + ('T' + b if b[:1].isdigit() else b)).rstrip()
    if kind == 'k':
        return (a.ljust(KEY_W + 1) + b).rstrip()
    if kind == 'f':                      # the action column where it fits; 8-figure MHz push it one along
        return ((a.ljust(KEY_W + 1) if len(a) <= KEY_W else a + ' ') + b).rstrip()
    return a


def radio_lines(rows):
    """The topic's radio lines; a blank line where a repeater's f line would end a page with its x line on the next."""
    out = []
    for i, r in enumerate(rows):
        if r[0] == 'f' and i + 1 < len(rows) and rows[i + 1][0] == 'x' and len(out) % PAGE_LINES == PAGE_LINES - 1:
            out.append('')
        out.append(radio_line(*r))
    return out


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
        out.append('\t%s,' % c_str('\n'.join(radio_lines(rows))))
    out += ['};', '']
    return '\n'.join(out)


CSS = """
@page { size: 8.5in 11in; margin: 0; }
* { box-sizing: border-box; }
html, body { margin: 0; padding: 0; }
body { font: 7.1pt/1.18 "Helvetica Neue", Helvetica, Arial, sans-serif; color: #111;
       -webkit-print-color-adjust: exact; print-color-adjust: exact; }
.sheet { width: 8.5in; height: 10.98in; display: flex; flex-direction: column; overflow: hidden; }
.strip { height: 50%; display: flex; position: relative; }
.strip + .strip { border-top: 0.6pt dashed #888; }
.strip::after { content: ""; position: absolute; left: 4.25in; top: 0.1in; bottom: 0.1in;
                border-left: 0.6pt dotted #aaa; }
.panel { width: 4.25in; height: 100%; padding: 0.15in 0.15in 0.12in; display: flex; flex-direction: column;
         overflow: hidden; }
header { display: flex; justify-content: space-between; align-items: baseline; border-bottom: 1.2pt solid #111;
         padding-bottom: 2pt; margin-bottom: 4pt; }
header h1 { font-size: 9pt; margin: 0; letter-spacing: 0.04em; }
header span { font-size: 6pt; color: #444; }
.cols { flex: 1; display: flex; gap: 0.08in; min-height: 0; }
.col { flex: 1; min-width: 0; }
section { border: 0.8pt solid #111; border-radius: 3pt; margin: 0 0 4pt; overflow: hidden; }
section h2 { margin: 0; padding: 1.5pt 3.5pt; font-size: 8pt; letter-spacing: 0.05em; color: #fff;
             display: flex; justify-content: space-between; align-items: baseline; gap: 3pt; }
section h2 small { font-size: 6pt; font-weight: normal; letter-spacing: 0; text-align: right; }
table { width: 100%; border-collapse: collapse; }
td, th { padding: 0.9pt 3pt; vertical-align: top; text-align: left; }
th { font-size: 5.9pt; font-weight: normal; color: #555; padding-top: 1.2pt; }
tr.k:nth-child(even) td, tr.f:nth-child(even) td { background: #ececec; }
td.key { width: 43%; white-space: nowrap; }
kbd { font: bold 6.4pt/1 Menlo, Consolas, monospace; border: 0.6pt solid #111; border-radius: 2pt;
      padding: 0.5pt 1.6pt; background: #fff; }
kbd.lamp { color: #1565c0; border-color: #1565c0; }
td.mhz { font: bold 7pt/1.18 Menlo, Consolas, monospace; white-space: nowrap; }
td.num { font: 6.7pt/1.18 Menlo, Consolas, monospace; white-space: nowrap; }
tr.sep td { border-top: 0.6pt solid #999; padding: 0; height: 0; }
tr.t td { font-size: 6.8pt; color: #222; }
section.rpt td { white-space: nowrap; }
.col:has(section.rpt) { flex: 1.35; }
footer { font-size: 5.6pt; color: #444; border-top: 0.6pt solid #999; padding-top: 2pt; }
"""
COLORS = {'KEYS': '#111111', 'APPS': '#4a4a4a', 'PAGER': '#b3261e', 'RADIO': '#1b5e20', 'EMERGENCY': '#c43e00',
          'WEATHER': '#0d47a1', 'FM RADIO': '#6a1b9a', 'HELP': '#37474f'}
# the card: [side][column] = topic names; anything not placed goes at the end of the back's right column
LAYOUT = [[['KEYS', 'APPS', 'HELP'], ['PAGER', 'RADIO']], [['EMERGENCY'], ['WEATHER', 'FM RADIO']]]
KEEP = {'PTT', 'PIN', 'TX', 'RDS', 'MHZ', 'HZ', 'LN', 'GA', 'MURS', 'GMRS', 'FRS', 'FM', 'NOAA', 'OK', 'A/B', 'F',
        '#NN', 'PAGER', 'RADIO', 'EMERGENCY', 'WEATHER', 'HELP', 'APPS', 'MENU', 'EXIT', 'LAMP', 'TST', 'CTCSS',
        'DCS', 'UP/DN'}
TITLE = {'CROUSE', 'FIRE', 'TONE'}             # names on the card: "LN Crouse Tone", "GA Fire Tone"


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
            out.append('<kbd%s>%s</kbd>' % (' class="lamp"' if p == '[-]' else '', html.escape(p)))
    return ' '.join(out)


def nice(s):
    """Radio capitals to sentence case for the card; names, units and key names stay as the radio shows them."""
    words, start = [], True
    for w in s.split(' '):
        bare = w.strip('.,:;()+=')
        if bare in TITLE:
            w = w[:1] + w[1:].lower()
        elif bare in KEEP or any(c.isdigit() for c in bare) or len(bare) <= 1:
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
    rpt = any(r[0] == 'x' for r in rows)     # repeaters here: RX, name, offset, tone columns
    span = 4 if rpt else 2
    out = ['<section%s><h2 style="background:%s">%s<small>%s</small></h2><table>'
           % (' class="rpt"' if rpt else '', COLORS.get(name, '#333'), html.escape(name), html.escape(purpose))]
    last, text = None, []

    def flush():
        if text:
            out.append('<tr class="t"><td colspan="%d" style="white-space:normal">%s</td></tr>'
                       % (span, html.escape(nice(' '.join(text)))))
            del text[:]

    for i, r in enumerate(rows):
        kind, a, b = r
        if kind == 'x':
            continue
        group = 't' if kind in 'tc' else kind
        if kind != 'c':
            flush()
        if last and group != last:
            out.append('<tr class="sep"><td colspan="%d"></td></tr>' % span)
            if group == 'f' and rpt:
                out.append('<tr><th>RX MHz</th><th>Channel</th><th>Offset</th><th>Tone</th></tr>')
        last = group
        if kind == 'k':
            out.append('<tr class="k"><td class="key"%s>%s</td><td%s>%s</td></tr>'
                       % (' colspan="2"' if rpt else '', keycaps(a), ' colspan="2"' if rpt else '',
                          html.escape(nice(b))))
        elif kind == 'f':
            x = rows[i + 1] if i + 1 < len(rows) and rows[i + 1][0] == 'x' else ('x', '', '')
            extra = ('<td class="num">%s</td><td class="num">%s</td>'
                     % (html.escape(x[1] or '—'), html.escape(x[2] or '—'))) if rpt else ''
            out.append('<tr class="f"><td class="mhz">%s</td><td>%s</td>%s</tr>' % (html.escape(a), html.escape(b), extra))
        else:
            text.append(a.strip())
    flush()
    out.append('</table></section>')
    return '\n'.join(out)


def card(topics, label='', title='UV-5R MINI'):
    """One letter sheet: two identical strips (cut across the middle), each a front and a back panel of 4.25 x 5.5 in
    side by side; fold each strip on the dotted line, back to back, and laminate."""
    by = {t[0]: t for t in topics}
    placed = {n for side in LAYOUT for col in side for n in col}
    layout = [[list(col) for col in side] for side in LAYOUT]
    layout[-1][-1] += [t[0] for t in topics if t[0] not in placed]
    panels = []
    for i, side in enumerate(layout):
        p = ['<div class="panel"><header><h1>%s</h1><span>%s</span></header><div class="cols">'
             % (html.escape(title), html.escape(label or ('Radio #____' if i == 0 else 'Back')))]
        for col in side:
            p.append('<div class="col">%s</div>' % ''.join(section(*by[n]) for n in col if n in by))
        p.append('</div><footer>Hold <b>MENU</b> 3 s: app list &middot; Hold <kbd class="lamp">[-]</kbd>: keys on this screen &middot; '
                 '<b>HELP</b> app: all of this card</footer></div>')
        panels.append(''.join(p))
    strip = '<div class="strip">%s</div>' % ''.join(panels)
    return ('<!DOCTYPE html><html><head><meta charset="utf-8"><title>%s</title><style>%s</style>'
            '</head><body><div class="sheet">%s%s</div></body></html>' % (html.escape(title), CSS, strip, strip))


def self_test():
    bad = 0
    here = os.path.dirname(os.path.abspath(__file__))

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
    conf_path = f.name
    ch = emergency(conf_path)
    check('conf channels', ch == [('146.550', 'SIMPLEX', '', ''), ('462.6375', 'RPT', '+5', '100.0')])
    check('offset -0.6 and DCS', emergency_line('X, 145.3500, -0.600, d311n, 1') == ('145.350', 'X', '-0.6', 'D311N'))
    rp = parse('[E] x\n@EMERGENCY\n', conf_path)
    check('x row after a repeater only', [r[0] for r in rp[0][2]] == ['f', 'f', 'x'])
    check('radio x line', radio_line('x', '+0.6', '141.3') == '        +0.6  T141.3' and
          radio_line('x', '+5', 'D311N') == '        +5    D311N')
    check('every radio line fits', all(len(radio_line(*r)) <= W for t in rp for r in t[2]))
    rows = [('t', 'L', '')] * 10 + [('f', '1', 'A'), ('x', '+5', '100.0')]
    check('repeater pair never split by a page', radio_lines(rows)[10:13] == ['', '1       A', '        +5    T100.0'])
    hc = open(os.path.join(here, '..', 'src', 'app', 'help.c')).read()
    check('PAGE_LINES matches help.c', re.search(r'#define PAGE_LINES (\d+)', hc).group(1) == str(PAGE_LINES))
    check('card repeater columns', '<td class="num">+5</td><td class="num">100.0</td>' in section(*rp[0]))
    h = header(t)
    check('header', 'HELP_TOPICS 1' in h and '"MENU 3S APP LIST\\n462.6375 4 GMRS' in h)
    check('pin never in output', '999999' not in header(rp) + card(rp))
    os.unlink(conf_path)
    real = parse(open(os.path.join(here, '..', 'assets', 'help.txt')).read())
    check('assets/help.txt parses, %d topics' % len(real), len(real) >= 8)
    check('card renders', card(real).count('class="strip"') == 2 and card(real).count('class="panel"') == 4)
    check('card title', '<h1>Crouse Radio - UV-5R Mini</h1>' in card(real, title='Crouse Radio - UV-5R Mini'))
    check('nice keeps MHz', nice('87.9 - 107.9 MHZ.') == '87.9 - 107.9 MHz.')
    check('nice sentences', nice('PTT TALKS ONLY IN RADIO. LEAVING LOCKS TX.') == 'PTT talks only in RADIO. Leaving locks TX.')
    check('c joins on the card', 'Ab cd.' in section('X', '', [('t', 'AB', ''), ('c', 'CD.', '')]))
    try:
        parse('[A]\nc ORPHAN')
        check('refuse orphan c', False)
    except ValueError:
        check('refuse orphan c', True)
    check('every topic on the card', all(card(real).count('>%s<small>' % t[0]) == 2 for t in real))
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
    title = 'UV-5R MINI'
    if '--title' in args:
        i = args.index('--title')
        title = args[i + 1]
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
        open(out_card, 'w').write(card(topics, title=title))
    else:
        open(args[1], 'w').write(header(topics))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
