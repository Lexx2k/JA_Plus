"""Render the short spoken acknowledgement stored in the native ATT.8 slot."""
import soundfile as sf

from custom_story_voice import normalized, record


def acknowledgement(models, voice, mastering, folder, scripts, prompt, target):
    reference = folder / "hd/day/01_gen.wav"
    if reference.is_file():
        audio, rate = sf.read(reference, dtype="float32")
        prompt = models.prompt(audio, rate, voice.spoken(scripts["day", "1"]))
    text = scripts["battle", "attack"]
    return record(models, voice, mastering, prompt, text, "attack", folder.name,
                  target, f"{folder.parent.name}/{folder.name}/acknowledgement")

def needs_recording(models, voice, path, text, force, recheck):
    if force or not path.is_file():
        return True
    if not recheck:
        return False
    audio, rate = sf.read(path, dtype="float32")
    heard, timings = models.hear(audio, rate, timestamps=True)
    return normalized(heard) != normalized(text) or bool(voice.artefacts(audio, rate, timings, text))
