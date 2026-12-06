"""Speaks the new lines of game\\data\\voices\\generated-lines.json with a SYNTHETIC clone of each
Deadly Games merc's voice and stores them where the game host (host-mods-voices.c) packs them.

    editor\\tools\\generate-voice-lines.cmd [--merc 67,74] [--only "aim 5,day 11"] [--force]
                                          [--takes 4] [--reselect] [--recheck] [--name-sets] [--dry]

    usual: generate-voice-lines.cmd --recheck            (lines: new or edited ones, and flagged ones)
           generate-voice-lines.cmd --name-sets --recheck (name call-outs, both directions)

The .cmd runs this file with the Python of VoiceStudio (%APPDATA%\\VoiceStudio\\runtime\\project\\.venv)
and its OmniVoice model (k2-fsa/OmniVoice in %LOCALAPPDATA%\\OmniVoice\\hf_cache), offline. Also used:
faster-whisper large-v3-turbo from the same cache (reading takes back) and the ECAPA speaker model in
D:\\AI-Tools\\models\\spkrec-ecapa-voxceleb (voice similarity). Nothing is downloaded.

What it does, per merc (67-75):
  1. Reference voice: from the merc's own Deadly Games recordings (aim\\, day\\, pst\\; not the strained
     dying / drowning / out-of-breath lines, not lines cut around a name) whose stringtable.xml text Whisper
     confirms, it builds four candidate references (one long clip, and 8, 10 and 14 s joins of several
     clips with their texts), speaks three held-out real lines with each (model denoise on and off)
     and keeps the one whose results sound most like the real recordings (ECAPA similarity to that
     line's real recording and to the merc's average voice). Stored as "reference" in the JSON;
     --reselect chooses again.
  2. Each line: --takes versions are generated; each is converted like the game's recordings
     (22050 Hz, silence trimmed to the real files' 20 ms lead / 90 ms tail, levelled to the merc's
     real loudness with a soft limiter like the originals' mastering, 8-bit unsigned mono), read back
     with Whisper and compared with the text, measured for voice similarity, length and clipping,
     and run through the artefact check (artefacts(): short bursts / hiccups between words, a sound
     that stops dead, stutters, unclear or stretched words, long gaps, clicks, dropouts inside
     unclear words, cut word endings, left-overs of the cut name). The best take is kept; if none
     passes, as many again are tried. Lines with MEMBER are spoken whole with a stand-in name set off
     by pauses and cut at the name into part a / part b (as the original game's archives are),
     each part checked again. --recheck runs the artefact check over the files already made and
     speaks flagged lines again (what it found is kept in "regenerated").
  3. Files: <merc>\\<kind>\\<NN>[a|b] <what>_gen.wav, the text in a marked block at the end of
     <merc>\\stringtable.xml, what was written and the checks in the JSON ("files", "qc", "made").
     target "alternative" goes to <kind>\\generated-alt\\ (the game does not look there): used for
     lines that have a real but only approximate Deadly Games recording, which stays in use.
     A real recording is never overwritten, and a line that already has a real recording is skipped.
  A line is only spoken again when its text, the reference or these settings changed (or --force).
  All takes are kept in the work folder (%TEMP%\\claude\\jaed-tts\\takes) for listening.

  --name-sets speaks the missing name call-outs (see the names section below) into
  <speaker>\\names\\<NN> <name>_gen.wav and lists them under "nameSets" in the JSON.

Every file this writes is synthetic speech, not a recording of the Deadly Games voice actors.
"""
import argparse, difflib, glob, hashlib, json, os, re, sys, time, zlib
from xml.etree import ElementTree
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # The Windows launcher uses isolated mode.
from voice_stringtable import read_voice_table, voice_cues, write_generated_cues

_cudnn = os.path.join(sys.prefix, 'Lib', 'site-packages', 'cudnn8_compat', 'nvidia', 'cudnn', 'bin')
if os.path.isdir(_cudnn):   # faster-whisper's ctranslate2 needs cuDNN 8; VoiceStudio ships it here
    os.add_dll_directory(_cudnn)
    os.environ['PATH'] = _cudnn + os.pathsep + os.environ.get('PATH', '')
os.environ.setdefault('HF_HUB_OFFLINE', '1')

import numpy as np
import torch, torchaudio

HERE = os.path.dirname(os.path.abspath(__file__))
DATA = os.path.normpath(os.path.join(HERE, '..', '..', 'game', 'data'))
VOICES = os.path.join(DATA, 'voices')
LINES_JSON = os.path.join(VOICES, 'generated-lines.json')


def numbered_voice_folder(merc):
    dg_nicknames = ('malice', 'mouse', 'postie', 'nails', 'scope', 'leon', 'dyno', 'buzz', 'spam')
    if 67 <= merc < 67 + len(dg_nicknames):
        bundled = os.path.join(DATA, 'mercs', dg_nicknames[merc - 67], 'voices')
        if os.path.isdir(bundled):
            return bundled
    return os.path.join(VOICES, str(merc))


def voice_path(relative):
    first, separator, rest = relative.replace('\\', '/').partition('/')
    if separator and first.isdecimal():
        return os.path.join(numbered_voice_folder(int(first)), rest)
    return os.path.join(VOICES, relative)
ECAPA_DIR = os.environ.get('JA_ECAPA_DIR', r'D:\AI-Tools\models\spkrec-ecapa-voxceleb')
WORK = os.environ.get('JA_TTS_WORK', os.path.join(os.environ.get('TEMP', '.'), 'claude', 'jaed-tts'))
RATE, MODEL_RATE = 22050, 24000
SETTINGS = 'v1 omnivoice num_step=32 guidance=2.0 limiter=0.7 lead=20 tail=90'
STAND_IN = 'Bob'   # spoken where MEMBER is, set off by pauses, then cut out

# the words after the line number in file names, as editor\tools\extract-dg-voices.mjs names them
WHAT = {
    'aim': {0: 'wants proof first', 1: 'refuses too many deaths', 2: 'refuses too many changes', 3: 'refuses losing streak',
            4: 'refuses unpaid mercs', 5: 'friend fired wants double', 6: 'refuses over burial of friend', 7: 'refuses hated merc on team',
            8: 'refuses was fired before', 9: 'dismissed', 10: 'joins', 11: 'wants debt paid threefold', 12: 'refuses saw burial', 13: 'debt paid'},
    'day': {0: 'sees enemy unnoticed', 1: 'under fire', 2: 'enemies sighted', 3: 'sees an item', 4: 'suspects mines', 5: 'out of ammo',
            6: 'failed at it', 7: 'left behind', 8: 'asked to shoot teammate', 9: 'dying', 10: 'drowning', 11: 'story Brenda found dead',
            12: 'story Brenda dead reaction', 13: 'no way there', 14: 'hands off', 15: 'item broke', 16: 'gun jammed',
            17: 'will not leave the wounded', 18: 'story found the purifier', 19: 'booby trap', 20: 'story found Brenda body',
            21: 'story found lab coat', 22: 'sector cleared', 23: 'cannot open', 24: 'story Brenda rescued', 25: 'story escort needed',
            26: 'story escort volunteer', 27: 'story got the sapling', 28: 'story building will blow', 29: 'story we did it',
            30: 'out of breath', 31: 'story found the journal', 32: 'day nearly over'},
    'rel': {0: 'joins for friend', 1: 'friend died'},   # extract-dg-relations-voices.mjs
    'pst': {0: 'was not paid', 1: 'quits too many deaths', 2: 'quits too many changes', 3: 'quits losing streak', 4: 'quits unpaid mercs',
            5: 'quits over what was done to a merc', 6: 'wants hated merc gone', 7: 'informer opening', 8: 'informer deaths',
            9: 'informer changes', 10: 'informer losing', 11: 'informer unpaid', 12: 'runs off', 13: 'accepts raise', 14: 'refuses raise'},
}
STRAINED = {('day', 9), ('day', 10), ('day', 30)}   # dying, drowning, out of breath: not a normal speaking voice
# Deadly Games spelled accents; the recognizer writes standard English
DIALECT = {'da': 'the', 'dis': 'this', 'dat': 'that', 'dere': 'there', 'dey': 'they', 'den': 'then', 'dem': 'them', 'dose': 'those',
           'tree': 'three', 'ting': 'thing', 'gonna': 'going to', 'gotta': 'got to', 'wanna': 'want to', "'em": 'them', 'em': 'them',
           'ya': 'you', 'outta': 'out of', 'yous': 'you', 'nuthin': 'nothing'}
