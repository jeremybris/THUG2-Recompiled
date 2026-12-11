"""Token dump of a Neversoft .qb script file (THUG2), one script line per text line, with byte offsets.
   qbdump.py <file.qb> [more.qb for names...]
"""
import struct, sys

SIMPLE = {0x03: '{', 0x04: '}', 0x05: '[', 0x06: ']', 0x07: '=', 0x08: '.', 0x09: ',', 0x0A: '-', 0x0B: '+',
          0x0C: '/', 0x0D: '*', 0x0E: '(', 0x0F: ')', 0x12: '<', 0x13: '<=', 0x14: '>', 0x15: '>=', 0x20: 'begin',
          0x21: 'repeat', 0x22: 'break', 0x23: 'script', 0x24: 'endscript', 0x25: 'if', 0x26: 'else',
          0x27: 'elseif', 0x28: 'endif', 0x29: 'return', 0x2A: 'undefined', 0x2C: '<...>', 0x2D: '%',
          0x30: 'randomrange', 0x31: '@', 0x32: 'OR', 0x33: 'AND', 0x34: 'XOR', 0x35: '<<', 0x36: '>>',
          0x38: 'randomrange2', 0x39: 'NOT', 0x3A: '&&', 0x3B: '||', 0x3C: 'switch', 0x3D: 'endswitch',
          0x3E: 'case', 0x3F: 'default', 0x42: ':'}


def names_of(d, names):
    # the checksum name table sits at the end: 0x2B, u32, cstring
    p = len(d) - 1
    i = 0
    while i < len(d):
        i = d.find(b'\x2b', i)
        if i < 0: break
        e = d.find(b'\0', i + 5)
        if e > 0 and all(32 <= c < 127 for c in d[i + 5:e]) and e > i + 5:
            names[struct.unpack_from('<I', d, i + 1)[0]] = d[i + 5:e].decode()
        i += 1


def dump(d, names):
    p, line, start = 0, [], 0
    def flush():
        nonlocal line, start
        if line: print(f'{start:06x}: ' + ' '.join(line))
        line = []
    while p < len(d):
        t = d[p]
        if not line: start = p
        p += 1
        if t == 0: flush(); break
        elif t == 1: flush()
        elif t == 2: p += 4; flush()
        elif t == 0x16:
            c = struct.unpack_from('<I', d, p)[0]; p += 4
            line.append(names.get(c, f'#{c:08x}'))
        elif t in (0x17, 0x18): line.append(str(struct.unpack_from('<i', d, p)[0])); p += 4
        elif t == 0x1A: line.append(f'{struct.unpack_from("<f", d, p)[0]:g}'); p += 4
        elif t in (0x1B, 0x1C):
            n = struct.unpack_from('<I', d, p)[0]; p += 4
            q = '"' if t == 0x1B else "'"
            line.append(q + d[p:p + n - 1].decode('latin1') + q); p += n
        elif t == 0x1E: line.append('(%g,%g,%g)' % struct.unpack_from('<3f', d, p)); p += 12
        elif t == 0x1F: line.append('(%g,%g)' % struct.unpack_from('<2f', d, p)); p += 8
        elif t == 0x2B:
            flush(); break  # name table
        elif t == 0x2E: line.append('jump+%d' % struct.unpack_from('<I', d, p)[0]); p += 4
        elif t in (0x2F, 0x37, 0x40, 0x41):
            n = struct.unpack_from('<I', d, p)[0]; p += 4
            line.append(f'random{t:02x}({n})'); p += n * 2 + n * 4
        elif t in (0x47, 0x48, 0x49):
            o = struct.unpack_from('<H', d, p)[0]
            line.append({0x47: 'if', 0x48: 'else', 0x49: 'sjump'}[t] + f'[->{p + o:06x}]'); p += 2
        elif t in SIMPLE: line.append(SIMPLE[t])
        else: line.append(f'?{t:02x}')
    flush()


if __name__ == '__main__':
    names = {}
    for f in sys.argv[1:]: names_of(open(f, 'rb').read(), names)
    dump(open(sys.argv[1], 'rb').read(), names)
