#!/usr/bin/env python3
import struct
import sys
import pefile
CLASS = {128: 'Button', 129: 'Edit', 130: 'Static', 131: 'ListBox', 132: 'ScrollBar', 133: 'ComboBox'}
def sz_or_ord(d, p):
    w = struct.unpack_from('<H', d, p)[0]
    if w == 65535:
        return (struct.unpack_from('<H', d, p + 2)[0], p + 4)
    s = []
    while True:
        c = struct.unpack_from('<H', d, p)[0]
        p += 2
        if not c:
            break
        s.append(chr(c))
    return (''.join(s), p)
def align(p):
    return p + 3 & ~3
def esc(s):
    return s.replace('\\', '\\\\').replace('"', '\\"').replace('\n', '\\n').replace('\r', '\\r').replace('\t', '\\t')
def parse(d):
    ex = struct.unpack_from('<HH', d, 0) == (1, 65535)
    if ex:
        _, _, helpid, exstyle, style, n, x, y, w, h = struct.unpack_from('<HHIIIHhhhh', d, 0)
        p = 26
    else:
        style, exstyle, n, x, y, w, h = struct.unpack_from('<IIHhhhh', d, 0)
        p = 18
    menu, p = sz_or_ord(d, p)
    cls, p = sz_or_ord(d, p)
    title, p = sz_or_ord(d, p)
    fsize, face = (8, 'MS Sans Serif')
    if style & 64:
        fsize = struct.unpack_from('<H', d, p)[0]
        p += 2
        if ex:
            p += 4
        face, p = sz_or_ord(d, p)
    ctls = []
    for _ in range(n):
        p = align(p)
        if ex:
            hid, cex, cst, cx, cy, cw, ch, cid = struct.unpack_from('<IIIhhhhI', d, p)
            p += 24
        else:
            cst, cex, cx, cy, cw, ch, cid = struct.unpack_from('<IIhhhhH', d, p)
            p += 18
        ccls, p = sz_or_ord(d, p)
        if isinstance(ccls, int):
            ccls = CLASS.get(ccls, 'cls%d' % ccls)
        ctext, p = sz_or_ord(d, p)
        if isinstance(ctext, int):
            ctext = '#%d' % ctext
        extra = struct.unpack_from('<H', d, p)[0]
        p += 2 + extra
        if cid in (65535, 4294967295):
            cid = -1
        ctls.append((ccls, cid, cx, cy, cw, ch, cst, ctext, cex))
    return dict(style=style, x=x, y=y, w=w, h=h, title=title, fsize=fsize, face=face, ctls=ctls)
EX_VERIFIED = {(106, 1081), (106, 1234), (106, 1235), (106, 1236), (208, 1044)}
TRAY_DTP = {1040: (1140, 1350565889), 1041: (1042, 1350565888)}
def main():
    tray = '--tray' in sys.argv
    base = 0
    args = []
    av = sys.argv[1:]
    i = 0
    while i < len(av):
        if av[i] == '--tray':
            pass
        elif av[i] == '--base':
            base = int(av[i + 1], 0)
            i += 1
        else:
            args.append(av[i])
        i += 1
    pe = pefile.PE(args[0])
    out = []
    for t in pe.DIRECTORY_ENTRY_RESOURCE.entries:
        if t.id != 5:
            continue
        for e in t.directory.entries:
            r = e.directory.entries[0].data.struct
            dl = parse(pe.get_data(r.OffsetToData, r.Size))
            out.append('dialog %d %d %d %d %d %08x %d "%s" "%s"' % (base + e.id, dl['x'], dl['y'], dl['w'], dl['h'], dl['style'], dl['fsize'], esc(dl['face']), esc(dl['title'])))
            for c in dl['ctls']:
                out.append('ctl "%s" %d %d %d %d %d %08x "%s"' % (esc(c[0]), c[1], c[2], c[3], c[4], c[5], c[6], esc(c[7])) + (' ex %x' % c[8] if c[8] and (e.id, c[1]) in EX_VERIFIED else ''))
            if tray and e.id == 131:
                for c in dl['ctls']:
                    if c[1] in TRAY_DTP:
                        out.append('ctl "SysDateTimePick32" %d %d %d %d %d %08x "Time"' % (TRAY_DTP[c[1]][0], c[2], c[3], c[4], c[5], TRAY_DTP[c[1]][1]))
            out.append('end')
    open(args[1], 'w', encoding='utf-8').write('\n'.join(out) + '\n')
    print(len([l for l in out if l.startswith('dialog')]), 'dialogs')
if __name__ == '__main__':
    main()