FILLERS = {'en', 'la', 'luh', 'eh', 'ah', 'uh', 'oh', 'um', 'hmm', 'a', 'an', 'the', 'and', 'huh'}


def log(*a):
    print(*a, flush=True)


# ---- text -----------------------------------------------------------------------------------------
def spoken(text):
    """The text as it is said: quotes off."""
    return text.strip().strip('"').strip()


def words(s):
    s = s.lower().replace('\u2019', "'")
    out = []
    for w in re.findall(r"[a-z0-9']+", s):
        w = w.strip("'") if w not in ("'em",) else w
        w = DIALECT.get(w, w)
        for p in w.split():
            p = re.sub(r"'s$|'re$|'ll$|'ve$|'d$|n't$|'m$", '', p)
            if p and p not in FILLERS:
                out.append(p)
    return out


def text_match(expected, heard):
    a, b = words(expected), words(heard)
    if not a:
        return 1.0 if not b else 0.0
    return difflib.SequenceMatcher(None, a, b).ratio()


def split_member(text):
    """('', text) parts around MEMBER: (a, b); either may be empty (only punctuation)."""
    t = spoken(text)
    if 'MEMBER' not in t:
        return None
    a, b = t.split('MEMBER', 1)
    a, b = a.strip(), b.strip()
    if not re.search(r'[A-Za-z]', b):
        b = ''
    else:
        b = re.sub(r"^[\s.,!?;:]+", '', b)
    return a, b


# ---- audio ----------------------------------------------------------------------------------------
def read_u8_wav(path):
    raw = open(path, 'rb').read()
    at, data, rate = 12, None, RATE
    while at + 8 <= len(raw):
        cid, size = raw[at:at + 4], int.from_bytes(raw[at + 4:at + 8], 'little')
        if cid == b'fmt ':
            rate = int.from_bytes(raw[at + 12:at + 16], 'little')
        elif cid == b'data':
            data = np.frombuffer(raw[at + 8:at + 8 + size], dtype=np.uint8)
            break
        at += 8 + size + (size & 1)
    return (data.astype(np.float32) - 128.0) / 128.0, rate


def write_u8_wav(path, u8, rate=RATE):
    pcm = u8.astype(np.uint8).tobytes()
    h = b'RIFF' + (36 + len(pcm)).to_bytes(4, 'little') + b'WAVEfmt ' + (16).to_bytes(4, 'little')
    h += (1).to_bytes(2, 'little') + (1).to_bytes(2, 'little') + rate.to_bytes(4, 'little') + rate.to_bytes(4, 'little')
    h += (1).to_bytes(2, 'little') + (8).to_bytes(2, 'little') + b'data' + len(pcm).to_bytes(4, 'little')
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as f:
        f.write(h + pcm)


def envelope(x, rate, ms=10):
    n = max(1, int(rate * ms / 1000))
    return np.convolve(np.abs(x), np.ones(n) / n, 'same')


def active_span(x, rate, rel=0.06):
    env = envelope(x, rate)
    if not len(env) or env.max() <= 0:
        return 0, len(x)
    on = env > env.max() * rel
    return int(np.argmax(on)), int(len(on) - np.argmax(on[::-1]))


def limiter(x, knee=0.7):
    y = x.copy()
    over = np.abs(y) > knee
    y[over] = np.sign(y[over]) * (knee + (1 - knee) * np.tanh((np.abs(y[over]) - knee) / (1 - knee)))
    return y


def to_game(wav, rate, target_rms, lead_ms=20, tail_ms=90):
    """float audio -> 8-bit unsigned samples like the game's recordings."""
    x = torch.as_tensor(wav, dtype=torch.float32)
    if rate != RATE:
        x = torchaudio.functional.resample(x, rate, RATE)
    x = x.numpy().astype(np.float32)
    a0, a1 = active_span(x, RATE)
    lead, tail = int(RATE * lead_ms / 1000), int(RATE * tail_ms / 1000)
    i0, i1 = max(0, a0 - lead), min(len(x), a1 + tail)
    cut_start, cut_end = a0 - lead < 0, a1 + tail > len(x)   # a piece cut at the name has no room
    pad_start, pad_end = (lead - a0 if cut_start else 0), (a1 + tail - len(x) if cut_end else 0)
    x = x[i0:i1].copy()
    fade = min(len(x), int(RATE * (0.025 if cut_end else 0.015)))
    if fade:
        x[-fade:] *= np.linspace(1, 0, fade)
    if cut_start:
        rise = min(len(x), int(RATE * 0.008))
        x[:rise] *= np.linspace(0, 1, rise)
    # silence where the cut left none, so every file has the lead and tail of the real recordings
    x = np.concatenate([np.zeros(pad_start, np.float32), x, np.zeros(pad_end, np.float32)])
    a0, a1 = active_span(x, RATE)
    seg = x[a0:a1] if a1 > a0 else x
    lo, hi = 0.05, 40.0
    for _ in range(24):   # gain so that the limited, active part has the merc's loudness
        g = (lo * hi) ** 0.5
        r = float(np.sqrt(np.mean(limiter(seg * g) ** 2)))
        lo, hi = (g, hi) if r < target_rms else (lo, g)
    y = limiter(x * lo)
    return np.clip(np.round(y * 127.0 + 128.0), 0, 255).astype(np.uint8)


def u8_float(u8):
    return (u8.astype(np.float32) - 128.0) / 128.0


# ---- models ---------------------------------------------------------------------------------------
class Models:
    def __init__(self):
        from omnivoice.models.omnivoice import OmniVoice
        from speechbrain.lobes.features import Fbank
        from speechbrain.processing.features import InputNormalization
        from speechbrain.lobes.models.ECAPA_TDNN import ECAPA_TDNN
        from faster_whisper import WhisperModel
        from huggingface_hub import snapshot_download
        t = time.time()
        self.tts = OmniVoice.from_pretrained('k2-fsa/OmniVoice', device_map='cuda', dtype=torch.float16)
        self.asr = WhisperModel(snapshot_download('deepdml/faster-whisper-large-v3-turbo-ct2', local_files_only=True),
                                device='cuda', compute_type='float16')
        self.fb = Fbank(n_mels=80).cuda()
        self.norm = InputNormalization(norm_type='sentence', std_norm=False).cuda()
        self.ecapa = ECAPA_TDNN(input_size=80, channels=[1024, 1024, 1024, 1024, 3072], kernel_sizes=[5, 3, 3, 3, 1],
                                dilations=[1, 2, 3, 4, 1], attention_channels=128, lin_neurons=192)
        self.ecapa.load_state_dict(torch.load(os.path.join(ECAPA_DIR, 'embedding_model.ckpt'), map_location='cpu'))
        self.ecapa.cuda().eval()
        log(f'models loaded in {time.time() - t:.0f} s')

    @torch.no_grad()
    def emb(self, x, rate):
        w = torch.as_tensor(x, dtype=torch.float32)
        if rate != 16000:
            w = torchaudio.functional.resample(w, rate, 16000)
        w = w.unsqueeze(0).cuda()
        one = torch.ones(1, device='cuda')
        e = self.ecapa(self.norm(self.fb(w), one), one).squeeze()
        return torch.nn.functional.normalize(e, dim=0).cpu()

    def hear(self, x, rate, timestamps=False):
        w = torch.as_tensor(x, dtype=torch.float32)
        if rate != 16000:
            w = torchaudio.functional.resample(w, rate, 16000)
        segs, _ = self.asr.transcribe(w.numpy(), language='en', beam_size=5, word_timestamps=timestamps, vad_filter=False)
        segs = list(segs)
        text = ' '.join(s.text.strip() for s in segs).strip()
        if not timestamps:
            return text
        return text, [(w_.word, w_.start, w_.end, w_.probability) for s in segs for w_ in (s.words or [])]

    def prompt(self, wav, rate, text):
        x = torch.as_tensor(wav, dtype=torch.float32).unsqueeze(0)
        return self.tts.create_voice_clone_prompt((x, rate), ref_text=text, preprocess_prompt=True)

    def speak(self, prompt, text, n, denoise, seed, duration=None):
        torch.manual_seed(seed)
        extra = {'duration': [duration] * n} if duration else {}
        out = self.tts.generate(text=[text] * n, voice_clone_prompt=[prompt] * n, denoise=denoise, **extra)
        return [a.squeeze(0).float().cpu().numpy() for a in out]


