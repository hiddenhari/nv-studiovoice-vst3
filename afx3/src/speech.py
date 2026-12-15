"""Paced, file-only Studio Voice test. Python 3.10+, no audio devices."""
from array import array
import argparse
import base64
import io
import math
from pathlib import Path
import struct
import subprocess
import time
import threading
import wave

FRAME = 480
RATE = 48000
TAIL = RATE // 2
REPLY = struct.Struct("<d480f")


def read_pcm(path):
    with wave.open(str(path), "rb") as w:
        n = w.getnframes()
        if (w.getnchannels(), w.getframerate(), w.getsampwidth()) != (1, RATE, 2):
            raise ValueError("Use mono 48000 Hz PCM16 WAV")
        if not RATE <= n <= 60 * RATE:
            raise ValueError("Expected 1 to 60 seconds of speech")
        data = array("h", w.readframes(n))
        if len(data) != n or not any(data):
            raise ValueError("Truncated or silent input")
        return array("f", (x / 32768 for x in data))


def wav(samples, channels=1):
    buf = io.BytesIO()
    with wave.open(buf, "wb") as w:
        w.setparams((channels, 2, RATE, 0, "NONE", ""))
        w.writeframes(array("h", (max(-32768, min(32767, round(x * 32768)))
                                  for x in samples)).tobytes())
    return buf.getvalue()


def comparison(folder, x, y, lag):
    aligned = y[lag:lag+len(x)]
    (folder/"input.wav").write_bytes(wav(x))
    (folder/"output.wav").write_bytes(wav(aligned))
    pair = wav((v for ab in zip(x, aligned) for v in ab), 2)
    template = Path(__file__).with_name("compare.html").read_text(encoding="utf8")
    page = template.replace("OFFSET_MS", str(lag//48))
    (folder/"compare.html").write_text(
        page.replace("PAIR_DATA", base64.b64encode(pair).decode()), encoding="utf8")


def envelope(x):
    return [math.sqrt(sum(v*v for v in x[i:i+48]) / 48)
            for i in range(0, len(x)-47, 48)]


def estimate(x, y):
    # Find the speech energy envelope peak first; phase can change after enhancement.
    a, b = envelope(x), envelope(y)
    mean = sum(a) / len(a)
    a = [v - mean for v in a]
    norm = sum(v*v for v in a)
    def score(k):
        z = b[k:k+len(a)]
        power = sum(v*v for v in z) - sum(z)**2 / len(z)
        return sum(u*v for u,v in zip(a,z)) / math.sqrt(max(norm*power, 1e-30))
    peak, ms = max((score(k), k) for k in range(TAIL//48+1))
    if peak < .5 or ms == TAIL//48:
        raise ValueError(f"Unreliable speech offset: {ms} ms, correlation={peak:.3f}")
    return ms*48, peak


def report(label, values):
    v = sorted(values)
    print(f"{label} ms: p50={v[len(v)//2]:.3f} p95={v[math.ceil(.95*len(v))-1]:.3f}"
          f" p99={v[math.ceil(.99*len(v))-1]:.3f}"
          f" max={v[-1]:.3f} over_10ms={sum(t>10 for t in v)}/{len(v)}")


def stream(p, x, launch):
    if p.stdout.read(7) != b"VOICE1\n":
        raise RuntimeError("Worker handshake failed")
    print(f"Launch through warmup ms={(time.perf_counter()-launch)*1000:.2f}")
    padded = x + array("f", [0]) * (TAIL + (-len(x)) % FRAME)
    y, gpu, trips, ready = array("f"), [], [], []
    start = time.perf_counter()
    for i in range(0, len(padded), FRAME):
        due = start + i/RATE
        time.sleep(max(0, due - time.perf_counter()))
        sent = time.perf_counter()
        p.stdin.write(padded[i:i+FRAME].tobytes())
        p.stdin.flush()
        reply = p.stdout.read(REPLY.size)
        now = time.perf_counter()
        if len(reply) != REPLY.size:
            raise RuntimeError("Short worker response")
        elapsed, *frame = REPLY.unpack(reply)
        y.extend(frame)
        gpu.append(elapsed)
        trips.append((now-sent)*1000)
        ready.append((now-due)*1000)
    p.stdin.close()
    if p.wait(timeout=10):
        raise RuntimeError("Worker failed at shutdown")
    report("Run", gpu)
    report("Pipe round trip", trips)
    report("Ready after scheduled send", ready)
    return y


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path)
    parser.add_argument("directory", type=Path, help="New output folder")
    parser.add_argument("--probe", default="build-release/bin/voice_probe.exe")
    parser.add_argument("--afx", default="external/afx")
    args = parser.parse_args()
    x = read_pcm(args.input)
    args.directory.mkdir(parents=True)
    launch = time.perf_counter()
    with subprocess.Popen([args.probe, args.afx, "--worker"], stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE) as p:
        watchdog = threading.Timer(60 + len(x)/RATE, p.kill)
        watchdog.start()
        try:
            y = stream(p, x, launch)
        finally:
            watchdog.cancel()
            if p.poll() is None:
                p.kill()
    print(f"Output peak={max(map(abs,y)):.4f}, clipped PCM samples={sum(abs(v)>1 for v in y)}")
    (args.directory/"raw.wav").write_bytes(wav(y))
    lag, confidence = estimate(x, y)
    print(f"Envelope offset={lag/48:.0f} ms ({lag} samples, 1 ms resolution), r={confidence:.4f}")
    comparison(args.directory, x, y, lag)


if __name__ == "__main__":
    main()
