"""Render the creator's voice stringtables with the offline VoiceStudio installation.
Run generate-voice-lines.cmd --custom [--recheck | --force]. JA_CD_ROOT
can point to an extracted JA1 disc. --recheck audits existing recordings and
retries weak takes. Use --force after changing the casting.
"""
import argparse
import importlib.util
import re
import sys
from pathlib import Path
sys.dont_write_bytecode = True
from voice_stringtable import read_voice_table, voice_cues


def load_tool(name, file):
    spec = importlib.util.spec_from_file_location(name, Path(__file__).with_name(file))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


voice = load_tool("voice", "generate-voice-lines.py")
mastering = load_tool("mastering", "custom_voice_master.py")
np = voice.np
# Synthesis preset, recording source, reference DAY quote, pitch/speed multiplier.
# The game discovers these folders independently of the synthesis preset numbers.
CAST = [(99, 22, 0, 1.0), (100, 34, 0, 1.07), (101, 30, 18, 1.0),
        (102, 74, 2, .93), (103, 68, 0, .95), (104, 71, 0, 1.055),
        (105, 51, 18, .975), (106, 41, 22, .95),
        (107, 8, 18, .96), (108, 11, 22, .94), (109, 41, 18, 1.0),
        (110, 9, 18, 1.04), (111, 54, 18, .97), (112, 16, 22, .98),
        (113, 45, 18, 1.035), (114, 29, 18, .965)]
ROOT = Path(voice.VOICES)
PACKS = {99: "male/Tough", 100: "male/Wry", 101: "male/Reserved",
         102: "female/Bold", 103: "female/Warm", 104: "female/Exacting",
         105: "male/Cool", 106: "female/Cool", 107: "female/Reserved",
         108: "female/Tough", 109: "female/Wry", 110: "male/Bold",
         111: "male/Warm", 112: "male/Exacting",
         113: "male/Psycho", 114: "female/Psycho"}
CUSTOM = ROOT / "custom"


def pack_script(folder):
    return {(kind, cue): text.removeprefix('"').removesuffix('"')
            for (kind, cue), text in voice_cues(read_voice_table(folder)).items()
            if kind in {"day", "battle"} and text}


def reference(donor, cue):
    if donor < 60:
        data = voice.read_archive(Path(voice.DISC) / "DAY" / str(donor))[0]
        samples = voice.u8_float(np.frombuffer(data[f"{donor}DAY{cue}.8"], np.uint8))
        return samples, voice.RATE, voice.spoken(voice.edt_text("DAYQUOTE.EDT", 33, donor, cue))
    folder = Path(voice.numbered_voice_folder(donor))
    texts = voice_cues(read_voice_table(folder))
    recording = next(p for p in (folder / "day").glob(f"{cue:02d} *.wav") if "_gen" not in p.name)
    return *voice.read_u8_wav(recording), voice.spoken(texts[("day", str(cue))])


def publish(path, pcm, rate):
    temporary = path.with_suffix(".partial")
    voice.write_u8_wav(temporary, pcm, rate)
    temporary.replace(path)


def battle_efforts(cast, folder, force, only):
    from custom_story_voice import publish as publish_hd
    from custom_voice_efforts import original_effort, HURT_TONE
    import soundfile as sf
    from scipy.signal import resample_poly

    ident = cast[0]
    hd = (folder / "hd").is_dir()
    destination = folder / "hd" / "battle" if hd else folder / "battle"
    donor = cast[1]
    tone = HURT_TONE[PACKS[ident]]
    for name in ("hit", "die"):
        path = destination / (name + ".wav")
        if only and only != f"{ident}:battle:{name}":
            continue
        if path.exists() and not force:
            continue
        target = -16.
        if path.exists():
            previous = mastering.measure(*sf.read(path))
            if previous is not None:
                target = previous[0]
        audio = original_effort(voice, donor, name, tone)
        level = mastering.measure(audio, 24000)[0]
        audio *= min(10 ** ((target - level) / 20), .97 / max(abs(audio)))
        if hd:
            publish_hd(path, audio)
        else:
            signal = resample_poly(audio, 147, 320)
            publish(path, np.clip(np.rint(128 + 128 * signal), 0, 255), 11025)


def quality(models, pcm, rate, script):
    x = voice.u8_float(pcm)
    heard, timings = models.hear(x, rate, timestamps=True)
    score = voice.text_match(script, heard)
    problems = voice.artefacts(x, rate, timings, script)
    return (round(score, 3), -len(problems)), heard, problems


def acceptable(rank):
    return rank[0] >= .97 and rank[1] == 0