# ---- a merc's real recordings ---------------------------------------------------------------------
def reference_texts(folder):
    return {(kind, int(cue)): text for (kind, cue), text in
            voice_cues(read_voice_table(folder), include_generated=False).items()
            if kind in {"aim", "day", "pst", "rel"} and cue.isdecimal()}

def file_line(name):
    m = re.match(r'(\d+)([abAB])?[ ._-]', name + ' ')
    return (int(m.group(1)), (m.group(2) or '').lower()) if m else (None, None)


def generated_paths(entry):
    return {os.path.normcase(voice_path(f)) for l in entry['lines'] for f in l.get('files', [])}


def real_recordings(merc, entry):
    """[(kind, line, part, path)] of the merc's real (not generated) spoken lines."""
    mine = generated_paths(entry)
    out = []
    for kind in ('aim', 'day', 'pst', 'rel'):
        for path in sorted(glob.glob(os.path.join(numbered_voice_folder(merc), kind, '*.wav'))):
            if os.path.normcase(path) in mine or '_gen.wav' in os.path.basename(path):
                continue
            line, part = file_line(os.path.basename(path))
            if line is not None:
                out.append((kind, line, part, path))
    return out


class Voice:
    """What we know about one merc's real voice."""
    def __init__(self, models, merc, entry):
        self.merc = merc
        self.texts = reference_texts(numbered_voice_folder(merc))
        self.real = real_recordings(merc, entry)
        self.build(models, [(k, l, p, path, read_u8_wav(path)) for k, l, p, path in self.real])

    def build(self, models, items):
        """items: (kind, line, part, path, (samples, rate)) of the merc's real recordings."""
        self.embs, self.clips, levels, rates = {}, [], [], []
        for kind, line, part, path, (x, r) in items:
            e = models.emb(x, r)
            self.embs[(kind, line, part)] = e
            a0, a1 = active_span(x, r)
            levels.append(float(np.sqrt(np.mean(x[a0:a1] ** 2))))
            text = self.texts.get((kind, line), '')
            text = re.sub(r'[^ -~]', ' ', text)   # the original texts mark pauses with a non-ASCII sign
            if part or not text or 'MEMBER' in text or (kind.split('-')[0], line) in STRAINED:
                continue
            chars = len(re.sub(r'[^A-Za-z]', '', text))
            rates.append(chars / max(0.3, (a1 - a0) / r))
            self.clips.append({'kind': kind, 'line': line, 'path': path, 'text': spoken(text), 'x': x, 'rate': r, 'seconds': len(x) / r, 'emb': e})
        self.centroid = torch.nn.functional.normalize(torch.stack(list(self.embs.values())).mean(0), dim=0)
        self.self_sim = float(np.median([float(e @ self.centroid) for e in self.embs.values()]))
        self.level = float(np.median(levels))
        self.chars_per_s = float(np.median(rates)) if rates else 14.0
        for c in self.clips:
            c['typical'] = float(c['emb'] @ self.centroid)
            c['heard'] = models.hear(c['x'], c['rate'])
            c['match'] = text_match(c['text'], c['heard'])

    def usable(self):
        return [c for c in self.clips if c['match'] >= 0.8 and c['seconds'] >= 1.2]


class OriginalMercVoice(Voice):
    """An original merc (0-59) speaking a new line (the relation lines): his real voice is his
    Jagged Alliance 1 recordings on the disc (AIM\\<n>, DAY\\<n>, PST\\<n>, texts from the installed
    game's EDT files) plus his real Deadly Games relation recordings in voices\\<n>\\rel. A disc clip
    is named "<disc>\\<KIND>\\<n>#<entry>" in the JSON reference."""
    def __init__(self, models, merc, entry):
        self.merc = merc
        self.texts = reference_texts(numbered_voice_folder(merc))
        self.real = real_recordings(merc, entry)          # what is in voices\<n> (rel recordings)
        items = [(k, l, p, path, read_u8_wav(path)) for k, l, p, path in self.real]
        for kind, file, n in (('AIM', 'AIMQUOTE.EDT', 14), ('DAY', 'DAYQUOTE.EDT', 33), ('PST', 'PSTQUOTE.EDT', 15)):
            arch_path = os.path.join(DISC, kind, str(merc))
            if not os.path.exists(arch_path):
                continue
            arch, _ = read_archive(arch_path)
            for name, b in arch.items():
                m = re.match(rf'{merc}{kind}(\d+)([AB]?)\.8$', name)
                if not m:
                    continue
                line, part = int(m.group(1)), m.group(2).lower()
                key = (kind.lower() + '-ja1', line)
                self.texts[key] = edt_text(file, n, merc, line)
                x = (np.frombuffer(b, np.uint8).astype(np.float32) - 128) / 128
                items.append((kind.lower() + '-ja1', line, part, f'{arch_path}#{name}', (x, RATE)))
        if not items:
            raise SystemExit(f'merc {merc}: no recordings of his own voice found (disc {DISC}); no stand-in is made')
        self.build(models, items)


def join(clips, gap=0.25):
    rate = clips[0]['rate']
    parts = []
    for c in clips:
        parts += [c['x'], np.zeros(int(rate * gap), dtype=np.float32)]
    return np.concatenate(parts[:-1]), rate, ' '.join(c['text'] for c in clips)


def candidates(voice):
    pool = sorted(voice.usable(), key=lambda c: -c['typical'])
    if len(pool) < 4:
        pool = sorted(voice.clips, key=lambda c: -c['typical'])
    # three held-out lines of medium length for testing, never part of a reference
    mid = [c for c in pool if 1.8 <= c['seconds'] <= 5.5]
    tests = (mid[1::3] + mid)[:3] if len(mid) >= 3 else pool[-3:]
    rest = [c for c in pool if c not in tests]
    cands = []
    long = sorted([c for c in rest if c['seconds'] >= 4.0], key=lambda c: -c['typical'])
    if long:
        cands.append(('one long clip', [long[0]]))
    for name, target in (('typical clips, 8 s', 8.0), ('typical clips, 14 s', 14.0)):
        chosen, total = [], 0.0
        for c in rest:
            if total + c['seconds'] > 19.0:
                continue
            chosen.append(c)
            total += c['seconds'] + 0.25
            if total >= target:
                break
        cands.append((name, chosen))
    chosen, total = [], 0.0
    for c in sorted(rest, key=lambda c: -c['seconds']):
        if total + c['seconds'] > 19.0:
            continue
        chosen.append(c)
        total += c['seconds'] + 0.25
        if total >= 10.0:
            break
    cands.append(('longest clips, 10 s', chosen))
    seen, out = set(), []
    for name, cl in cands:
        key = tuple(sorted(os.path.basename(c['path']) for c in cl))
        if cl and key not in seen:
            seen.add(key)
            out.append((name, cl))
    return out, tests


