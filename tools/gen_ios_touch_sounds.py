#!/usr/bin/env python3
"""Generate crisp, airy iOS-inspired 16 kHz mono int16 PCM touch sounds for Metalio S31.

Tuned specifically for a small enclosed e-reader speaker:
  - High-passed around 700-1000 Hz to remove boxy/muffled low end.
  - Low-passed at 6800-7200 Hz (safely under 8 kHz Nyquist) to preserve crisp air & sparkle.
  - Bright ceramic/glass fundamentals with sharp transients and fast, clean decays.
"""

from __future__ import annotations

import argparse
import math
import pathlib
import random
import struct
import wave

SR = 16000


def biquad_filter(samples: list[float], ftype: str, freq_hz: float, q: float) -> list[float]:
    w0 = 2.0 * math.pi * freq_hz / SR
    alpha = math.sin(w0) / (2.0 * q)
    cos_w0 = math.cos(w0)
    if ftype == "bp":
        b0, b1, b2 = alpha, 0.0, -alpha
    elif ftype == "lp":
        b0 = (1.0 - cos_w0) * 0.5
        b1 = 1.0 - cos_w0
        b2 = b0
    elif ftype == "hp":
        b0 = (1.0 + cos_w0) * 0.5
        b1 = -(1.0 + cos_w0)
        b2 = b0
    else:
        raise ValueError(ftype)
    a0 = 1.0 + alpha
    a1 = -2.0 * cos_w0
    a2 = 1.0 - alpha
    b0 /= a0
    b1 /= a0
    b2 /= a0
    a1 /= a0
    a2 /= a0
    x1 = x2 = y1 = y2 = 0.0
    out: list[float] = []
    for x0 in samples:
        y0 = b0 * x0 + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2
        x2, x1 = x1, x0
        y2, y1 = y1, y0
        out.append(y0)
    return out


def add_glass_blip(
    buf: list[float],
    start_ms: float,
    dur_ms: float,
    f_start: float,
    f_end: float,
    glide_ms: float,
    tau_ms: float,
    amp: float,
    attack_ms: float = 0.4,
    h2: float = 0.0,
    h3: float = 0.0,
    bell_ratio: float = 0.0,
    bell_amp: float = 0.0,
    bell_tau_ms: float = 4.0,
) -> None:
    s0 = int(round(start_ms * SR / 1000.0))
    n = int(round(dur_ms * SR / 1000.0))
    phase = 0.0
    bphase = 0.0
    for i in range(n):
        idx = s0 + i
        if idx >= len(buf):
            break
        t_ms = i * 1000.0 / SR
        freq = f_end + (f_start - f_end) * math.exp(-t_ms / glide_ms)
        phase += 2.0 * math.pi * freq / SR
        atk = 0.5 * (1.0 - math.cos(math.pi * min(1.0, t_ms / attack_ms)))
        env = atk * math.exp(-t_ms / tau_ms)
        rem_ms = (n - 1 - i) * 1000.0 / SR
        if rem_ms < 2.2:
            env *= 0.5 * (1.0 - math.cos(math.pi * rem_ms / 2.2))
        sig = math.sin(phase)
        if h2 and 2.0 * freq < 7600.0:
            sig += h2 * math.sin(2.0 * phase) * math.exp(-t_ms / (tau_ms * 0.72))
        if h3 and 3.0 * freq < 7600.0:
            sig += h3 * math.sin(3.0 * phase) * math.exp(-t_ms / (tau_ms * 0.50))
        if bell_amp and bell_ratio * freq < 7600.0:
            bphase += 2.0 * math.pi * (freq * bell_ratio) / SR
            sig += bell_amp * math.sin(bphase) * math.exp(-t_ms / bell_tau_ms)
        buf[idx] += amp * env * sig


def add_crisp_tick(
    buf: list[float],
    start_ms: float,
    dur_ms: float,
    center_hz: float,
    q: float,
    tau_ms: float,
    amp: float,
    seed: int,
) -> None:
    s0 = int(round(start_ms * SR / 1000.0))
    n = int(round(dur_ms * SR / 1000.0))
    rng = random.Random(seed)
    noise = [rng.uniform(-1.0, 1.0) for _ in range(n)]
    filt = biquad_filter(noise, "bp", center_hz, q)
    peak = max((abs(v) for v in filt), default=1.0) or 1.0
    for i, v in enumerate(filt):
        idx = s0 + i
        if idx >= len(buf):
            break
        t_ms = i * 1000.0 / SR
        atk = 0.5 * (1.0 - math.cos(math.pi * min(1.0, t_ms / 0.22)))
        env = atk * math.exp(-t_ms / tau_ms)
        rem_ms = (n - 1 - i) * 1000.0 / SR
        if rem_ms < 1.0:
            env *= 0.5 * (1.0 - math.cos(math.pi * rem_ms / 1.0))
        buf[idx] += amp * env * (v / peak)