def render(models, cast, force, recheck, master, only=None):
    ident, donor, cue, shift = cast
    folder = CUSTOM / PACKS[ident]
    ref, rate, transcript = reference(donor, cue)
    prompt = models.prompt(ref, round(rate * shift), transcript)
    scripts = voice_cues(read_voice_table(folder))
    battle_efforts(cast, folder, force, only)
    if (folder / "hd").is_dir():
        import custom_story_voice
        from custom_attack_conversion import acknowledgement, needs_recording
        attack_path = folder / "hd/battle/attack.wav"
        attack_key = ("battle", "attack")
        if attack_key in scripts:
            selected = not only or only == f"{ident}:battle:attack"
            if selected and needs_recording(models, voice, attack_path, scripts[attack_key], force, recheck):
                target = -16.
                take = acknowledgement(models, voice, mastering, folder, scripts, prompt, target)
                custom_story_voice.publish(attack_path, take)
            scripts.pop(attack_key)
        if ident == 109:
            import custom_wry_voice
            expressive = {key: text for key, text in scripts.items()
                          if key[0] == "day" and key[1] in custom_story_voice.EXPRESSIVE}
            other = {key: text for key, text in scripts.items() if key not in expressive}
            custom_wry_voice.render(models, voice, mastering, master, folder, prompt,
                                    other, force, recheck, only)
            scripts = expressive
        custom_story_voice.render_hd(models, voice, mastering, master, folder, scripts, cast,
                                     prompt, reference, force, recheck, only)
        return
    pending = []
    for (kind, slot), script in pack_script(folder).items():
        if only and only != f"{ident}:{kind}:{slot}":
            continue
        out = folder / kind / (slot.zfill(2) + "_gen.wav" if kind != "battle" else slot + ".wav")
        if force or recheck or not out.exists():
            pending.append((out, script, kind))
    for i in range(0, len(pending), 4):
        batch = pending[i:i + 4]
        best = {}
        todo = []
        for out, script, kind in batch:
            if recheck and out.exists() and not force:
                x, rate = voice.read_u8_wav(out)
                pcm = np.rint(128 + 128 * x).astype(np.uint8)
                rank, heard, problems = quality(models, pcm, rate, script)
                best[out] = rank, None, heard, problems
                if acceptable(rank):
                    continue
            todo.append((out, script, kind))
        for attempt in range(5):
            if not todo:
                break
            voice.torch.manual_seed(ident * 10000 + i * 8 + attempt + 1000 * recheck)
            takes = models.tts.generate(text=[s for _, s, _ in todo],
                                        voice_clone_prompt=[prompt] * len(todo), denoise=True)
            retry = []
            for (out, script, kind), take in zip(todo, takes, strict=True):
                pcm = voice.to_game(take.squeeze().float().cpu().numpy(), voice.MODEL_RATE, .17)
                rate = voice.RATE
                if kind == "battle":
                    rate = 11025
                    signal = voice.torch.tensor(voice.u8_float(pcm))
                    audio = voice.torchaudio.functional.resample(signal, voice.RATE, rate)
                    pcm = np.clip(np.rint(128 + 128 * audio.numpy()), 0, 255).astype(np.uint8)
                slot = out.stem if kind == "battle" else int(out.stem.split("_")[0])
                pcm = master.apply(pcm, rate, kind, slot)
                rank, heard, problems = quality(models, pcm, rate, script)
                if out not in best or rank > best[out][0]:
                    best[out] = rank, pcm, heard, problems
                if not acceptable(best[out][0]):
                    retry.append((out, script, kind))
            todo = retry
        for out, script, kind in batch:
            rank, replacement, heard, problems = best[out]
            if replacement is not None:
                publish(out, replacement, 11025 if kind == "battle" else voice.RATE)
            print(f"{ident} {out.parent.name}/{out.name}: {rank[0]:.2f} {heard} {problems}", flush=True)


def stock_references():
    return [mastering.stock_cues(voice, ids) for ids in
            ([0, 1, 5, 9, 16, 23, 34, 45, 51, 54], [8, 11, 29, 41, 53])]


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--force", action="store_true")
    parser.add_argument("--recheck", action="store_true")
    parser.add_argument("--only", help="render one scripted cue, e.g. 104:day:1")
    parser.add_argument("--pack", action="append", choices=list(PACKS.values()),
                        help="render only the named gender/style folder (repeatable)")
    args = parser.parse_args()
    if args.only:
        match = re.fullmatch(r"(\d+):(day|battle|rel):(\w+)", args.only)
        if not match or int(match[1]) not in {cast[0] for cast in CAST}:
            parser.error("unknown voice or cue")
        ident = int(match[1])
        folder = CUSTOM / PACKS[ident]
        script = voice_cues(read_voice_table(folder)) if (folder / "hd").is_dir() else pack_script(folder)
        effort = match[2] == "battle" and match[3] in ("hit", "die")
        if not effort and (match[2], match[3]) not in script:
            parser.error("cue is absent from this script")
    models = voice.Models()
    stock = stock_references()
    for cast in CAST:
        ident, donor, _, _ = cast
        if args.pack and PACKS[ident] not in args.pack:
            continue
        if args.only and not args.only.startswith(f"{ident}:"):
            continue
        master = mastering.Master(voice, ident, donor, stock[PACKS[ident].startswith("female/")])
        render(models, cast, args.force, args.recheck, master, args.only)