def choose_reference(models, voice, entry, reselect):
    by_path = {os.path.relpath(c['path'], VOICES): c for c in voice.clips}
    ref = entry.get('reference')
    if ref and not reselect and all(p in by_path for p in ref['clips']):
        cl = [by_path[p] for p in ref['clips']]
        return cl, ref['denoise'], ref
    cands, tests = candidates(voice)
    best = None
    for name, cl in cands:
        x, r, t = join(cl)
        p = models.prompt(x, r, t)
        for denoise in (True, False):
            scores = []
            for i, tc in enumerate(tests):
                take = models.speak(p, tc['text'], 1, denoise, 1000 + i)[0]
                u8 = to_game(take, MODEL_RATE, voice.level)
                e = models.emb(u8_float(u8), RATE)
                scores.append(0.5 * float(e @ tc['emb']) + 0.5 * float(e @ voice.centroid))
            s = float(np.mean(scores))
            log(f'    reference "{name}" ({sum(c["seconds"] for c in cl):.1f} s, {len(cl)} clips), denoise {denoise}: similarity {s:.3f}')
            if best is None or s > best[0]:
                best = (s, name, cl, denoise)
    s, name, cl, denoise = best
    ref = {'how': name, 'clips': [os.path.relpath(c['path'], VOICES) for c in cl], 'denoise': denoise,
           'testLines': [os.path.relpath(c['path'], VOICES) for c in tests], 'similarity': round(s, 3),
           'realVoiceSimilarity': round(voice.self_sim, 3)}
    entry['reference'] = ref
    return cl, denoise, ref


# ---- one line -------------------------------------------------------------------------------------
def quiet_point(x, rate, t0, t1):
    """Sample index of the quietest 20 ms between t0 and t1 seconds."""
    i0, i1 = max(0, int(t0 * rate)), min(len(x), int(t1 * rate))
    if i1 - i0 < int(rate * 0.02):
        return (i0 + i1) // 2
    env = envelope(x[i0:i1], rate, 20)
    return i0 + int(np.argmin(env))


def cut_member(models, take, parts):
    """Splits a take spoken with STAND_IN into the audio before and after the name."""
    a_text, b_text = parts
    heard, ws = models.hear(take, MODEL_RATE, timestamps=True)
    idx = [i for i, w in enumerate(ws) if STAND_IN.lower() in w[0].lower()]
    if len(idx) != 1:
        return None, f'stand-in name heard {len(idx)} times'
    i = idx[0]
    out = {}
    if a_text:
        prev_end = ws[i - 1][2] if i > 0 else 0.0
        cut = quiet_point(take, MODEL_RATE, prev_end - 0.04, ws[i][1] + 0.03)
        out['a'] = take[:cut]
    if b_text:
        nxt = ws[i + 1][1] if i + 1 < len(ws) else ws[i][2]
        cut = quiet_point(take, MODEL_RATE, ws[i][2] - 0.03, nxt + 0.04)
        out['b'] = take[cut:]
    if any(len(v) < MODEL_RATE * 0.15 for v in out.values()):
        return None, 'cut at the name left an empty part'
    return out, ''


def stand_in_text(parts):
    """The whole line with the stand-in name, set off by pauses so that it can be cut out cleanly."""
    a, b = parts
    a = a.rstrip(',')
    if a and b:
        return f'{a}... {STAND_IN}... {b}' if not re.search(r'[.!?]$', a) else f'{a} {STAND_IN}... {b}'
    if a:
        return f'{a}... {STAND_IN}!' if not re.search(r'[.!?]$', a) else f'{a} {STAND_IN}!'
    return f'{STAND_IN}... {b}'


def edge_problem(expected, heard, part):
    """A part must begin (b) or end (a) on the right word: nothing of the cut name may stay in it."""
    e, h = words(expected), words(heard)
    if not h:
        return 'nothing heard'
    if part == 'a' and e and h[-1] != e[-1]:
        return f'ends on "{h[-1]}"'
    if part == 'b' and e and h[0] != e[0]:
        return f'begins on "{h[0]}"'
    return ''


def artefacts(x, rate, ws, expected, part=''):
    """Defects the text and voice checks miss, from the waveform and the recogniser's word timings
    (ws: [(word, start, end, probability)]). part 'a' / 'b': a piece cut at the name.
    Thresholds were set so that the game's real recordings pass (see the report)."""
    problems = []
    exp = words(expected)
    hop = max(1, int(rate * 0.005))
    n = len(x) // hop
    if n < 4:
        return ['too short']
    fr = x[:n * hop].reshape(n, hop)
    db = 20 * np.log10(np.sqrt(np.mean(fr ** 2, axis=1)) + 1e-4)
    rel = db - db.max()
    t = lambda i: i * hop / rate
    in_word = np.zeros(n, bool)
    for w in ws:
        in_word[int(w[1] * rate / hop):int(w[2] * rate / hop) + 1] = True
    # 1. an isolated burst: a short sound (under 90 ms) with silence on both sides, outside the words
    loud = rel > -30
    i = 0
    while i < n:
        if not loud[i]:
            i += 1
            continue
        j = i
        while j < n and (loud[j] or (j + 3 < n and loud[j + 1:j + 4].any())):
            j += 1
        dur = (j - i) * hop / rate
        before = rel[max(0, i - 10):i]
        after = rel[j:j + 10]
        quiet_around = (i < 2 or (before < -38).all()) and (j > n - 2 or (after < -38).all())
        if dur < 0.09 and quiet_around and rel[i:j].max() > -18 and in_word[i:j].mean() < 0.5:
            problems.append(f'burst at {t(i):.2f} s')
        i = j
    # 1b. a hiccup: a short loud sound (under 80 ms) between words, which may follow the end of a
    # word directly (the case found by ear in 68 aim 06b: 40 ms at full level after "disgusting",
    # then digital silence)
    strong = rel > -20
    i = 0
    while i < n:
        if not strong[i]:
            i += 1
            continue
        j = i
        while j < n and (strong[j] or (j + 2 < n and strong[j + 1:j + 3].any())):
            j += 1
        dur = (j - i) * hop / rate
        if dur <= 0.08 and rel[i:j].max() > -10 and in_word[i:j].mean() < 0.3 and 0 < i and j < n - 1:
            problems.append(f'hiccup at {t(i):.2f} s')
        i = j
    # 1c. a sound that stops dead: from near full level to silence within 10 ms, between words
    for k in range(2, n - 2):
        if rel[k] > -10 and rel[k + 2] < rel[k] - 40 and not in_word[k + 2] and k + 2 < n - 3:
            problems.append(f'stops dead at {t(k):.2f} s')
            break
    # 2. a stutter: a word said twice in a row that the text does not repeat
    heard = [re.sub(r"[^a-z']", '', w[0].lower()) for w in ws]
    for k in range(1, len(heard)):
        if heard[k] and heard[k] == heard[k - 1]:
            same = words(heard[k])   # the text's own repeats ('She's... She's dead!') are not stutters
            raw = [w for w in re.findall(r"[a-z']+", spoken(expected).lower())]
            if same and not any(exp[m:m + 2] == same * 2 for m in range(len(exp))) and not any(raw[m:m + 2] == [heard[k]] * 2 for m in range(len(raw))):
                problems.append(f'"{heard[k]}" twice at {ws[k][1]:.2f} s')
    # 3. a word the recogniser is unsure of, or one that is stretched out
    for w in ws:
        letters = len(re.sub(r'[^A-Za-z]', '', w[0]))
        known = [p for p in words(w[0]) if p in exp]   # a dialect or foreign word the recogniser cannot know is left to the word match
        if len(w) > 3 and w[3] < 0.25 and letters > 1 and known:
            problems.append(f'unclear "{w[0].strip()}" at {w[1]:.2f} s')
        if w[2] - w[1] > max(1.1, 0.15 * letters + 0.5):
            problems.append(f'stretched "{w[0].strip()}" at {w[1]:.2f} s')
    # 4. a long gap inside the line
    for a_, b_ in zip(ws, ws[1:]):
        if b_[1] - a_[2] > 1.0:
            problems.append(f'gap of {b_[1] - a_[2]:.1f} s at {a_[2]:.2f} s')
    # 5. a click: a big sample jump where it is otherwise quiet
    d = np.abs(np.diff(x))
    local = np.sqrt(np.convolve(x ** 2, np.ones(220) / 220, 'same'))[1:]
    clicks = np.where((d > 0.6) & (local < 0.06))[0]
    if len(clicks):
        problems.append(f'click at {clicks[0] / rate:.2f} s')
    # 6. a dropout: the sound vanishes for 10-40 ms in the middle of a word the recogniser is unsure of
    # (a stop consonant alone looks the same, so a clearly heard word is not counted)
    for w in ws:
        if len(w) > 3 and w[3] >= 0.6:
            continue
        a_, b_ = int(w[1] * rate / hop) + 2, int(w[2] * rate / hop) - 2
        if b_ - a_ < 6:
            continue
        seg = rel[a_:b_]
        lo = np.where(seg < -40)[0]
        if len(lo) and 2 <= len(lo) <= 8 and seg.max() > -15 and lo[0] > 1 and lo[-1] < len(seg) - 2 and (np.diff(lo) == 1).all():
            problems.append(f'dropout in "{w[0].strip()}" at {t(a_ + lo[0]):.2f} s')
    # 7. the ends: nothing of the cut name left over, no word cut off
    if ws:
        if part == 'b':
            k = int(max(0.0, ws[0][1] - 0.06) * rate / hop)
            if k > 2 and rel[:k].max() > -22:
                problems.append(f'sound before the first word ({ws[0][1]:.2f} s)')
        if part == 'a':
            k = int((ws[-1][2] + 0.1) * rate / hop)
            if k < n - 2 and rel[k:].max() > -22:
                problems.append('sound after the last word')
    if rel[-3:].max() > -20:
        problems.append('ends abruptly')
    # a part cut before the name ends in a short fade: it must already be quiet where the fade starts
    if part == 'a':
        sounding = np.where(rel > -45)[0]
        if len(sounding) > 8 and rel[sounding[-1] - 7:sounding[-1] - 4].max() > -12:
            problems.append('cut while loud')
    return problems


