# Checks a .wt file made by the synth: wt.py file
import struct, sys

data = open(sys.argv[1], "rb").read()
ident, size, count, flags = struct.unpack("<4sIHH", data[:12])
assert (ident, size, count, flags) == (b"vawt", 2048, 64, 0), data[:12]
assert len(data) == 12 + 4 * size * count
x = struct.unpack(f"<{size * count}f", data[12:])
assert 0.3 < max(map(abs, x)) <= 1
for r in range(count):
    wave = x[r * size:(r + 1) * size]
    rms = (sum(v * v for v in wave) / size) ** 0.5
    assert 0.01 < rms < 0.3 and abs(sum(wave) / size) < 1e-4, (r, rms)
assert x[:size] != x[-size:]
