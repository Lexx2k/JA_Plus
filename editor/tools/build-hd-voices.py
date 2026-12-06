"""Build the optional character voice pack with the local VoiceStudio runtime.

The GOG install supplies EDT, SNDS and the extracted disc supplies the speech archives.
Every voice set keeps its HD recordings in its own hd folder. The index uses the legacy
sample's byte count and first 16 KiB, so the game can retain its original speech
archives, volume controls, completion handling and subtitle scripts.
"""
from argparse import ArgumentParser
from collections import Counter, defaultdict
from dataclasses import dataclass
from functools import lru_cache
from math import gcd
from pathlib import Path
from xml.etree import ElementTree
from voice_stringtable import read_voice_table, voice_cues
import json
import hashlib
from itertools import chain
import re
import runpy
import struct
import sys
import wave


RATE = 24000
ROOT = Path(__file__).resolve().parents[2]
DATA = ROOT / "game/data"
INDEX = Path("voices/hd-index.tsv")
KINDS = {"AIM": 14, "DAY": 33, "PST": 15}
STORIES = {"BRE": "brenda", "JAC": "jack", "QST": "jack", "SAN": "santino", "NAT": "natives"}
BATTLE_WORDS = {
    "OK": "Okay.", "GOOD": "Good!", "BAD": "Bad!", "NOTHING": "Nothing.",
    "EMPTY": "Empty!", "HMM": "Hmm.", "HUH": "Huh?", "NOROOM": "No room.",
}


@dataclass
class Clip:
    path: str
    speaker: str
    pcm: bytes
    rate: int
    text: str = ""
    original: bool = True
    nonverbal: bool = False
    entry: str = ""
    buffered_key: str = ""
    custom: bool = False


def fingerprint(pcm):
    result = 14695981039346656037
    for value in pcm[:16384] + len(pcm).to_bytes(4, "little"):
        result = ((result ^ value) * 1099511628211) & 0xffffffffffffffff
    return f"{result:016x}"