def check_files(models, item):
    """The artefact check of a line's present files (whole line or parts a / b)."""
    parts = split_member(item['text'])
    found = []
    for f in item.get('files', []):
        part = re.match(r'\d+([ab])?', os.path.basename(f)).group(1) or ''
        expect = spoken(item['text']) if not part else (parts[0] if part == 'a' else parts[1])
        x, r = read_u8_wav(voice_path(f))
        heard, ws = models.hear(x, r, timestamps=True)
        probs = artefacts(x, r, ws, expect, part)
        if part and edge_problem(expect, heard, part):
            probs.append(edge_problem(expect, heard, part))
        found += [f'{part}: {q}' if part else q for q in probs]
    return found


def judge(models, voice, u8, expected, part=''):
    x = u8_float(u8)
    heard, ws = models.hear(x, RATE, timestamps=True)
    match = text_match(expected, heard)
    sim = float(models.emb(x, RATE) @ voice.centroid)
    a0, a1 = active_span(x, RATE)
    seconds = (a1 - a0) / RATE
    chars = len(re.sub(r'[^A-Za-z]', '', expected))
    pace = (chars / max(seconds, 0.1)) / voice.chars_per_s   # 1 = the merc's own speaking rate
    clipped = float(np.mean((u8 <= 1) | (u8 >= 254)))
    problems = []
    if match < 0.8:
        problems.append(f'words {match:.2f}')
    if sim < voice.self_sim - 0.2:
        problems.append(f'voice {sim:.2f}')
    if not 0.6 <= pace <= 1.6:
        problems.append(f'pace {pace:.2f}')
    if clipped > 0.03:
        problems.append(f'clipping {clipped:.3f}')
    problems += artefacts(x, RATE, ws, expected, part)
    score = sim + 0.6 * match - 0.3 * max(0.0, abs(np.log(pace)) - 0.3) - 2 * max(0.0, clipped - 0.03)
    return {'heard': heard, 'words': round(match, 3), 'voice': round(sim, 3), 'pace': round(pace, 2),
            'seconds': round(len(u8) / RATE, 2), 'clipped': round(clipped, 4), 'problems': problems, 'score': score}


def make_line(models, voice, prompt, denoise, item, takes, tag):
    text = spoken(item['text'])
    parts = split_member(item['text'])
    say = stand_in_text(parts) if parts else text
    os.makedirs(os.path.join(WORK, 'takes', str(voice.merc)), exist_ok=True)
    tried = []
    for round_ in range(2):
        for k, take in enumerate(models.speak(prompt, say, takes, denoise, 7 + 100 * round_ + zlib.crc32(tag.encode()) % 1000)):
            n = len(tried)
            whole_u8 = to_game(take, MODEL_RATE, voice.level)
            write_u8_wav(os.path.join(WORK, 'takes', str(voice.merc), f'{tag} take{n}.wav'), whole_u8)
            whole = judge(models, voice, whole_u8, say)
            res = {'take': n, 'whole': whole, 'parts': {}, 'problems': list(whole['problems']), 'score': whole['score']}
            if parts:
                pieces, why = cut_member(models, take, parts)
                if pieces is None:
                    res['problems'].append(why)
                    res['score'] -= 9
                    tried.append(res)
                    continue
                for p, audio in pieces.items():
                    expect = parts[0] if p == 'a' else parts[1]
                    u8 = to_game(audio, MODEL_RATE, voice.level)
                    write_u8_wav(os.path.join(WORK, 'takes', str(voice.merc), f'{tag} take{n}{p}.wav'), u8)
                    heard, pws = models.hear(u8_float(u8), RATE, timestamps=True)
                    match = text_match(expect, heard)
                    edge = edge_problem(expect, heard, p)
                    res['problems'] += [f'{p}: {q}' for q in artefacts(u8_float(u8), RATE, pws, expect, p)]
                    res['parts'][p] = (u8, {'heard': heard, 'words': round(match, 3), 'seconds': round(len(u8) / RATE, 2),
                                            'clipped': round(float(np.mean((u8 <= 1) | (u8 >= 254))), 4)})
                    if match < 0.8:
                        res['problems'].append(f'{p}: words {match:.2f}')
                    if edge:
                        res['problems'].append(f'{p}: {edge}')
                    res['score'] += 0.3 * match
            else:
                res['parts'][''] = (whole_u8, whole)
            tried.append(res)
        if any(not t['problems'] for t in tried):
            break
    good = [t for t in tried if t['parts']]
    if not good:
        return None, tried
    best = max(good, key=lambda t: (not t['problems'], t['score']))
    return best, tried


def target_path(merc, item, part):
    kind, line = item['kind'], item['line']
    name = f'{line:02d}{part} {WHAT[kind][line]}_gen.wav'
    sub = os.path.join(kind, 'generated-alt') if item.get('target') == 'alternative' else kind
    return os.path.join(str(merc), sub, name)


