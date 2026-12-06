"""Render Wry's HD takes at natural pitch, giving each dry aside a beat."""
import hashlib
import re

import numpy as np
import soundfile as sf

from custom_story_voice import RUMBLE_FILTER, publish
from scipy.signal import sosfilt


def transcript_words(voice, text):
    return voice.words(text.replace("'", "").replace("-", " "))


def sentence_take(models, voice, prompt, sentence, seed):
    heard = ""
    for attempt in range(12):
        duration = max(.65, len(sentence.split()) / 3.1 + .15) if attempt >= 4 else None
        audio = models.speak(prompt, sentence, 1, True, (seed + attempt) % 2**31, duration=duration)[0]
        audio = sosfilt(RUMBLE_FILTER, audio).astype(np.float32)
        start, end = voice.active_span(audio, 24000)
        audio = audio[max(0, start - 480):end + 1080].copy()
        if len(audio) < 2400:
            continue
        heard, timings = models.hear(audio, 24000, timestamps=True)
        if transcript_words(voice, heard) != transcript_words(voice, sentence) and voice.text_match(sentence, heard) < .97:
            continue
        if voice.artefacts(audio, 24000, timings, sentence):
            continue
        if len(sentence.split()) >= 4 and len(sentence.split()) / (len(audio) / 24000) > 3.9:
            continue
        audio[:120] *= np.linspace(0, 1, 120)
        audio[-120:] *= np.linspace(1, 0, 120)
        return audio
    raise ValueError(f"No clean take for {sentence!r} (last transcript {heard!r})")


def render(models, voice, mastering, master, folder, prompt, scripts, force, recheck, only):
    for (kind, slot), text in scripts.items():
        if only and only != f"109:{kind}:{slot}":
            continue
        if kind == "day":
            name = slot.zfill(2) + "_gen.wav"
        elif kind == "battle":
            name = slot + ".wav"
        elif (kind, slot) == ("rel", "2"):
            name = "02 no clear shot_gen.wav"
        else:
            continue
        path = folder / "hd" / kind / name
        sentences = re.split(r"(?<=[.!?])\s+", text.strip('"'))
        if path.exists() and not force:
            if not recheck:
                continue
            existing, rate = sf.read(path, dtype="float32")
            heard, timings = models.hear(existing, rate, timestamps=True)
            # Authored sentence joins contain digital silence between the takes.
            quiet = np.flatnonzero(np.diff(np.r_[False, existing == 0, False])).reshape(-1, 2)
            pauses = sum(end - start >= .17 * rate for start, end in quiet if start and end < len(existing))
            if (pauses >= len(sentences) - 1 and voice.text_match(text.strip('"'), heard) >= .97
                    and not voice.artefacts(existing, rate, timings, text)):
                continue
        parts = []
        for i, sentence in enumerate(sentences):
            seed = int.from_bytes(hashlib.sha256(f"Wry/{kind}/{slot}/{i}".encode()).digest()[:4], "little")
            take = sentence_take(models, voice, prompt, sentence, seed)
            if i:
                # The evacuation order needs a shorter breath than a punchline.
                pause = .18 if (kind, slot) == ("day", "28") else .28 + .03 * (int(slot) % 4 if slot.isdecimal() else 1)
                parts.append(np.zeros(round(pause * 24000)))
            parts.append(take)
        audio = np.concatenate(parts)
        cue = (kind, slot if kind == "battle" else int(slot))
        target = master.targets.get(cue, master.defaults["day"])[0]
        db = mastering.measure(audio, 24000)[0]
        audio *= min(10 ** ((target - db) / 20), .975 / np.max(np.abs(audio)))
        publish(path, audio)
        print(f"{kind}/{name}: {text}", flush=True)
