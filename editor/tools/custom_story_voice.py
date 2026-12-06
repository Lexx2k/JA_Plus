"""Render event-directed HD dialogue using the actor's corresponding game performance."""
import hashlib
from pathlib import Path
import re

import numpy as np
import soundfile as sf
from scipy.signal import butter, resample_poly, sosfilt

RATE = 24000
RUMBLE_FILTER = butter(2, 30, fs=RATE, btype="highpass", output="sos")
STORY = {"11", "12", "20", "24"}
EXPRESSIVE = STORY | {"1", "8", "9", "10", "17", "19", "28", "29", "30"}
# Recognition, mourning and rescue have different rhythms even within a voice.
# Each profile gives its reflective pause and its rescue pause in seconds.
BEATS = {"Bold": (.33, .18), "Cool": (.38, .23), "Exacting": (.41, .26),
         "Psycho": (.43, .22), "Reserved": (.42, .30), "Tough": (.35, .22),
         "Warm": (.39, .24), "Wry": (.40, .25)}


def reference(api, stock_reference, donor, slot, shift, models):
    if donor < 60:
        audio, rate, words = stock_reference(donor, int(slot))
    else:
        folder = Path(api.numbered_voice_folder(donor))
        path = next((folder / "day").glob(f"{int(slot):02d} *.wav"))
        audio, rate = sf.read(path, dtype="float32")
        # These DG adaptations have the original actor's voice and their own script.
        words = models.hear(audio, rate)
    return models.prompt(audio, round(rate * shift), words)


def normalized(text):
    return re.sub("[^a-z0-9]", "", text.lower()).replace("alright", "allright").replace("okay", "ok")


def take(models, voice, prompt, sentences, spoken, durations, seed):
    pending = list(range(len(sentences)))
    accepted = {}
    for attempt in range(18):
        voice.torch.manual_seed((seed + attempt) % 2**31)
        # Vary timing on retries without transposing the performance.
        duration = [durations[i] * (1 + .035 * ((attempt % 5) - 2)) for i in pending]
        outputs = models.tts.generate(text=[spoken[i] for i in pending],
                                      voice_clone_prompt=[prompt] * len(pending),
                                      duration=duration, denoise=True)
        for i, out in zip(pending, outputs, strict=True):
            audio = out.squeeze().float().cpu().numpy()
            audio = sosfilt(RUMBLE_FILTER, audio).astype(np.float32)
            start, end = voice.active_span(audio, RATE)
            audio = audio[max(0, start - 480):end + 1080].copy()
            if len(audio) < 2400:
                continue
            heard, timings = models.hear(audio, RATE, timestamps=True)
            if normalized(heard) != normalized(sentences[i]):
                continue
            problems = voice.artefacts(audio, RATE, timings, sentences[i])
            if any("unclear" not in p for p in problems):
                continue
            audio[:120] *= np.linspace(0, 1, 120)
            audio[-120:] *= np.linspace(1, 0, 120)
            accepted[i] = audio
        pending = [i for i in pending if i not in accepted]
        if not pending:
            return [accepted[i] for i in range(len(sentences))]
    raise ValueError(f"No clean reading for {[sentences[i] for i in pending]}")


def record(models, voice, mastering, prompt, text, slot, style, target_db, seed_key):
    rescue = slot == "24"
    grief = slot in ("11", "12", "20")
    sentences = re.split(r"(?<=[.!?])\s+", text.strip('"'))
    spoken = sentences.copy()
    if grief:
        # A question addressed to Brenda can fall away when the merc realises she is dead.
        spoken = [re.sub(r"^Brenda[!?]$", "Brenda...", s) for s in spoken]
    elif rescue and style in {"Bold", "Warm", "Wry"}:
        spoken[0] = spoken[0].rstrip(".") + ("!" if spoken[0].endswith(".") else "")
    pace = 2.65 if grief else 3.2
    if slot in {"1", "8", "10", "19", "28"}:
        pace = 3.6
    elif slot in {"9", "30"}:
        pace = 2.85
    durations = [max(.72, .24 + max(len(s.split()), len(re.findall(r"[aeiouy]+", s.lower())) * .72) / pace)
                 for s in sentences]
    seed = int.from_bytes(hashlib.sha256(seed_key.encode()).digest()[:4], "little")
    clips = take(models, voice, prompt, sentences, spoken, durations, seed)
    if grief or rescue:
        gap = BEATS[style][int(rescue)]
    elif slot in {"1", "8", "10", "19", "28"}:
        gap = .18
    elif slot in {"9", "30"}:
        gap = .38
    else:
        gap = .28
    parts = []
    for clip in clips:
        if parts:
            parts.append(np.zeros(round(RATE * gap)))
        parts.append(clip)
    audio = np.concatenate(parts)
    db = mastering.measure(audio, RATE)[0]
    audio *= min(10 ** ((target_db - db) / 20), .975 / np.max(np.abs(audio)))
    return audio


def publish(path, audio):
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_suffix(".partial")
    sf.write(temporary, audio, RATE, format="WAV", subtype="PCM_16")
    temporary.replace(path)

def efforts(voice, folder, donor, shift, force):
    for name, entry in (("attack", "ATT.8"), ("hit", "HIT.8"), ("die", "DIE.8")):
        path = folder / "hd" / "battle" / (name + ".wav")
        if path.exists() and not force:
            continue
        if donor < 60:
            raw = voice.read_archive(Path(voice.INSTALL) / "SNDS" / str(donor))[0][entry]
            audio, rate = voice.u8_float(np.frombuffer(raw, np.uint8)), 11025
        else:
            source = Path(voice.numbered_voice_folder(donor)) / "battle" / (name + ".wav")
            audio, rate = sf.read(source, dtype="float32")
        rate = round(rate * shift)
        divisor = int(np.gcd(RATE, rate))
        publish(path, np.clip(resample_poly(audio, RATE // divisor, rate // divisor), -.995, .995))


def render_hd(models, voice, mastering, master, folder, scripts, cast, neutral_prompt, stock_reference,
              force, recheck, only):
    ident, donor, _, shift = cast
    if not only:
        efforts(voice, folder, donor, shift, force)
    for (kind, slot), text in scripts.items():
        if only and only != f"{ident}:{kind}:{slot}":
            continue
        if kind == "day":
            name = f"{int(slot):02d}_gen.wav"
        elif kind == "battle":
            name = slot + ".wav"
        elif (kind, slot) == ("rel", "2"):
            name = "02 no clear shot_gen.wav"
        else:
            continue
        path = folder / "hd" / kind / name
        if path.exists() and not force:
            if not recheck:
                continue
            existing, rate = sf.read(path, dtype="float32")
            heard, timings = models.hear(existing, rate, timestamps=True)
            if normalized(heard) == normalized(text) and not voice.artefacts(existing, rate, timings, text):
                continue
        expressive = kind == "day" and slot in EXPRESSIVE
        prompt = reference(voice, stock_reference, donor, slot, shift, models) if expressive else neutral_prompt
        key = (kind, slot if kind == "battle" else int(slot))
        target = master.targets.get(key, master.defaults["day"])[0]
        if kind == "day" and slot in {"11", "12", "20"}:
            target -= 1.4
        label = f"{folder.parent.name}/{folder.name}/hd/{kind}/{name}"
        audio = record(models, voice, mastering, prompt, text, slot, folder.name, target, label)
        publish(path, audio)
        print(f"{label}: {text}", flush=True)