def write_block(merc, entry):
    folder = numbered_voice_folder(merc)
    root = read_voice_table(folder)
    authored = voice_cues(root, include_generated=False)
    generated = []
    for item in entry['lines']:
        if item.get('target') == 'alternative' or not item.get('files'):
            continue
        key = (item['kind'], str(item['line']))
        if key not in authored:
            generated.append((key, item['text'], item['situation']))
    write_generated_cues(folder, root, generated)

def made_key(item, ref):
    return hashlib.sha1(json.dumps([item['text'], item.get('target'), ref['clips'], ref['denoise'], SETTINGS]).encode()).hexdigest()[:16]


# ---- names ----------------------------------------------------------------------------------------
# A merc says another merc's name inside a line built as part a + name + part b (A.I.M. 5, 6, 12,
# end of day 5, and the informers' 8-11). The game takes the name from NAMES\<speaker>, entry
# <named>.VOC. --name-sets fills what is missing for the nine added mercs, both ways:
#   - every original merc (0-59) whose texts have such lines needs the nine added names (Deadly
#     Games recorded them only for eight speakers; those real ones are in voices\<speaker>\names);
#   - every added merc needs the names of all mercs it can talk about (0-59 and the other added).
# Original speakers are cloned from their Jagged Alliance 1 recordings on the disc (JA_CD_ROOT):
# their own name call-outs (NAMES\<n>) and A.I.M. / field / end-of-day lines with the texts of the
# installed game (JA_INSTALL). The host appends the files to the disc archive, which has 80 places.
DISC = os.environ.get('JA_CD_ROOT', os.path.normpath(os.path.join(HERE, '..', '..', 'temp', 'disc')))
INSTALL = os.environ.get('JA_INSTALL', r'D:\Games\Jagged Alliance')
ADDED = list(range(67, 76))
NAME_SAY = {69: 'Postie', 73: 'Dyno'}   # how the TTS is told to say a name, where the short name is not enough


def read_archive(path):
    data = open(path, 'rb').read()
    used = int.from_bytes(data[20:24], 'little')
    out = {}
    for i in range(1, used):
        e = i * 32
        name = data[e:e + 16].split(b'\0')[0].decode('latin1').upper()
        off, size = int.from_bytes(data[e + 16:e + 20], 'little'), int.from_bytes(data[e + 20:e + 24], 'little')
        out[name] = data[off:off + size]
    return out, used


def voc_samples(b):
    """8-bit samples of a Creative Voice file (sound blocks), as floats, and the rate."""
    at, parts, rate = int.from_bytes(b[20:22], 'little'), [], RATE
    while at < len(b) and b[at] != 0:
        t, n = b[at], int.from_bytes(b[at + 1:at + 4], 'little')
        if t == 1:
            rate = round(1000000 / (256 - b[at + 4]))
            parts.append(b[at + 6:at + 4 + n])
        elif t == 2:
            parts.append(b[at + 4:at + 4 + n])
        at += 4 + n
    x = (np.frombuffer(b''.join(parts), np.uint8).astype(np.float32) - 128) / 128
    return x, (22050 if abs(rate - 22050) < 400 else 11025 if abs(rate - 11025) < 300 else rate)


def edt_text(file, per_merc, merc, line):
    path = os.path.join(INSTALL, 'EDT', file)
    b = open(path, 'rb').read()
    rec = b[(merc * per_merc + line) * 200:(merc * per_merc + line + 1) * 200]
    s = ''
    for c in rec:
        if not c:
            break
        s += chr(32 if c == 32 else c - 1)
    return s.strip()


def member_speakers():
    """Original mercs whose own texts have a line with MEMBER in it (they can say a name)."""
    out = set()
    for file, n, lines in (('AIMQUOTE.EDT', 14, (5, 6, 12)), ('PSTQUOTE.EDT', 15, (5, 8, 9, 10, 11))):
        for m in range(60):
            if any('MEMBER' in edt_text(file, n, m, l) for l in lines):
                out.add(m)
    return sorted(out)


class OriginalVoice:
    """An original merc's real voice from the disc: name call-outs and spoken lines."""
    def __init__(self, models, merc):
        self.merc = merc
        names, self.used = read_archive(os.path.join(DISC, 'NAMES', str(merc)))
        self.names = {}
        for entry, b in names.items():
            m = re.match(r'(\d+)\.VOC$', entry)
            if m and b[:19] == b'Creative Voice File':
                self.names[int(m.group(1))] = voc_samples(b)
        self.lines, self.parts = [], {}
        for kind, file, n in (('AIM', 'AIMQUOTE.EDT', 14), ('DAY', 'DAYQUOTE.EDT', 33), ('PST', 'PSTQUOTE.EDT', 15)):
            p = os.path.join(DISC, kind, str(merc))
            if not os.path.exists(p):
                continue
            arch, _ = read_archive(p)
            for entry, b in arch.items():
                m = re.match(rf'{merc}{kind}(\d+)([AB]?)\.8$', entry)
                if not m:
                    continue
                x = (np.frombuffer(b, np.uint8).astype(np.float32) - 128) / 128
                line, part = int(m.group(1)), m.group(2).lower()
                text = spoken(edt_text(file, n, merc, line))
                if part:
                    self.parts[(kind, line, part)] = (x, text)
                elif text and 'MEMBER' not in text and not (kind == 'DAY' and line in (9, 10, 30)):
                    self.lines.append((x, text, f'{kind} {line}'))
        self.name_embs = {k: models.emb(x, r) for k, (x, r) in self.names.items()}
        self.line_embs = [models.emb(x, RATE) for x, _, _ in self.lines]
        allv = list(self.name_embs.values()) + self.line_embs
        self.centroid = torch.nn.functional.normalize(torch.stack(allv).mean(0), dim=0)
        nv = list(self.name_embs.values())
        self.name_centroid = torch.nn.functional.normalize(torch.stack(nv).mean(0), dim=0) if nv else self.centroid
        self.name_self = float(np.median([float(e @ self.name_centroid) for e in nv])) if nv else 0.5
        self.name_level, self.name_seconds, leads, tails = name_stats(list(self.names.values()))
        self.lead_ms, self.tail_ms = leads, tails


def own_names(merc):
    """{named merc: path} of the real (Deadly Games) name recordings in voices\\<merc>\\names."""
    out = {}
    for p in glob.glob(os.path.join(numbered_voice_folder(merc), 'names', '*.wav')):
        if '_gen.wav' not in p:
            out[int(os.path.basename(p).split(' ')[0])] = p
    return out


class FolderNames:
    """Like OriginalVoice, for an added merc whose real name recordings are in the voices folder."""
    def __init__(self, models, merc):
        self.merc = merc
        self.names = {n: read_u8_wav(p) for n, p in sorted(own_names(merc).items())}
        self.name_embs = {k: models.emb(x, r) for k, (x, r) in self.names.items()}
        nv = list(self.name_embs.values())
        self.name_centroid = torch.nn.functional.normalize(torch.stack(nv).mean(0), dim=0)
        self.name_self = float(np.median([float(e @ self.name_centroid) for e in nv]))
        self.name_level, self.name_seconds, self.lead_ms, self.tail_ms = name_stats(list(self.names.values()))


def name_stats(clips):
    levels, secs, leads, tails = [], [], [], []
    for x, r in clips:
        a0, a1 = active_span(x, r)
        if a1 <= a0:
            continue
        levels.append(float(np.sqrt(np.mean(x[a0:a1] ** 2))))
        secs.append((a1 - a0) / r)
        leads.append(a0 / r * 1000)
        tails.append((len(x) - a1) / r * 1000)
    if not levels:
        return 0.25, 0.5, 20, 60
    return float(np.median(levels)), float(np.median(secs)), float(np.median(leads)), float(np.median(tails))


