"""Neversoft PRE archive reader (THUG2: version 0xABCD0003, LZSS).
   pre.py list <file.prx>
   pre.py extract <file.prx> <outdir>
"""
import os, struct, sys


def lzss(src, out_size):
    N, F, TH = 4096, 18, 2
    ring = bytearray(b' ' * N)
    r = N - F
    out = bytearray()
    i, flags = 0, 0
    n = len(src)
    while len(out) < out_size and i < n:
        flags >>= 1
        if not flags & 0x100:
            flags = src[i] | 0xFF00
            i += 1
        if flags & 1:
            if i >= n: break
            c = src[i]; i += 1
            out.append(c); ring[r] = c; r = (r + 1) & (N - 1)
        else:
            if i + 1 >= n: break
            a, b = src[i], src[i + 1]; i += 2
            pos = a | ((b & 0xF0) << 4)
            for k in range((b & 0x0F) + TH + 1):
                c = ring[(pos + k) & (N - 1)]
                out.append(c); ring[r] = c; r = (r + 1) & (N - 1)
    return bytes(out[:out_size])


def entries(data):
    size, version, count = struct.unpack_from('<III', data, 0)
    p = 12
    for _ in range(count):
        dsize, csize, nlen, crc = struct.unpack_from('<IIII', data, p)
        p += 16
        name = data[p:p + nlen].split(b'\0')[0].decode('latin1')
        p += nlen
        stored = csize if csize else dsize
        raw = data[p:p + stored]
        p += (stored + 3) & ~3
        yield name, dsize, csize, crc, raw


def main():
    cmd, path = sys.argv[1], sys.argv[2]
    data = open(path, 'rb').read()
    for name, dsize, csize, crc, raw in entries(data):
        if cmd == 'list':
            print(f'{dsize:9} {csize:9} {crc:08x} {name}')
        else:
            body = lzss(raw, dsize) if csize else raw
            out = os.path.join(sys.argv[3], name.replace('\\', '/').lstrip('/').replace(':', ''))
            os.makedirs(os.path.dirname(out), exist_ok=True)
            open(out, 'wb').write(body)


if __name__ == '__main__':
    main()
