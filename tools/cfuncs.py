"""Lists the game's script C functions: the table of {name, function} pairs in default.xbe.
   cfuncs.py <default.xbe> [name substring]
"""
import struct, sys

d = open(sys.argv[1], 'rb').read()
base = struct.unpack_from('<I', d, 0x104)[0]
nsec, sh = struct.unpack_from('<II', d, 0x11C)
secs = []
for i in range(nsec):
    fl, va, vs, ro, rs, na = struct.unpack_from('<6I', d, sh - base + i * 0x38)
    secs.append((va, vs, ro, rs))

def off(va):
    for a, vs, ro, rs in secs:
        if a <= va < a + rs: return ro + va - a
    return None

def va_of(o):
    for a, vs, ro, rs in secs:
        if ro <= o < ro + rs: return a + o - ro
    return None

def cstr(va):
    o = off(va)
    if o is None: return None
    e = d.find(b'\0', o)
    s = d[o:e]
    return s.decode() if 0 < len(s) < 80 and all(32 < c < 127 for c in s) else None

# anchor: the pointer to the string "SetScreen"
anchor = va_of(d.find(b'\0SetScreen\0') + 1)
p = d.find(struct.pack('<I', anchor))
while cstr(struct.unpack_from('<I', d, p - 8)[0]): p -= 8
out = []
while True:
    n, f = struct.unpack_from('<II', d, p)
    s = cstr(n)
    if not s: break
    out.append((s, f)); p += 8
want = sys.argv[2].lower() if len(sys.argv) > 2 else ''
for s, f in out:
    if want in s.lower(): print(f'{f:08X} {s}')
print(len(out), 'functions', file=sys.stderr)