def finalize(buf: list[float], target_peak: float, hp_hz: float, lp_hz: float = 7200.0) -> list[int]:
    # Carve boxy lows first, then cap right under Nyquist to keep maximum crystalline air.
    shaped = biquad_filter(buf, "hp", hp_hz, 0.707)
    shaped = biquad_filter(shaped, "lp", lp_hz, 0.707)
    mean = sum(shaped) / len(shaped)
    shaped = [v - mean for v in shaped]
    in_n = int(round(0.35 * SR / 1000.0))
    out_n = int(round(2.0 * SR / 1000.0))
    for i in range(min(in_n, len(shaped))):
        shaped[i] *= 0.5 * (1.0 - math.cos(math.pi * i / max(1, in_n)))
    for i in range(min(out_n, len(shaped))):
        k = len(shaped) - 1 - i
        shaped[k] *= 0.5 * (1.0 - math.cos(math.pi * i / max(1, out_n)))
    peak = max((abs(v) for v in shaped), default=1.0) or 1.0
    scale = (target_peak * 32767.0) / peak
    out = [max(-32767, min(32767, int(round(v * scale)))) for v in shaped]
    out[0] = 0
    out[-1] = 0
    return out


def make_buf(ms: int) -> list[float]:
    return [0.0] * (ms * SR // 1000)


def synth_icon() -> list[int]:
    # Airy ceramic/glass tap: bright, transparent, clean snap.
    b = make_buf(30)
    add_glass_blip(b, 0.0, 28.0, 1980.0, 1560.0, 3.2, 7.6, 1.0, attack_ms=0.35, h2=0.22, h3=0.06,
                   bell_ratio=2.72, bell_amp=0.14, bell_tau_ms=4.2)
    add_crisp_tick(b, 0.0, 6.0, 4400.0, 2.0, 1.15, 0.48, seed=111)
    return finalize(b, target_peak=0.30, hp_hz=850.0, lp_hz=7100.0)


def synth_key() -> list[int]:
    # Ultra-crisp iOS glass key tick: razor clean, zero boxiness, zero tail.
    b = make_buf(18)
    add_glass_blip(b, 0.0, 16.0, 2350.0, 1280.0, 2.2, 3.8, 0.90, attack_ms=0.25, h2=0.18)
    add_crisp_tick(b, 0.0, 5.0, 4900.0, 1.9, 0.95, 0.65, seed=212)
    return finalize(b, target_peak=0.31, hp_hz=950.0, lp_hz=7200.0)


def synth_candidate() -> list[int]:
    # Sparkling picker detent: lighter and clearer than ICON.
    b = make_buf(24)
    add_glass_blip(b, 0.0, 22.0, 2580.0, 1960.0, 2.6, 5.6, 0.92, attack_ms=0.30, h2=0.20,
                   bell_ratio=2.1, bell_amp=0.10, bell_tau_ms=3.0)
    add_crisp_tick(b, 0.0, 5.0, 5400.0, 2.2, 0.90, 0.46, seed=313)
    return finalize(b, target_peak=0.28, hp_hz=1000.0, lp_hz=7200.0)


def synth_delete() -> list[int]:
    # Crisp lower wood-ceramic backspace: clearly distinct from KEY, never muddy.
    b = make_buf(24)
    add_glass_blip(b, 0.0, 22.0, 1360.0, 880.0, 3.0, 5.8, 1.0, attack_ms=0.35, h2=0.22, h3=0.06)
    add_crisp_tick(b, 0.0, 6.0, 3200.0, 1.8, 1.25, 0.50, seed=414)
    return finalize(b, target_peak=0.29, hp_hz=700.0, lp_hz=6800.0)


def synth_on() -> list[int]:
    # Crisp uplifting switch ON: glassy latch click + bright pure-fourth chime (E6 -> A6).
    b = make_buf(52)
    add_crisp_tick(b, 0.0, 5.0, 4600.0, 2.1, 0.95, 0.40, seed=515)
    add_glass_blip(b, 3.0, 25.0, 1345.0, 1319.0, 3.0, 8.8, 0.78, attack_ms=0.5, h2=0.22, h3=0.06)
    add_glass_blip(b, 17.0, 34.0, 1795.0, 1760.0, 3.2, 11.2, 1.0, attack_ms=0.5, h2=0.20, h3=0.05)
    add_crisp_tick(b, 17.0, 4.5, 5200.0, 2.3, 0.85, 0.24, seed=516)
    return finalize(b, target_peak=0.32, hp_hz=900.0, lp_hz=7200.0)


def synth_off() -> list[int]:
    # Crisp gentle switch OFF: mirror settling crystal drop (G6 -> D6).
    b = make_buf(46)
    add_crisp_tick(b, 0.0, 4.5, 3900.0, 2.0, 0.95, 0.34, seed=616)
    add_glass_blip(b, 3.0, 22.0, 1595.0, 1568.0, 3.0, 7.6, 0.74, attack_ms=0.5, h2=0.18, h3=0.05)
    add_glass_blip(b, 16.0, 29.0, 1198.0, 1175.0, 3.0, 9.6, 0.92, attack_ms=0.55, h2=0.18, h3=0.04)
    return finalize(b, target_peak=0.29, hp_hz=850.0, lp_hz=7000.0)


def synth_confirm() -> list[int]:
    # Airy crystal fifth chime (C6 -> G6): sparkling, singing, clean fade.
    b = make_buf(108)
    add_glass_blip(b, 0.0, 56.0, 1068.0, 1047.0, 3.5, 19.0, 0.76, attack_ms=0.7, h2=0.22, h3=0.07,
                   bell_ratio=2.76, bell_amp=0.09, bell_tau_ms=7.0)
    add_crisp_tick(b, 0.0, 4.5, 4600.0, 2.3, 0.90, 0.22, seed=717)
    add_glass_blip(b, 42.0, 64.0, 1598.0, 1568.0, 3.8, 22.0, 1.0, attack_ms=0.75, h2=0.20, h3=0.06,
                   bell_ratio=2.76, bell_amp=0.08, bell_tau_ms=7.5)
    add_crisp_tick(b, 42.0, 4.5, 5200.0, 2.4, 0.85, 0.20, seed=718)
    return finalize(b, target_peak=0.34, hp_hz=800.0, lp_hz=7200.0)


def write_wav(path: pathlib.Path, samples: list[int]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(path), "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(SR)
        wf.writeframes(struct.pack(f"<{len(samples)}h", *samples))


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument(
        "--out",
        type=pathlib.Path,
        default=pathlib.Path(__file__).resolve().parent.parent / "components/metalio_hw/metalio_touch_sounds.pcm",
    )
    ap.add_argument("--preview-dir", type=pathlib.Path, default=None)
    ap.add_argument("--orig-pcm", type=pathlib.Path, default=None)
    args = ap.parse_args()

    items = [
        ("ICON", synth_icon()),
        ("KEY", synth_key()),
        ("CANDIDATE", synth_candidate()),
        ("DELETE", synth_delete()),
        ("ON", synth_on()),
        ("OFF", synth_off()),
        ("CONFIRM", synth_confirm()),
    ]

    pcm: list[int] = []
    offsets = [0]
    for name, seg in items:
        assert len(seg) % 16 == 0, f"{name} length not 1ms aligned"
        assert seg[0] == 0 and seg[-1] == 0, f"{name} endpoints must be zero"
        peak = max(abs(x) for x in seg)
        rms = math.sqrt(sum(x * x for x in seg) / len(seg))
        dc = sum(seg) / len(seg)
        pcm.extend(seg)
        offsets.append(len(pcm))
        print(f"  {name:10s}: {len(seg):4d} samp ({len(seg)/16:5.1f} ms) peak={peak:5d} ({peak/32767:.3f}) rms={rms:6.1f} ({rms/32767:.3f}) dc={dc:+.2f}")

    args.out.write_bytes(struct.pack(f"<{len(pcm)}h", *pcm))
    print(f"offsets[] = {{{', '.join(str(x) for x in offsets)}}};")
    print(f"Wrote {args.out} ({len(pcm) * 2} bytes, {len(pcm)} samples, {len(pcm)/16:.1f} ms)")

    if args.preview_dir:
        gap = [0] * (SR // 2)
        reel: list[int] = []
        for idx, (name, seg) in enumerate(items):
            write_wav(args.preview_dir / f"ios_{idx}_{name.lower()}.wav", seg)
            reel.extend(seg)
            reel.extend(gap)
        write_wav(args.preview_dir / "ios_touch_sounds_reel.wav", reel)
        if args.orig_pcm and args.orig_pcm.is_file():
            raw = args.orig_pcm.read_bytes()
            orig_s = list(struct.unpack(f"<{len(raw)//2}h", raw))
            orig_off = [0, 816, 1200, 1968, 2576, 3616, 4624, 6512]
            orig_reel: list[int] = []
            for idx in range(7):
                orig_reel.extend(orig_s[orig_off[idx]:orig_off[idx + 1]])
                orig_reel.extend(gap)
            write_wav(args.preview_dir / "orig_touch_sounds_reel.wav", orig_reel)
        print(f"Wrote preview WAVs to {args.preview_dir}")


if __name__ == "__main__":
    main()
