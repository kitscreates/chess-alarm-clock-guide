"""Drive the clock over USB for testing.

python3 tools/device.py PORT "mute 1" "tap 400 300" "wait 1" "state" "shot home.png" ...
"""
import sys, time
import serial
from PIL import Image

s = serial.Serial()
s.port, s.baudrate, s.timeout = sys.argv[1], 115200, 0.3
s.dtr = s.rts = False
s.open()

def shot(path, tries=5):
    """Save the screen as a PNG. The USB link sometimes drops bytes, so check the sum and retry."""
    for _ in range(tries):
        s.reset_input_buffer(); s.write(b"shot\n")
        buf, last = b"", time.time()
        t0 = last
        while time.time() - last < 0.8 and time.time() - t0 < 60:
            d = s.read(max(1, s.in_waiting))
            if d: buf += d; last = time.time()
        if b"SHOT\n" not in buf: continue
        buf = buf.split(b"SHOT\n", 1)[1]
        px = [p for i in range(0, len(buf) - 4, 3) for p in [buf[i + 1] | buf[i + 2] << 8] * buf[i]]
        total = 0
        for v in px: total = (total * 31 + v) & 0xFFFFFFFF
        if len(px) != 384000 or total != int.from_bytes(buf[-4:], "little"): continue
        out = bytes(c for v in px for c in ((v >> 11) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31))
        Image.frombytes("RGB", (800, 480), out).save(path)
        return True
    print("screenshot failed:", path)

for c in sys.argv[2:]:
    if c.startswith("wait "): time.sleep(float(c[5:])); continue
    if c.startswith("shot "): shot(c[5:]); continue
    s.reset_input_buffer(); s.write((c + "\n").encode()); time.sleep(0.35)
    r = s.read(s.in_waiting).decode("utf8", "replace").strip()
    if r: print(c, "->", r)
