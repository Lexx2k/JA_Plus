"""Match HD custom takes to their pack and restore deficient bandwidth or noisy pauses.
Use the local VoiceStudio Python and pass --studio-dir pointing to the LavaSR checkout,
its weights, vocos-matcha, and dependencies used for the game's HD restoration.
Without --apply the command reports the proposed changes.
"""
import argparse
from pathlib import Path
import sys
import json
import numpy as np
from scipy.signal import butter, sosfiltfilt, resample_poly, welch, stft
from scipy.ndimage import uniform_filter1d
import soundfile as sf
import torch

RATE = 24000
DEVICE = "cuda" if torch.cuda.is_available() else "cpu"
BAND = butter(3, (160, 6800), btype="bandpass", fs=RATE, output="sos")
HOP = 480

def filtered(a, freq, kind, rate=RATE, order=4):
    return sosfiltfilt(butter(order, freq, btype=kind, fs=rate, output="sos"), a).astype(np.float32)


def rms(a):
    return np.sqrt(np.mean(a*a))


def level(a, b):
    return 20*np.log10(max(1e-9, rms(a)) / max(1e-9, rms(b)))


def loudness_band(a):
    return filtered(a, (150, 5200), "bandpass")


def bandwidth(a):
    f,p = welch(a, RATE, nperseg=min(1024,len(a)))
    band = np.array([p[(f>=lo)&(f<hi)].sum() for lo,hi in
                     [(250,1300),(1300,3500),(3500,5000),(5000,6500),(6500,8500),(8500,11000)]])
    return (10*np.log10(np.maximum(1e-13,band)/max(1e-12,band.sum()))).round(1)


class Studio:
    def __init__(self, studio):
        for directory in ("LavaSR-main", "vocos-matcha", "dependencies"):
            sys.path.insert(0, str(studio / directory))
        from LavaSR.enhancer.enhancer import LavaBWE
        from LavaSR.denoiser.denoiser import LavaDenoiser
        weights = studio / "weights"
        self.enhancer = LavaBWE(str(weights / "enhancer_v2"), device=DEVICE)
        self.denoiser = LavaDenoiser(str(weights / "denoiser/denoiser.bin"), device=DEVICE)

    @torch.inference_mode()
    def extend(self, clean, crossover=4300, strength=.65, denoise=.30):
        # Pad outside the recording so short cues get a complete onset and tail.
        padding = 6144
        source = np.pad(clean, (padding,padding), mode="constant")
        if denoise:
            narrow = resample_poly(source, 2, 3)
            cleaner = self.denoiser.infer(torch.from_numpy(narrow[None].copy()).to(DEVICE))[0].cpu().numpy()
            cleaner = resample_poly(cleaner,3,2)
            cleaner = np.pad(cleaner, (0,max(0,len(source)-len(cleaner))))[:len(source)]
            # Keep original midband and articulation even when the denoiser suppresses them.
            mid_difference = filtered(cleaner-source, (110,3500), "bandpass")
            source = source + denoise * mid_difference
        src48 = resample_poly(source,2,1)
        sample = torch.from_numpy(src48[None].copy()).to(DEVICE)
        novel = self.enhancer.bwe_model(sample)[0].cpu().numpy()
        novel = np.pad(novel, (0,max(0,len(src48)-len(novel))))[:len(src48)]
        novel = resample_poly(novel,1,2)[padding:padding+len(clean)]
        source = source[padding:padding+len(clean)]
        added = filtered(novel, crossover, "highpass")
        voiced = loudness_band(source)
        envelope = np.sqrt(np.maximum(0., uniform_filter1d(voiced*voiced, size=361)))
        gate = np.minimum(1.,envelope/max(1e-7,.23*np.quantile(envelope,.95)))
        added *= gate*gate
        fraction = rms(added)/max(1e-7,rms(voiced))
        return source + min(strength,.33/max(1e-7,fraction)) * added