def accepted_spellings(models, mercs_by_id):
    """What the recogniser writes for each name when real voices say it (Deadly Games' own name
    recordings in voices\\<n>\\names), plus the short name itself."""
    acc = {m: {mercs_by_id[m]['shortName'].lower()} for m in mercs_by_id if m < 99}
    for folder in glob.glob(os.path.join(VOICES, '*', 'names')):
        for p in glob.glob(os.path.join(folder, '*.wav')):
            if '_gen.wav' in p:
                continue
            n = int(os.path.basename(p).split(' ')[0])
            x, r = read_u8_wav(p)
            h = ' '.join(words(models.hear(x, r)))
            if h and n in acc:
                acc[n].add(h)
    return acc


def name_ok(heard, merc, acc):
    h = ' '.join(words(heard))
    return h in acc.get(merc, set()) or any(difflib.SequenceMatcher(None, h, a).ratio() >= 0.75 for a in acc.get(merc, set()))


def make_name_sets(models, doc, mercs_by_id, takes, want, force, recheck, dry):
    sets = doc.setdefault('nameSets', {})
    acc = accepted_spellings(models, mercs_by_id)
    speakers = member_speakers()
    plan = []
    for s in speakers:
        have = {int(os.path.basename(p).split(' ')[0]) for p in glob.glob(os.path.join(numbered_voice_folder(s), 'names', '*.wav')) if '_gen.wav' not in p}
        need = [m for m in ADDED if m not in have]
        if need:
            plan.append((s, need))
    for m in ADDED:
        have = {int(os.path.basename(p).split(' ')[0]) for p in glob.glob(os.path.join(numbered_voice_folder(m), 'names', '*.wav')) if '_gen.wav' not in p}
        need = [n for n in list(range(60)) + ADDED if n != m and n not in have]
        if need:
            plan.append((m, need))
    log(f'name sets: {len(plan)} speakers, {sum(len(n) for _, n in plan)} names missing')
    for speaker, need in plan:
        if want and str(speaker) not in want:
            continue
        key = str(speaker)
        entry = sets.setdefault(key, {'speaker': mercs_by_id[speaker]['name'], 'names': {}})
        if dry:
            log(f'  {speaker} {mercs_by_id[speaker]["shortName"]}: {len(need)} names: {need}')
            continue
        if speaker < 60:
            ov = OriginalVoice(models, speaker)
            room = 80 - ov.used
            entry['archivePlacesFree'] = room
            if len(need) > room:
                log(f'  {speaker}: NAMES archive has {room} free places for {len(need)} names; the host leaves out the last {len(need) - room}')
            ref_clips = ref_for_original(models, ov, mercs_by_id, acc)
            cent, ncent = ov.centroid, ov.name_centroid
            floor = ov.name_self - 0.25   # real name clips of this speaker sit around name_self
            level, nsec, lead, tail = ov.name_level, ov.name_seconds, ov.lead_ms, ov.tail_ms
            entry['source'] = 'Jagged Alliance 1 recordings on the disc (NAMES, AIM, DAY, PST)'
        elif len(own_names(speaker)) >= 8:   # an added merc with Deadly Games name recordings (Buzz)
            ov = FolderNames(models, speaker)
            ref_clips = ref_for_original(models, ov, mercs_by_id, acc)
            cent, ncent = ov.name_centroid, ov.name_centroid
            floor = ov.name_self - 0.25
            level, nsec, lead, tail = ov.name_level, ov.name_seconds, ov.lead_ms, ov.tail_ms
            entry['source'] = 'Deadly Games name recordings of this merc (voices\\<merc>\\names)'
        else:
            voice = Voice(models, speaker, doc['mercs'][key])
            # the reference chosen before, if its clips are still there: the choice depends on
            # similarity scores that can differ in the last digit between runs
            by_what = {os.path.relpath(c['path'], VOICES): c for c in voice.clips}
            before = entry.get('reference', {}).get('clips', [])
            if before and all(w in by_what for w in before):
                ref_clips = [dict(by_what[w], what=w) for w in before]
            else:
                ref_clips = ref_for_added(voice)
            cent = ncent = voice.centroid
            floor = 0.15   # a half-second clip scores well below whole lines: Leon's real names average 0.38 against his lines, Buzz's 0.23
            dg = [read_u8_wav(p) for p in glob.glob(os.path.join(VOICES, '*', 'names', '*.wav')) if '_gen.wav' not in p][:200]
            level, nsec, lead, tail = name_stats(dg)
            level = voice.level * 1.1
            entry['source'] = 'Deadly Games recordings of this merc (voices\\<merc>\\aim, day, pst)'
        x, r, t = join(ref_clips, gap=0.35)
        prompt = models.prompt(x, r, t)
        entry['reference'] = {'clips': [c['what'] for c in ref_clips], 'text': t}
        made_ref = hashlib.sha1(json.dumps([t, SETTINGS, 'names v2 duration 1.25']).encode()).hexdigest()[:12]
        for named in need:
            nk = str(named)
            item = entry['names'].setdefault(nk, {'named': mercs_by_id[named]['shortName']})
            say = item.get('say') or NAME_SAY.get(named) or mercs_by_id[named]['shortName']
            item['say'] = say
            rel = os.path.join(str(speaker), 'names', f'{named:02d} {fileSafe(mercs_by_id[named]["shortName"])}_gen.wav')
            mk = hashlib.sha1(json.dumps([say, made_ref]).encode()).hexdigest()[:16]
            full = voice_path(rel)
            if os.path.exists(full) and item.get('made') == mk and not force:
                if not recheck:
                    continue
                xx, rr = read_u8_wav(full)
                heard, ws = models.hear(xx, rr, timestamps=True)
                probs = artefacts(xx, rr, ws, say) + ([] if name_ok(heard, named, acc) else [f'heard "{heard}"'])
                if not probs and item.get('qc', {}).get('ok', True):
                    continue
                probs = probs or ['earlier: ' + '; '.join(item['qc'].get('problems', []))]
                log(f'  {speaker} name {named}: {"; ".join(probs)}; again')
                item.setdefault('regenerated', []).append('; '.join(probs))
            best = None
            for round_ in range(5):   # '.', then '!' and ',' (other intonation), then without the length limit
                dur = nsec * 1.25 + 0.1 if round_ < 3 else None
                for k, take in enumerate(models.speak(prompt, say + '.!,.!'[round_], takes, True, 300 + named + 37 * round_ + speaker, duration=dur)):
                    u8 = to_game(take, MODEL_RATE, level, lead_ms=lead, tail_ms=tail)
                    xf = u8_float(u8)
                    heard, ws = models.hear(xf, RATE, timestamps=True)
                    a0, a1 = active_span(xf, RATE)
                    sec = (a1 - a0) / RATE
                    sim = float(models.emb(xf, RATE) @ ncent)
                    probs = artefacts(xf, RATE, ws, say)
                    if not name_ok(heard, named, acc):
                        probs.append(f'heard "{heard}"')
                    if sim < floor:
                        probs.append(f'voice {sim:.2f}')
                    if not 0.55 * nsec <= sec <= 1.7 * nsec:
                        probs.append(f'length {sec:.2f} s (real names {nsec:.2f} s)')
                    score = (not probs, sim - 0.3 * abs(np.log(max(sec, 0.05) / nsec)))
                    write_u8_wav(os.path.join(WORK, 'takes', 'names', str(speaker), f'{named:02d} r{round_}t{k}.wav'), u8)
                    if best is None or score > best[0]:
                        best = (score, u8, heard, sim, sec, probs)
                if best[0][0]:
                    break
            _, u8, heard, sim, sec, probs = best
            if os.path.exists(full) and '_gen.wav' not in full:
                raise SystemExit(f'refusing to overwrite {full}')
            write_u8_wav(full, u8)
            item.update({'file': rel, 'made': mk, 'voice': 'synthetic',
                         'qc': {'ok': not probs, 'heard': heard, 'voice': round(sim, 3), 'seconds': round(sec, 2), 'problems': probs}})
            log(f'  {speaker} says {named:02d} {say}: {"ok " if not probs else "WEAK"} heard "{heard}" voice {sim:.2f} {sec:.2f} s {"; ".join(probs)}')
        json.dump(doc, open(LINES_JSON, 'w', encoding='utf-8'), indent=2, ensure_ascii=True)


