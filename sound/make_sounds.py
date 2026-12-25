"""Makes the ship's sounds, all original: made from numbers only, no recordings. Usage: make_sounds.py FOLDER"""
import math, random, struct, sys, wave
RATE = 44100
def save(name, out):
    with wave.open(sys.argv[1] + "/" + name + ".wav", "wb") as w:
        w.setnchannels(1), w.setsampwidth(2), w.setframerate(RATE)
        w.writeframes(struct.pack("<%dh" % len(out), *[int(max(-1, min(1, s)) * 28000) for s in out]))
# The engine: whole numbers of turns in 4 s, so that it repeats without a click
save("engine", [0.42 * math.sin(2 * math.pi * 38 * t) + 0.25 * math.sin(2 * math.pi * 57.25 * t) * (0.6 + 0.4 * math.sin(2 * math.pi * 0.5 * t))
                + 0.14 * math.sin(2 * math.pi * 228 * t + 2 * math.sin(2 * math.pi * 0.75 * t)) for t in (i / RATE for i in range(RATE * 4))])
def horn():
    out, phase = [], 0.0
    for i in range(int(RATE * 3.2)):
        t = i / RATE
        phase += 2 * math.pi * (92 - 26 * min(1, t / 2.4) + 2 * math.sin(2 * math.pi * 5 * t)) / RATE
        s = math.tanh(2.2 * (math.sin(phase) + 0.5 * math.sin(phase * 1.498) + 0.3 * math.sin(phase * 3.01)))
        out.append(0.75 * s * min(1, t / 0.25) * min(1, (3.2 - t) / 1.2))
    return out
save("horn", horn())
def beam():
    rng, low, phase, out = random.Random(11), 0.0, 0.0, []
    for i in range(int(RATE * 0.6)):
        t = i / RATE
        phase += 2 * math.pi * (300 + 1500 * (t / 0.6) ** 2) / RATE
        low += 0.4 * (rng.uniform(-1, 1) - low)
        out.append((0.4 * math.sin(phase) + 0.35 * low) * min(1, t / 0.02) * min(1, (0.6 - t) / 0.06))
    return out
save("beam", beam())