def sample_bed(audio):
    mid = sosfiltfilt(BAND, audio)
    blocks = mid[:len(mid)//HOP*HOP].reshape(-1,HOP)
    env = np.sqrt(np.mean(blocks**2,axis=1))
    speech=np.quantile(env,.90)
    words=np.flatnonzero(env > .16*speech)
    if words.size==0:
        return None
    left=np.arange(0,max(0,words[0]-1))
    right=np.arange(min(len(env),words[-1]+2),len(env))
    options=[idx for idx in (left,right) if len(idx)>=3]
    for idx in sorted(options,key=len,reverse=True):
        levels=20*np.log10(np.maximum(1e-7,env[idx]))
        spread=np.quantile(levels,.90)-np.quantile(levels,.10)
        floor=np.median(levels)
        if -52 < floor and spread < 7 and (20*np.log10(speech)-floor)<31:
            return int(idx[0]*HOP), int((idx[-1]+1)*HOP), float(floor)
    return None



def presence(x):
    # Compare voiced frames. An order full of S sounds should not brighten the whole pack.
    f, _, z = stft(x, RATE, nperseg=600, noverlap=360)
    power = abs(z) ** 2
    body = power[(f >= 220) & (f < 1300)].sum(axis=0)
    upper = power[(f >= 1300) & (f < 4200)].sum(axis=0)
    active = (body >= .11 * body.max()) & (body >= .55 * upper)
    if active.sum() < 5:
        return None
    return float(np.median(10*np.log10((upper[active]+1e-12)/(body[active]+1e-12))))


def remove_bed(studio, x, bounds):
    a, b, _ = bounds
    pad = 6144
    narrow = resample_poly(np.pad(x, (pad, pad)), 2, 3)
    with torch.inference_mode():
        estimate = studio.denoiser.infer(torch.from_numpy(narrow[None].copy()).to(DEVICE))[0].cpu().numpy()
    estimate = resample_poly(estimate, 3, 2)
    estimate = np.pad(estimate, (0, max(0, pad + len(x) - len(estimate))))[pad:pad+len(x)]
    speech = filtered(x, (160, 6800), "bandpass")
    env = np.sqrt(np.maximum(0, uniform_filter1d(speech**2, 721)))
    amount = .17 + .83 * np.clip(1-env/max(1e-7,.25*np.quantile(env,.90)),0,1)**2
    y = x + uniform_filter1d(amount, 481)*filtered(estimate-x, (120,6900), "bandpass")
    # Fade residual stationary noise only in the measured head or tail outside speech.
    gain = np.ones(len(x))
    if a == 0:
        gain[:b] = .14
        span = min(360, len(x)-b)
        gain[b:b+span] = np.linspace(.14,1,span)
    else:
        gain[a:] = .14
        span = min(360, a)
        gain[a-span:a] = np.linspace(1,.14,span)
    return y * gain


def finish(studio, path, center, apply):
    x, rate = sf.read(path, dtype="float32")
    if rate != RATE or x.ndim != 1:
        raise ValueError(f"Unexpected HD format in {path}")
    before = bandwidth(x)
    bed = sample_bed(x)
    tone = presence(x)
    actions = []
    y = x
    if before[4] < -34 and before[5] < -40:
        for strength in (.67, 1.95):
            candidate = studio.extend(x, crossover=4600, strength=strength, denoise=.15)
            after = bandwidth(candidate)
            if np.isfinite(candidate).all() and after[4] > before[4] + 2.5 and -43 <= after[4] < -10:
                y = candidate
                actions.append("bandwidth")
                break
        # Some legacy efforts have essentially no recorded upper band. Raise only
        # the model's predicted detail, with a quiet ceiling relative to the voice.
        current = bandwidth(y)
        if current[4] < -34 and current[5] < -40:
            prediction = studio.extend(x, crossover=5500, strength=1.95, denoise=0) - x
            detail = filtered(prediction, (6500, 10500), "bandpass")
            detail_level = rms(detail)
            if detail_level > rms(x) * 1e-5:
                candidate = y + min(35., .032*rms(x)/detail_level)*detail
                after = bandwidth(candidate)
                if after[4] > current[4] + 1 and after[4] < -18:
                    y = candidate
                    if "bandwidth" not in actions:
                        actions.append("bandwidth")
        # Once the source has usable detail, a modest shelf can bring a soft
        # recording into range without another layer of predicted harmonics.
        current = bandwidth(y)
        if -48 < current[4] < -34 and -50 < current[5] < -40:
            needed = min(-32.5-current[4], -38.5-current[5])
            gain = 10 ** (min(7., needed+.7)/20) - 1
            y = y + gain*filtered(y, 6100, "highpass")
            if "bandwidth" not in actions:
                actions.append("bandwidth")
    bed = sample_bed(y) or bed
    if bed:
        candidate = remove_bed(studio, y.astype("float32"), bed)
        a,b,_=bed
        if level(filtered(x,(160,6800),"bandpass")[a:b],
                 filtered(candidate,(160,6800),"bandpass")[a:b]) >= 4:
            y=candidate
            actions.append("noise floor")
    if tone is not None and center is not None and abs(center-tone) > 5.5:
        # Only a mild correction outside the pack's normal range. Keep vowels and sibilants distinct.
        adjustment = np.clip((center-tone)*.55, -3, 3)
        y = y + (10**(adjustment/20)-1)*filtered(y,(1300,4200),"bandpass")
        actions.append("presence")
    if not actions:
        return []
    y *= rms(loudness_band(x))/max(1e-8,rms(loudness_band(y)))
    peak = max(abs(y))
    if peak > .97:
        # A soft knee limits isolated peaks without lowering an entire quiet take.
        mag = abs(y)
        y = np.sign(y)*(np.minimum(mag,.83)+.14*np.tanh(np.maximum(0,mag-.83)/.14))
    # Keep authored digital silence between phrases.
    boundaries = np.flatnonzero(np.diff(np.r_[False, x==0, False])).reshape(-1,2)
    for start,end in boundaries:
        if end-start >= 240:
            y[start:end] = 0
    corr = np.corrcoef(filtered(x,(150,3650),"bandpass"),filtered(y,(150,3650),"bandpass"))[0,1]
    if len(x)!=len(y) or not np.isfinite(y).all() or corr < .94 or abs(level(loudness_band(y),loudness_band(x))) > 1:
        raise ValueError(f"Restoration changed the performance or playback level of {path}")
    if apply:
        tmp=path.with_suffix(".partial")
        sf.write(tmp,y,RATE,format="WAV",subtype="PCM_16")
        tmp.replace(path)
    return actions


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--studio-dir", type=Path, required=True)
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[2]/"game/data/voices/custom")
    parser.add_argument("--pack", help="limit the pass to a gender/style folder")
    parser.add_argument("--apply", action="store_true")
    args = parser.parse_args()
    studio = Studio(args.studio_dir.resolve())
    for directory in sorted(args.root.glob("*/*/hd")):
        pack = directory.parent.relative_to(args.root).as_posix()
        if args.pack and args.pack != pack:
            continue
        paths = sorted(directory.rglob("*.wav"))
        values = [presence(sf.read(p,dtype="float32")[0]) for p in paths if p.parent.name=="day"]
        center = np.median([v for v in values if v is not None])
        if pack=="male/Bold":
            center=presence(sf.read(directory/"day/03_gen.wav",dtype="float32")[0])
        for path in paths:
            # The player-approved reference stays available for direct comparison.
            if pack=="male/Bold" and path==directory/"day/03_gen.wav":
                continue
            result = finish(studio,path,center if path.parent.name=="day" else None,args.apply)
            if result:
                print(json.dumps([path.relative_to(args.root).as_posix(),result]),flush=True)


if __name__=="__main__":
    main()