def archive(path):
    data = path.read_bytes()
    if len(data) < 32:
        return
    count = struct.unpack_from("<I", data, 20)[0]
    if not 1 <= count <= min(256, len(data) // 32):
        return
    for at in range(32, count * 32, 32):
        name, offset, length = struct.unpack_from("<16sII", data, at)
        if name and offset >= count * 32 and length and offset + length <= len(data):
            yield name.split(b"\0")[0].decode("latin1").upper(), data[offset:offset + length]


def legacy_audio(name, data, rate):
    if name.endswith(".8"):
        return data, rate
    if not name.endswith(".VOC") or not data.startswith(b"Creative Voice File") or len(data) < 26:
        return b"", rate
    at = int.from_bytes(data[20:22], "little")
    while 0 < at + 4 <= len(data) and data[at]:
        kind, length = data[at], int.from_bytes(data[at + 1:at + 4], "little")
        body = data[at + 4:at + 4 + length]
        if len(body) != length:
            break
        if kind == 1 and length > 2 and body[1] == 0:
            return body[2:], 1000000 // (256 - body[0])
        if kind == 9 and length > 12 and body[4:8] == b"\x08\x01\x00\x00":
            return body[12:], int.from_bytes(body[:4], "little")
        at += 4 + length
    return b"", rate


def line_text(table, index):
    data = table[index * 200:(index + 1) * 200].split(b"\0")[0]
    return bytes(value if value == 32 else value - 1 for value in data).decode("latin1").strip(' "').replace("±", "")


def slug(value):
    return re.sub(r"[^a-z0-9_-]+", "-", value.lower()).strip("-")


def stock_clips(install, disc, names):
    for kind in [*KINDS, "NAMES", "SNDS", *STORIES]:
        table = install / f"EDT/{kind}QUOTE.EDT"
        text_table = table.read_bytes() if table.is_file() else b""
        directory = (install if kind == "SNDS" else disc) / kind
        if not directory.is_dir():
            raise FileNotFoundError(directory)
        for source in sorted(directory.iterdir()):
            if not source.is_file():
                continue
            speaker = STORIES[kind] if kind in STORIES else f"merc-{int(source.name):02}"
            folder = speaker if kind in STORIES else str(int(source.name))
            default_rate = 11025 if kind == "SNDS" else 22050
            for name, data in archive(source):
                pcm, rate = legacy_audio(name, data, default_rate)
                if len(pcm) < 32 or not 8000 <= rate <= 48000:
                    continue
                stem = name.split(".")[0]
                text = ""
                match = re.search(rf"{kind}(\d+)([AB])?$", stem)
                if match and text_table and not match[2]:
                    row = int(match[1])
                    if kind in KINDS:
                        row += int(source.name) * KINDS[kind]
                    text = line_text(text_table, row)
                elif stem.isdecimal() and kind == "NAMES" and int(stem) < len(names):
                    text = names[int(stem)]
                elif kind in {"NAMES", "SNDS"}:
                    text = BATTLE_WORDS.get(stem, "")
                if "MEMBER" in text or speaker in {"natives", "merc-18"}:
                    text = ""  # Use the actually recorded words, in the original language.
                # The native name loader submits the VOC from byte 33, excluding its last byte.
                buffered_key = fingerprint(data[33:-1]) if kind == "NAMES" and name.endswith(".VOC") else ""
                yield Clip(f"voices/{folder}/hd/{kind.lower()}/{slug(stem)}.ogg", speaker, pcm, rate, text,
                           nonverbal=kind == "SNDS" and stem in {"ATT", "HIT", "DIE"}, entry=name,
                           buffered_key=buffered_key)


def wav_bytes(path):
    with wave.open(str(path), "rb") as f:
        if f.getsampwidth() == f.getnchannels() == 1:
            return f.readframes(f.getnframes()), f.getframerate()
    return b"", 0


@lru_cache
def voice_texts(folder):
    return {cue: text.strip(' "') for cue, text in voice_cues(read_voice_table(folder)).items()}


def loose_clips(data_dir, names):
    for path in sorted((data_dir / "voices").rglob("*.wav")):
        parts = path.relative_to(data_dir / "voices").parts
        if "hd" in parts or "generated-alt" in parts or not (parts[0].isdecimal() or parts[0] == "custom"):
            continue
        custom = parts[0] == "custom"
        if custom and (len(parts) != 5 or parts[1] not in {"male", "female"}):
            continue
        speaker = "-".join(map(slug, parts[:3])) if custom else f"merc-{int(parts[0]):02}"
        kind = parts[-2]
        pcm, rate = wav_bytes(path)
        text = ""
        number = re.match(r"(\d+)([ab])?(?:\s|_|$)", path.stem, re.I)
        if number and not number[2]:
            row = int(number[1])
            if kind == "names" and row < len(names):
                text = names[row]
            else:
                text = voice_texts(path.parent.parent).get((kind, str(row)), "")
                if "MEMBER" in text:
                    text = ""
        if kind == "battle":
            text = BATTLE_WORDS.get(path.stem.upper(), "")
        if len(pcm) >= 32:
            entry = f"{parts[0]}{kind.upper()}{int(number[1])}{(number[2] or '').upper()}.8" if number and not custom and kind in {"aim", "day", "pst"} else ""
            relative = "/".join(("voices", *parts[:3], "hd", *parts[3:])) if custom else f"voices/{int(parts[0])}/hd/{slug(kind)}/{slug(path.stem)}.ogg"
            yield Clip(relative, speaker, pcm, rate, text,
                       original="_gen" not in path.stem and not custom,
                       nonverbal=kind == "battle" and path.stem in {"attack", "hit", "die"}, entry=entry,
                       buffered_key=fingerprint(pcm[1:]) if kind == "names" else "", custom=custom)
    micky = data_dir / "voices/micky"
    if (micky / "stringtable.xml").is_file():
        texts = voice_texts(micky)
        for path in sorted(micky.glob("speech/*.wav")):
            pcm, rate = wav_bytes(path)
            if len(pcm) >= 32:
                yield Clip(f"voices/micky/hd/speech/{slug(path.stem)}.ogg", "micky", pcm, rate, texts.get(("micky", path.stem), ""))
        for path in sorted(micky.glob("amounts/*.wav")):
            pcm, rate = wav_bytes(path)
            if len(pcm) >= 32:
                yield Clip(f"voices/micky/hd/amounts/{slug(path.stem)}.ogg", "micky", pcm, rate, path.stem)


def catalogue(install, disc, data_dir):
    profiles = (install / "EDT/NEWPROF.EDT").read_bytes()
    names = [profiles[at:at + 8].split(b"\0")[0].decode("latin1").strip() for at in range(0, len(profiles), 96)]
    overrides = json.loads((data_dir / "mercs.json").read_text(encoding="utf-8-sig"))
    if isinstance(overrides, dict):
        overrides = overrides.get("mercs", [])
    table_path = data_dir / "stringtable.xml"
    table = {key.get("ID"): key.findtext("English") for key in ElementTree.parse(table_path).iter("Key")} if table_path.exists() else {}
    for merc in overrides:
        if isinstance(merc, dict) and isinstance(merc.get("id"), int) and merc.get("shortName"):
            while len(names) <= merc["id"]:
                names.append("")
            names[merc["id"]] = table.get(merc["shortName"], merc["shortName"])
    result = {}
    for clip in chain(stock_clips(install, disc, names), loose_clips(data_dir, names)):
        if clip.custom:
            result["custom:" + clip.path] = clip
            continue
        key = fingerprint(clip.pcm)
        previous = result.get(key)
        if previous and previous.pcm != clip.pcm:
            key += ":" + hashlib.sha256(clip.pcm).hexdigest()
        result.setdefault(key, clip)
    return result


def voice_index_paths(clips):
    clips = {key: clip for key, clip in clips.items() if not clip.custom}
    prefixes = Counter(key.split(":")[0] for key in clips)
    entries = Counter((key.split(":")[0], clip.entry) for key, clip in clips.items())
    paths = {}
    for key, clip in sorted(clips.items()):
        prefix = key.split(":")[0]
        if prefixes[prefix] > 1:
            if not clip.entry or entries[prefix, clip.entry] > 1:
                continue
            value = int(prefix, 16)
            for ch in clip.entry.encode("ascii"):
                value = ((value ^ ch) * 1099511628211) & 0xffffffffffffffff
            prefix = f"{value:016x}"
        paths[prefix] = clip.path
    for clip in clips.values():
        if clip.buffered_key:
            previous = paths.setdefault(clip.buffered_key, clip.path)
            if previous != clip.path:
                raise ValueError(f"Ambiguous buffered name sample: {previous}, {clip.path}")
    return paths


def publish_index(output, clips):
    paths = voice_index_paths(clips)
    present = {path for path in set(paths.values()) if (output / path).is_file()}
    rows = [f"{key}\t{path}\n" for key, path in sorted(paths.items()) if path in present]
    index = output / INDEX
    index.parent.mkdir(parents=True, exist_ok=True)
    pending = index.with_suffix(".tmp")
    pending.write_text("".join(rows), encoding="ascii")
    pending.replace(index)
    return len(present)


def is_name_callout(clip):
    return re.search(r"/names/\d+(?:[\s._-])", clip.path) is not None


def source_samples(clip, rate):
    import numpy as np
    from scipy.signal import resample_poly

    pcm = (np.frombuffer(clip.pcm, np.uint8).astype(np.float32) - 128) / 128
    divisor = gcd(rate, clip.rate)
    return resample_poly(pcm, rate // divisor, clip.rate // divisor)


def write_ogg(path, audio, scratch_suffix=".tmp"):
    import soundfile as sf

    path.parent.mkdir(parents=True, exist_ok=True)
    temp = path.with_suffix(scratch_suffix)
    sf.write(temp, audio, RATE, format="OGG", subtype="VORBIS")
    temp.replace(path)


def write_hd_audio(path, audio, scratch_suffix=".tmp"):
    if path.suffix != ".wav":
        write_ogg(path, audio, scratch_suffix)
        return
    import soundfile as sf

    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_suffix(scratch_suffix)
    sf.write(temporary, audio, RATE, format="WAV", subtype="PCM_16")
    temporary.replace(path)


def restore_performance(clip):
    """Keep the recorded pronunciation, cadence, and exact clip duration.

    A time budget for a short token can clip a consonant or invite a different
    reading of a name. Treat these recordings as audio, with no text synthesis,
    voice activity trimming, cross-fade or time stretching.
    """
    import numpy as np
    from scipy.signal import butter, istft, sosfiltfilt, stft

    original = source_samples(clip, RATE)
    samples = round(len(clip.pcm) * RATE / clip.rate)
    signal = original[:samples]
    dry = sosfiltfilt(butter(2, 75, fs=RATE, btype="highpass", output="sos"), signal)
    size = 384
    _, _, spectrum = stft(dry, fs=RATE, nperseg=size, noverlap=288)
    power = np.abs(spectrum) ** 2
    energy = np.mean(power, axis=0)
    noise = np.median(power[:, energy <= np.quantile(energy, .15)], axis=1, keepdims=True)
    # A shallow gate leaves room for quiet trailing consonants.
    gain = np.sqrt(np.maximum(.64, 1 - noise / (power + 1e-12)))
    _, cleaned = istft(spectrum * gain, fs=RATE, nperseg=size, noverlap=288)
    cleaned = cleaned[:samples]
    presence = sosfiltfilt(butter(1, 2200, fs=RATE, btype="highpass", output="sos"), cleaned)
    cleaned += .10 * presence
    active_rms = np.sqrt(np.mean(signal ** 2))
    clean_rms = np.sqrt(np.mean(cleaned ** 2))
    peak = np.max(np.abs(cleaned))
    if clean_rms and peak:
        cleaned *= min(active_rms / clean_rms, .82 / peak)
    return cleaned.astype(np.float32)


def refit_names(clips, output, limit, workers):
    from concurrent.futures import ThreadPoolExecutor

    names = [clip for clip in clips.values() if is_name_callout(clip)]
    names = names[:limit]

    def restore(clip):
        write_hd_audio(output / clip.path, restore_performance(clip), scratch_suffix=".name-tmp")

    with ThreadPoolExecutor(max_workers=workers) as pool:
        for count, _ in enumerate(pool.map(restore, names), 1):
            if count % 250 == 0 or count == len(names):
                print(f"{count}/{len(names)} name callouts restored", flush=True)


def regenerate(clips, output, limit, batch_size, steps):
    # Import the VoiceStudio dependencies only for generation, so catalogue and
    # indexing can also run with a standard Python install.
    import numpy as np
    import torch
    from faster_whisper import WhisperModel
    from huggingface_hub import snapshot_download
    from omnivoice.models.omnivoice import OmniVoice
    from scipy.signal import butter, istft, sosfiltfilt, stft

    def resample(clip, rate):
        return source_samples(clip, rate)

    def clean(clip):
        audio = sosfiltfilt(butter(3, 95, fs=RATE, btype="highpass", output="sos"), resample(clip, RATE))
        size, hop, delay, taps = 512, 192, 3, 9
        _, _, base = stft(audio, fs=RATE, nperseg=size, noverlap=size - hop)
        frames = base.shape[-1]
        padded = np.pad(base, ((0, 0), (delay + taps - 1, 0)))
        delayed = np.stack([padded[:, taps - 1 - t:taps - 1 - t + frames] for t in range(taps)], axis=1)
        dry = base.copy()
        for _ in range(4):
            power = np.abs(dry) ** 2
            weights = 1 / np.maximum(power, np.maximum(np.mean(power, axis=1, keepdims=True) * 1e-3, 1e-10))
            weighted = delayed * weights[:, None, :]
            covariance = weighted @ delayed.conj().transpose(0, 2, 1)
            damping = np.maximum(np.trace(covariance, axis1=1, axis2=2).real[:, None, None] * 1e-5, 1e-9)
            fit = np.linalg.solve(covariance + np.eye(taps)[None, :, :] * damping, weighted @ base.conj()[:, :, None])
            dry = base - (fit.conj().transpose(0, 2, 1) @ delayed).squeeze(1)
        dry = .9 * dry + .1 * base
        power = np.abs(dry) ** 2
        energy = np.mean(power, axis=0)
        noise = np.quantile(power[:, energy <= np.quantile(energy, .2)], .6, axis=1, keepdims=True)
        gain = np.sqrt(np.maximum(.12, 1 - 1.35 * noise / (power + 1e-12)))
        _, audio_clean = istft(dry * gain, fs=RATE, nperseg=size, noverlap=size - hop)
        return audio_clean[:len(audio)].astype(np.float32)

    def rms(audio):
        power = audio * audio
        threshold = float(power.max()) * .012 if len(power) else 0
        return float(np.sqrt(np.mean(power[power > threshold]))) if threshold else 0

    def save(clip, audio):
        path = destination(clip)
        audio = np.asarray(audio, dtype=np.float32)
        actual = rms(audio)
        if not actual or not np.isfinite(audio).all():
            raise ValueError(f"Silent or malformed HD output: {clip.path}")
        level = rms(resample(clip, RATE))
        audio *= min(level / actual, .89 / float(np.max(np.abs(audio))))
        write_hd_audio(path, audio)

    def destination(clip):
        return output / clip.path

    by_speaker = defaultdict(list)
    for clip in clips.values():
        by_speaker[clip.speaker].append(clip)
    model = OmniVoice.from_pretrained("k2-fsa/OmniVoice", device_map="cuda", dtype=torch.float16)
    recognizer = None
    gpu_asr = None

    def transcribe(clip, language):
        nonlocal recognizer, gpu_asr
        if gpu_asr is None:
            compat = Path(sys.prefix).parent / "backend/core/cudnn8.py"
            gpu_asr = compat.is_file() and runpy.run_path(str(compat))["ctranslate2_cudnn_status"]()[0]
        while True:
            try:
                if recognizer is None:
                    model_dir = snapshot_download("deepdml/faster-whisper-large-v3-turbo-ct2", local_files_only=True)
                    recognizer = WhisperModel(model_dir, device="cuda" if gpu_asr else "cpu",
                                              compute_type="float16" if gpu_asr else "int8", cpu_threads=6)
                segments, info = recognizer.transcribe(resample(clip, 16000), language=language, beam_size=2,
                                                       vad_filter=False)
                return " ".join(part.text.strip() for part in segments if part.no_speech_prob < .65), info.language
            except RuntimeError as error:
                if not gpu_asr or "out of memory" not in str(error).lower():
                    raise
            recognizer = None
            gpu_asr = False
            torch.cuda.empty_cache()
            print("GPU transcription reached its memory limit; continuing on CPU.", flush=True)

    def generate_batch(spoken, texts, languages, prompt):
        duration = [max(.45, min(30., len(clip.pcm) / clip.rate - .11)) for clip in spoken]
        try:
            return model.generate(text=texts, language=languages, voice_clone_prompt=[prompt] * len(spoken),
                                  duration=duration, denoise=True, guidance_scale=2.2, num_step=steps)
        except RuntimeError as error:
            if len(spoken) == 1 or "out of memory" not in str(error).lower():
                raise
        torch.cuda.empty_cache()
        middle = len(spoken) // 2
        return (generate_batch(spoken[:middle], texts[:middle], languages[:middle], prompt) +
                generate_batch(spoken[middle:], texts[middle:], languages[middle:], prompt))

    made = 0
    for speaker, complete in by_speaker.items():
        pending = [clip for clip in complete if not destination(clip).is_file()]
        pending.sort(key=lambda clip: len(clip.pcm) / clip.rate)
        if limit is not None:
            pending = pending[:limit - made]
        if not pending:
            if limit is not None and made >= limit:
                break
            continue
        refs = sorted((clip for clip in complete if clip.text and clip.original and
                       1.6 <= len(clip.pcm) / clip.rate <= 8 and "/day/" in clip.path),
                      key=lambda clip: abs(len(clip.pcm) / clip.rate - 3.8))
        if not refs:
            refs = sorted((clip for clip in complete if clip.text and not clip.nonverbal and len(clip.text) > 20),
                          key=lambda clip: (not clip.original, abs(len(clip.pcm) / clip.rate - 4)))
        if not refs:
            refs = sorted((clip for clip in complete if not clip.nonverbal),
                          key=lambda clip: abs(len(clip.pcm) / clip.rate - 4))
        refs = [clip for clip in refs if len(clip.pcm) >= 512][:3]
        prompt = None
        if refs:
            reference = np.concatenate([np.r_[clean(clip), np.zeros(RATE // 8, np.float32)] for clip in refs])
            ref_text = " ".join(clip.text or transcribe(clip, None)[0] for clip in refs)
            prompt = model.create_voice_clone_prompt((torch.tensor(reference)[None,:], RATE),
                                                    ref_text=ref_text or " ", preprocess_prompt=True)

        for at in range(0, len(pending), batch_size):
            batch = pending[at:at + batch_size]
            spoken, texts, languages = [], [], []
            for clip in batch:
                if is_name_callout(clip):
                    write_hd_audio(destination(clip), restore_performance(clip))
                    continue
                text = clip.text
                language = None if speaker == "merc-18" else "en"
                if not text and not clip.nonverbal:
                    text, language = transcribe(clip, language)
                if text and prompt is not None and not clip.nonverbal:
                    spoken.append(clip)
                    texts.append(text)
                    languages.append(language)
                else:
                    # Preserve non-verbal performances and genuinely untranscribed clips.
                    save(clip, clean(clip))
            if spoken:
                torch.manual_seed(int(fingerprint(spoken[0].pcm)[-8:], 16))
                generated = generate_batch(spoken, texts, languages, prompt)
                for clip, take in zip(spoken, generated, strict=True):
                    save(clip, take.squeeze().float().cpu().numpy())
            made += len(batch)
            print(f"{speaker}: {at + len(batch)}/{len(pending)} ({made} new clips in this run)", flush=True)
        publish_index(output, clips)


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("--install", type=Path, default=Path("D:/Games/Jagged Alliance"))
    parser.add_argument("--disc", type=Path, default=ROOT / "temp/disc")
    parser.add_argument("--data", type=Path, default=DATA)
    parser.add_argument("--output", type=Path, help="Alternative data root for the generated voice folders and index")
    parser.add_argument("--limit", type=int, help="Maximum number of new clips to generate in this run")
    parser.add_argument("--speaker", action="append", help="Generate only the selected speaker, e.g. merc-23")
    parser.add_argument("--batch", type=int, default=8)
    parser.add_argument("--steps", type=int, default=48)
    parser.add_argument("--index-only", action="store_true")
    parser.add_argument("--refit-names", action="store_true",
                        help="Restore every name callout directly from its original pronunciation and timing")
    args = parser.parse_args()
    if args.batch < 1 or args.steps < 1 or (args.limit is not None and args.limit < 1):
        parser.error("batch, steps and limit must be positive")
    output = args.output or args.data
    clips = catalogue(args.install, args.disc, args.data)
    print(f"{len(clips)} unique legacy voices across {len({clip.speaker for clip in clips.values()})} speakers", flush=True)
    collisions = Counter(key.split(":")[0] for key, clip in clips.items() if not clip.custom)
    ambiguous = sum(count for count in collisions.values() if count > 1)
    if ambiguous:
        print(f"{ambiguous} clips share a legacy stream key and are indexed by their archive entry", flush=True)
    if not args.index_only:
        chosen = {key: clip for key, clip in clips.items() if not args.speaker or clip.speaker in args.speaker}
        if args.refit_names:
            refit_names(chosen, output, args.limit, args.batch)
        else:
            regenerate(chosen, output, args.limit, args.batch, args.steps)
    custom = [clip for clip in clips.values() if clip.custom]
    print(f"{publish_index(output, clips)}/{len(clips) - len(custom)} HD clips indexed", flush=True)
    print(f"{sum((output / clip.path).is_file() for clip in custom)}/{len(custom)} custom HD WAVs available", flush=True)


if __name__ == "__main__":
    main()
