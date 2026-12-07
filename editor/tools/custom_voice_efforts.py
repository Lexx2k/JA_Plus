"""Stock pain and death performances for the custom mercs."""
from math import gcd
from pathlib import Path

import numpy as np
import soundfile as sf
from scipy.signal import resample_poly


# Relative playback rate for the stock actor's pain and death performances.
HURT_TONE = {
    "female/Bold": 1.0353,
    "female/Cool": 0.9659,
    "female/Exacting": 0.9659,
    "female/Psycho": 1.0,
    "female/Reserved": 0.9659,
    "female/Tough": 1.0,
    "female/Warm": 1.0353,
    "female/Wry": 0.9659,
    "male/Bold": 1.0353,
    "male/Cool": 1.0,
    "male/Exacting": 0.9659,
    "male/Psycho": 0.9792,
    "male/Reserved": 0.9659,
    "male/Tough": 0.9659,
    "male/Warm": 0.9659,
    "male/Wry": 0.9659,
}


def original_effort(voice, donor, name, rate_ratio):
    """Decode a stock effort at the requested rate for playback or use as a guide."""
    if donor < 60:
        entry = {"attack": "ATT.8", "hit": "HIT.8", "die": "DIE.8"}[name]
        data = voice.read_archive(Path(voice.INSTALL) / "SNDS" / str(donor))[0][entry]
        audio = voice.u8_float(np.frombuffer(data, np.uint8))
        rate = 11025
    else:
        path = Path(voice.numbered_voice_folder(donor)) / "battle" / (name + ".wav")
        audio, rate = sf.read(path, dtype="float32")
    rate = round(rate * rate_ratio)
    divisor = gcd(24000, rate)
    audio = resample_poly(audio, 24000 // divisor, rate // divisor)
    return audio * min(1., .965 / max(np.max(np.abs(audio)), 1e-8))