def fileSafe(s):
    return re.sub(r'\s+', ' ', re.sub(r"[^A-Za-z0-9 .'-]+", ' ', s)).strip()


def ref_for_original(models, ov, mercs_by_id, acc):
    """About ten of the speaker's own name call-outs (clearly recognised), so that the clone says
    names the way this speaker does. (Tried on Needle, Larry and Stella: adding a spoken line or
    using 16 names was no closer to the held-out real names.)"""
    clips = []
    for n, (x, r) in sorted(ov.names.items()):
        if n not in mercs_by_id or n >= 60:
            continue
        if not name_ok(models.hear(x, r), n, acc):
            continue
        clips.append({'x': x, 'rate': r, 'text': mercs_by_id[n]['shortName'] + '.', 'what': f'NAMES\\{ov.merc} {n:02d}.VOC', 'seconds': len(x) / r})
        if len(clips) >= 10 or sum(c['seconds'] + 0.35 for c in clips) > 16:
            break
    return clips


def ref_for_added(voice):
    """The added merc has no name call-outs of its own: its short field calls (one to four words),
    which are said the way a name is called out, then one longer line for the voice."""
    short = sorted([c for c in voice.usable() if c['seconds'] <= 1.8], key=lambda c: -c['typical'])[:8]
    longer = sorted([c for c in voice.usable() if 3 < c['seconds'] < 7], key=lambda c: -c['typical'])[:1]
    return [dict(c, what=os.path.relpath(c['path'], VOICES)) for c in short + longer]


# ---- main -----------------------------------------------------------------------------------------
def main():
    ap = argparse.ArgumentParser(description='Speak generated-lines.json with cloned voices (synthetic).')
    ap.add_argument('--merc', default='')
    ap.add_argument('--only', default='', help='e.g. "aim 5,day 11"')
    ap.add_argument('--force', action='store_true')
    ap.add_argument('--takes', type=int, default=4)
    ap.add_argument('--reselect', action='store_true')
    ap.add_argument('--name-sets', action='store_true', help='speak the missing name call-outs (see the names section)')
    ap.add_argument('--dry', action='store_true')
    ap.add_argument('--recheck', action='store_true', help='run the artefact check over existing generated files and speak flagged lines again')
    args = ap.parse_args()
    doc = json.load(open(LINES_JSON, encoding='utf-8'))
    mercs_by_id = {m['id']: m for m in json.load(open(os.path.join(DATA, 'mercs.json'), encoding='utf-8'))['mercs']}
    table_path = os.path.join(DATA, 'stringtable.xml')
    if os.path.isfile(table_path):
        table = {key.get('ID'): key.findtext('English') for key in ElementTree.parse(table_path).iter('Key')}
        for merc in mercs_by_id.values():
            for field in ('name', 'shortName'):
                merc[field] = table.get(merc[field], merc[field])
    only = {s.strip() for s in args.only.split(',') if s.strip()}
    want = {s.strip() for s in args.merc.split(',') if s.strip()}
    models = Models()
    summary = []
    for merc, entry in doc['mercs'].items():
        if args.name_sets:
            break
        if want and merc not in want:
            continue
        log(f'== {merc} {entry["name"]}')
        voice = (OriginalMercVoice if int(merc) < 60 else Voice)(models, int(merc), entry)
        log(f'  {len(voice.real)} real recordings, {len(voice.usable())} usable as reference; real lines vs own voice {voice.self_sim:.3f}, level {voice.level:.3f}, {voice.chars_per_s:.1f} letters/s')
        clips, denoise, ref = choose_reference(models, voice, entry, args.reselect)
        log(f'  reference: {ref["how"]}, denoise {denoise}: ' + ' + '.join(os.path.basename(p) for p in ref['clips']))
        x, r, t = join(clips)
        prompt = models.prompt(x, r, t)
        done = weak = 0
        for item in entry['lines']:
            key = f"{item['kind']} {item['line']}"
            if only and key not in only:
                continue
            item['voice'] = 'synthetic'
            mk = made_key(item, ref)
            have = item.get('files') and all(os.path.exists(voice_path(f)) for f in item['files'])
            if have and item.get('made') == mk and not args.force:
                if not args.recheck:
                    continue
                found = check_files(models, item)
                if not found:
                    continue
                log(f'  {key}: artefact check: {"; ".join(found)}; speaking it again')
                item.setdefault('regenerated', []).append('; '.join(found))
            real_here = [rr for rr in voice.real if (rr[0], rr[1]) == (item['kind'], item['line'])]
            if real_here and item.get('target') != 'alternative':
                log(f'  {key}: has a real recording ({os.path.basename(real_here[0][3])}), skipped')
                continue
            if len(spoken(item['text'])) > 199 or re.search(r'[^\x20-\x7e]', item['text']):
                log(f'  {key}: text too long or not plain ASCII, skipped')
                continue
            if args.dry:
                log(f'  {key}: would speak {item["text"]}')
                continue
            best, tried = make_line(models, voice, prompt, denoise, item, args.takes, f"{item['kind']}{item['line']:02d}")
            if best is None:
                log(f'  {key}: no usable take ({"; ".join(p for t_ in tried for p in t_["problems"])})')
                item['qc'] = {'ok': False, 'problems': sorted({p for t_ in tried for p in t_['problems']})}
                weak += 1
                continue
            for f in item.get('files', []):   # earlier generated files of this line
                fp = voice_path(f)
                if os.path.exists(fp) and '_gen.wav' in f:
                    os.remove(fp)
            w = best['whole']
            files, qc = [], {'ok': not best['problems'], 'takesTried': len(tried), 'problems': best['problems'],
                             **{k: w[k] for k in ('heard', 'words', 'voice', 'pace', 'seconds', 'clipped')}}
            for p, (u8, j) in best['parts'].items():
                rel = target_path(merc, item, p)
                full = voice_path(rel)
                if os.path.exists(full) and os.path.normcase(full) not in generated_paths(entry):
                    raise SystemExit(f'refusing to overwrite {full}')
                write_u8_wav(full, u8)
                files.append(rel)
                if p:
                    qc.setdefault('parts', {})[p] = {k: v for k, v in j.items() if k not in ('problems', 'score')}
            item['files'], item['qc'], item['made'] = files, qc, mk
            done += 1
            weak += bool(best['problems'])
            log(f"  {key}: {'ok ' if not best['problems'] else 'WEAK'} words {w['words']:.2f} voice {w['voice']:.2f} pace {w['pace']:.2f} "
                f"{'/'.join(str(j['seconds']) for _, j in best['parts'].values())} s  heard: {' | '.join(j['heard'] for _, j in best['parts'].values())}")
        if not args.dry:
            write_block(int(merc), entry)
            json.dump(doc, open(LINES_JSON, 'w', encoding='utf-8'), indent=2, ensure_ascii=True)
        summary.append(f'{merc} {entry["name"]}: {done} lines spoken, {weak} weak')
    if args.name_sets:
        make_name_sets(models, doc, mercs_by_id, args.takes, want, args.force, args.recheck, args.dry)
    for s in summary:
        log(s)


if __name__ == '__main__':
    if '--custom' in sys.argv:
        import runpy
        sys.argv.remove('--custom')
        runpy.run_path(os.path.join(HERE, 'generate-custom-voices.py'), run_name='__main__')
    else:
        main()
