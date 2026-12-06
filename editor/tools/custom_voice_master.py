"""Match creator dialogue to the shipped JA1 mix at its native playback rates."""
from collections import defaultdict
from pathlib import Path
import re

import numpy as np
from scipy.signal import firwin2, fftconvolve

# Broad corrections in dB at 140, 500, 1300, 2800, 5100 and 8300 Hz.
# Calibrated from median field-line spectra of the dry casts, JA1 and DG.
CURVES = {
    99: (1, 0, 3.5, 4.5, 1, .5),
    100: (-3, 0, 1, 2, 2, 0),
    101: (-2, 0, 2, 4, -1.5, 1),
    102: (1, 0, 1, 4, 4, 3),
    103: (-6.5, 0, 4, 7, 2, 0),
    104: (-4, 0, 0, 6, 1, -2),
    105: (-2, 0, 2, 3, 1, 0),
    106: (-3, 0, 2, 4, 1, -1),
    107: (-2, 0, 2, 3, 1, 0),
    108: (-2, 0, 2, 3, 0, -1),
    109: (-3, 0, 1, 3, 1, -1),
    110: (-2, 0, 2, 4, 1, 0),
    111: (-1, 0, 2, 3, 0, -1),
    112: (-2, 0, 2, 3, 1, 0),
    113: (-2, 0, 2, 3, 0, 0),
    114: (-3, 0, 2, 3, 1, -1),
}
BATTLE = {"ok": "OK.8", "good": "GOOD.VOC", "bad": "BAD.VOC",
          "nothing": "NOTHING.VOC", "empty": "EMPTY.VOC", "hmm": "HMM.VOC"}


def measure(x, rate):
    hop = rate // 100
    frames = x[:len(x) // hop * hop].reshape(-1, hop)
    if not len(frames):
        return None
    power = (frames ** 2).mean(axis=1)
    active = np.flatnonzero(power > max(power.max() * .003, 1e-6))
    if not len(active):
        return None
    start, end = active[0] * hop, (active[-1] + 1) * hop
    db = 10 * np.log10(np.mean(x[start:end] ** 2))
    return db, start / rate, (len(x) - end) / rate


def stock_cues(api, ids):
    clips = defaultdict(list)
    for donor in ids:
        for kind in ("aim", "day", "pst"):
            archive, _ = api.read_archive(Path(api.DISC) / kind.upper() / str(donor))
            for name, data in archive.items():
                m = re.fullmatch(rf"{donor}{kind.upper()}(\d+)\.8", name)
                if m:
                    value = measure(api.u8_float(np.frombuffer(data, np.uint8)), api.RATE)
                    if value is not None:
                        clips[kind, int(m[1])].append(value)
        archive, _ = api.read_archive(Path(api.INSTALL) / "SNDS" / str(donor))
        for slot, name in BATTLE.items():
            if name not in archive:
                continue
            data = archive[name]
            if name.endswith(".VOC"):
                x, rate = api.voc_samples(data)
            else:
                x, rate = api.u8_float(np.frombuffer(data, np.uint8)), 11025
            value = measure(x, rate)
            if value is not None:
                clips["battle", slot].append(value)
    return clips


class Master:
    def __init__(self, api, ident, donor, stock):
        self.filters = {}
        for rate in (11025, 22050):
            nyquist = rate / 2
            centers = [140, 500, 1300, 2800, 5100, 8300]
            freq = [0, *(f for f in centers if f < nyquist), nyquist]
            gains = np.interp(freq, centers, CURVES[ident])
            self.filters[rate] = firwin2(129, freq, 10 ** (gains / 20), fs=rate)
        own = {}
        if donor < 60:
            own = {cue: v[0] for cue, v in stock_cues(api, [donor]).items()}
        else:
            for kind in ("aim", "day", "pst", "battle"):
                for path in (Path(api.VOICES) / str(donor) / kind).glob("*.wav"):
                    if "_gen" in path.stem:
                        continue
                    m = re.match(r"(\d+) ", path.stem)
                    if not m and kind != "battle":
                        continue
                    slot = path.stem if kind == "battle" else int(m[1])
                    value = measure(*api.read_u8_wav(path))
                    if value is not None:
                        own[kind, slot] = value
        self.targets = {}
        for cue, values in stock.items():
            target = np.median(values, axis=0)
            if cue in own:
                target = .65 * target + .35 * np.clip(own[cue], target - [4,.06,.1], target + [4,.06,.1])
            self.targets[cue] = target
        self.defaults = {kind: np.median([v for (k, _), v in self.targets.items() if k == kind], axis=0)
                         for kind in ("aim", "day", "pst", "battle")}

    def apply(self, pcm, rate, kind, slot):
        target, lead, tail = self.targets.get((kind, slot), self.defaults[kind])
        x = fftconvolve((pcm.astype(float) - 128) / 128, self.filters[rate], mode="same")
        loudness, start, end = measure(x, rate)
        # Keep transients below digital clipping with a soft knee. Measure
        # after limiting so loud cues keep their place in the original mix.
        gain = 10 ** ((target - loudness) / 20)
        for _ in range(4):
            y = x * gain
            mag = np.abs(y)
            y = np.sign(y) * (np.minimum(mag, .76) + .225 * np.tanh(np.maximum(mag - .76, 0) / .225))
            measured = measure(y, rate)[0]
            gain *= 10 ** ((target - measured) / 20)
        # Match the cue's air without hard-cutting a quiet onset or release.
        before = round(rate * (np.clip(lead, .01, .12) - start))
        after = round(rate * (np.clip(tail, .03, .24) - end))
        y = y[max(0, -before):len(y) + min(0, after)]
        fade = min(len(y) // 2, round(.005 * rate))
        if fade:
            y[:fade] *= np.linspace(0, 1, fade)
            y[-fade:] *= np.linspace(1, 0, fade)
        y = np.pad(y, (max(0, before), max(0, after)))
        return np.clip(np.rint(128 + 128 * y), 0, 255).astype(np.uint8)
