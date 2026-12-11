#define _CRT_SECURE_NO_WARNINGS
#include "host-platform.h"
#include "host-clock.h"
#include "host-hook.h"
#include "host-sys.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "adlmidi.h"
#define STB_VORBIS_NO_PUSHDATA_API
#include "../third_party/stb/stb_vorbis.c"

const char *HostModsDataDir(void);
int HostHdMusicEnabled(void);
unsigned char *HostReadHdVoiceWav(const char *path, unsigned long *size, unsigned long *rate);
GUEST_LABEL(loc_337940); /* total bytes of the guest's current streamed speech clip */
GUEST_LABEL(loc_337760); /* the sample of the merc voice channel (loc_5C9C0) */
GUEST_LABEL(loc_33776C); /* the sample of the streamed speech (loc_5CC6C) */

enum { AUDIO_RATE = 44100, BLOCK_FRAMES = 512, BLOCK_COUNT = 4, SAMPLE_COUNT = 32 };
enum { DONE = 2, PLAYING = 4, STOPPED = 8 };

typedef struct SampleData {
    unsigned char *bytes;
    unsigned int length;
    int queued;
} SampleData;

typedef struct Sample {
    SampleData buffers[2];
    const unsigned char *address;
    unsigned int length, rate, type, flags;
    uint64_t position;
    unsigned int loops, remaining, volume, current;
    unsigned int hd_rate;
    int used, streaming, eof, status, voice;
} Sample;

typedef struct HdVoice {
    uint64_t key;
    char file[160];
} HdVoice;

typedef struct CustomHdVoice {
    uint64_t key;
    char *path;
} CustomHdVoice;

typedef struct HdMusic {
    stb_vorbis *decoder;
    HostThread *worker;
    unsigned int frames, ready;
    int loop, cancelled, failed;
    short pcm[];
} HdMusic;

typedef struct Sequence {
    struct ADL_MIDIPlayer *player;
    HdMusic *hd;
    unsigned int hd_position;
    double volume, target_volume, volume_step;
    unsigned int volume_frames;
    volatile int status;   /* also read without the lock (HostSequenceStatus) */
} Sequence;

/* Two locks, so the synthesizer (adl_play, the longest part of a block) does not hold up the
 * game thread's sample calls: music_lock guards the sequence, its fade tail and mdi_volume, audio_lock the
 * samples, the preview and digital volumes. render_block takes one after the other, never both. */
static HostMutex *audio_lock, *music_lock;
static Sample samples[SAMPLE_COUNT];
static Sample preview;
static Sequence music;
static int output_open, hd_music;
static HdVoice *hd_voices;
static size_t hd_voice_count;
static CustomHdVoice *custom_hd_voices;
static size_t custom_hd_count;
static SampleData hd_speech_join;
static uint64_t hd_speech_key;
static unsigned int hd_speech_rate;
static char hd_speech_entry[17];
static unsigned int dig_volume = 127, mdi_volume = 127;
static int digital_driver, midi_driver, initialized;
static int effect_probe, music_probe, mute_output;
void HostInitSample(Sample *sample);

static int compare_voice_keys(const void *a, const void *b)
{
    uint64_t left = ((const HdVoice *)a)->key, right = ((const HdVoice *)b)->key;
    return (left > right) - (left < right);
}

/* An index maps the length and first 16 KiB of a legacy voice to an HD file.
 * This identifies a DOS speech stream without having to read it a second time. */
static void read_hd_voice_index(void)
{
    const char *root = HostModsDataDir();
    char path[HOST_PATH], line[256];
    if (!root || !HostPathJoin(path, sizeof path, root, "voices/hd-index.tsv")) return;
    FILE *file = fopen(path, "rb");
    const char *prefix = "";
    if (!file && HostPathJoin(path, sizeof path, root, "voices/hd/index.tsv")) {
        file = fopen(path, "rb");
        prefix = "voices/hd/";
    }
    if (!file) return;
    size_t capacity = 0;
    while (hd_voice_count < 65536 && fgets(line, sizeof line, file)) {
        char *end;
        uint64_t key = strtoull(line, &end, 16);
        if (end != line + 16 || *end++ != '\t') continue;
        end[strcspn(end, "\r\n")] = '\0';
        size_t n = strlen(end);
        if (n < 5 || n + strlen(prefix) >= sizeof hd_voices[0].file || strcmp(end + n - 4, ".ogg") ||
            (*prefix ? *end == '/' : strncmp(end, "voices/", 7) != 0) || strstr(end, "..") ||
            strspn(end, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-/.") != n) continue;
        if (hd_voice_count == capacity) {
            capacity = capacity ? capacity * 2 : 256;
            HdVoice *entries = realloc(hd_voices, capacity * sizeof *entries);
            if (!entries) break;
            hd_voices = entries;
        }
        HdVoice *entry = &hd_voices[hd_voice_count++];
        entry->key = key;
        snprintf(entry->file, sizeof entry->file, "%s%s", prefix, end);
    }
    fclose(file);
    if (hd_voice_count) {
        qsort(hd_voices, hd_voice_count, sizeof *hd_voices, compare_voice_keys);
        fprintf(stderr, "HD voice index: %zu clips\n", hd_voice_count);
    }
}

static uint64_t hd_voice_key(const void *source, unsigned int length, unsigned int total)
{
    const unsigned char *bytes = source;
    uint64_t key = UINT64_C(14695981039346656037);
    const unsigned int prefix = length < 16384 ? length : 16384;
    for (unsigned int i = 0; i < prefix; ++i)
        key = (key ^ bytes[i]) * UINT64_C(1099511628211);
    for (unsigned int shift = 0; shift < 32; shift += 8)
        key = (key ^ ((total >> shift) & 255u)) * UINT64_C(1099511628211);
    return key;
}

static int compare_custom_hd_keys(const void *a, const void *b)
{
    uint64_t left = ((const CustomHdVoice *)a)->key, right = ((const CustomHdVoice *)b)->key;
    return (left > right) - (left < right);
}

/* Custom packs register their WAVs while building the guest archives at startup. */
int HostRegisterCustomHdVoice(const unsigned char *pcm, unsigned int length, const char *path)
{
    if (initialized || length < 32) return 0;
    size_t path_size = strlen(path) + 1;
    char *copy = malloc(path_size);
    if (!copy) return 0;
    CustomHdVoice *entries = realloc(custom_hd_voices, (custom_hd_count + 1) * sizeof *entries);
    if (!entries) {
        free(copy);
        return 0;
    }
    memcpy(copy, path, path_size);
    custom_hd_voices = entries;
    custom_hd_voices[custom_hd_count++] = (CustomHdVoice){ hd_voice_key(pcm, length, length), copy };
    return 1;
}

/* Restore the HD lookup keys without having to resample the source clips
 * again. The voice loader validates the cache inputs and archives first. */
int HostWriteCustomHdVoiceIndex(FILE *file)
{
    uint32_t count = (uint32_t)custom_hd_count;
    if (fwrite(&count, sizeof count, 1, file) != 1) return 0;
    for (uint32_t i = 0; i < count; ++i) {
        const CustomHdVoice *entry = &custom_hd_voices[i];
        uint32_t length = (uint32_t)strlen(entry->path) + 1;
        if (fwrite(&entry->key, sizeof entry->key, 1, file) != 1 ||
            fwrite(&length, sizeof length, 1, file) != 1 ||
            fwrite(entry->path, 1, length, file) != length) return 0;
    }
    return 1;
}

int HostReadCustomHdVoiceIndex(FILE *file)
{
    uint32_t count;
    if (initialized || custom_hd_count || fread(&count, sizeof count, 1, file) != 1 ||
        count > 100000u) return 0;
    CustomHdVoice *entries = count ? calloc(count, sizeof *entries) : NULL;
    if (count && !entries) return 0;
    uint32_t i = 0;
    for (; i < count; ++i) {
        uint32_t length;
        if (fread(&entries[i].key, sizeof entries[i].key, 1, file) != 1 ||
            fread(&length, sizeof length, 1, file) != 1 || length < 2 ||
            length > HOST_PATH + 32u || !(entries[i].path = malloc(length)) ||
            fread(entries[i].path, 1, length, file) != length ||
            entries[i].path[length - 1] || !entries[i].path[0]) break;
    }
    if (i != count || fgetc(file) != EOF || ferror(file)) {
        for (uint32_t j = 0; j < count; ++j) free(entries[j].path);
        free(entries);
        return 0;
    }
    custom_hd_voices = entries;
    custom_hd_count = count;
    return 1;
}

/* The guest passes this name before reading the speech stream. It separates
 * a handful of clips with identical water sounds at the start. */
void HookHdSpeechEntry(HookRegs *r)
{
    hd_speech_entry[0] = '\0';
    if (!hd_voice_count || !r->eax) return;
    const char *entry = guest_ptr(r->eax);
    for (unsigned i = 0; i < sizeof hd_speech_entry - 1; ++i) {
        char c = entry[i];
        hd_speech_entry[i] = c >= 'a' && c <= 'z' ? (char)(c - ('a' - 'A')) : c;
        if (!c) return;
    }
    hd_speech_entry[sizeof hd_speech_entry - 1] = '\0';
}

static int decode_hd_voice(SampleData *output, unsigned int *rate, const void *source,
                           unsigned int length, unsigned int total, const char *entry_hint)
{
    if ((!hd_voice_count && !custom_hd_count) || !source || length < 32 || total < length) return 0;
    HdVoice key = { .key = hd_voice_key(source, length, total) };
    if (custom_hd_count) {
        CustomHdVoice query = { .key = key.key };
        const CustomHdVoice *entry = bsearch(&query, custom_hd_voices, custom_hd_count,
                                             sizeof *custom_hd_voices, compare_custom_hd_keys);
        if (entry) {
            unsigned long bytes = 0, sample_rate = 0;
            unsigned char *pcm = HostReadHdVoiceWav(entry->path, &bytes, &sample_rate);
            if (!pcm) return 0;
            *output = (SampleData){ pcm, (unsigned int)bytes, 1 };
            *rate = (unsigned int)sample_rate;
            return 1;
        }
    }
    if (!hd_voice_count) return 0;
    if (hd_speech_join.bytes && hd_speech_key == key.key) {
        *output = hd_speech_join;
        *rate = hd_speech_rate;
        hd_speech_join = (SampleData){0};
        return 1;
    }
    const HdVoice *entry = bsearch(&key, hd_voices, hd_voice_count, sizeof *hd_voices, compare_voice_keys);
    if (!entry && entry_hint && *entry_hint) {
        while (*entry_hint)
            key.key = (key.key ^ (unsigned char)*entry_hint++) * UINT64_C(1099511628211);
        entry = bsearch(&key, hd_voices, hd_voice_count, sizeof *hd_voices, compare_voice_keys);
    }
    if (!entry) return 0;
    char path[HOST_PATH];
    if (!HostPathJoin(path, sizeof path, HostModsDataDir(), entry->file)) return 0;
    FILE *file = fopen(path, "rb");
    if (!file) return 0;
    stb_vorbis *decoder = stb_vorbis_open_file(file, 1, NULL, NULL);
    if (!decoder) return 0;
    stb_vorbis_info info = stb_vorbis_get_info(decoder);
    unsigned int count = stb_vorbis_stream_length_in_samples(decoder);
    short *pcm = NULL;
    if (info.channels == 1 && info.sample_rate >= 8000 && info.sample_rate <= 48000 &&
        count && count <= info.sample_rate * 90) {
        pcm = malloc(count * sizeof *pcm);
        if (pcm && stb_vorbis_get_samples_short_interleaved(decoder, 1, pcm, (int)count) != (int)count) {
            free(pcm);
            pcm = NULL;
        }
    }
    stb_vorbis_close(decoder);
    if (!pcm) return 0;
    *output = (SampleData){ (unsigned char *)pcm, count * 2, 1 };
    *rate = info.sample_rate;
    return 1;
}

/* Micky inserts the spoken price between parts of his line. Keep the composed
 * HD equivalent ready for the next matching stream, or play the whole original. */
void HostPrepareHdSpeech(const unsigned char *legacy, unsigned length, const unsigned *pieces, unsigned count)
{
    free(hd_speech_join.bytes);
    hd_speech_join = (SampleData){0};
    if (!hd_voice_count || count < 2) return;
    SampleData joined = {0};
    unsigned int used = 0, rate = 0;
    for (unsigned int i = 0; i < count; ++i) {
        SampleData part;
        unsigned int part_rate;
        if (pieces[i] > length - used ||
            !decode_hd_voice(&part, &part_rate, legacy + used, pieces[i], pieces[i], NULL)) {
            free(joined.bytes);
            return;
        }
        if (!rate) rate = part_rate;
        unsigned char *bytes = rate == part_rate && part.length + joined.length <= rate * 180
            ? realloc(joined.bytes, joined.length + part.length) : NULL;
        if (bytes) memcpy(bytes + joined.length, part.bytes, part.length);
        free(part.bytes);
        if (!bytes) {
            free(joined.bytes);
            return;
        }
        joined.bytes = bytes;
        joined.length += part.length;
        used += pieces[i];
    }
    if (used != length) { free(joined.bytes); return; }
    joined.queued = 1;
    hd_speech_join = joined;
    hd_speech_key = hd_voice_key(legacy, length, length);
    hd_speech_rate = rate;
}

/* Keep the guest's sample handle, so speech completion, volume and interruption
 * still go through the same mixer and guest calls. Called with the audio lock held. */
static void start_hd_voice(Sample *sample, SampleData data, unsigned int rate)
{
    free(sample->buffers[0].bytes);
    sample->buffers[0] = data;
    sample->hd_rate = rate;
    sample->position = sample->current = 0;
    sample->streaming = sample->eof = 0;
    sample->remaining = sample->loops;
    sample->status = PLAYING;
}

static unsigned int limit_volume(unsigned int volume)
{
    return volume < 127u ? volume : 127u;
}

static void reset_sample(Sample *sample)
{
    for (unsigned int i = 0; i < 2; ++i) free(sample->buffers[i].bytes);
    *sample = (Sample){ .used = 1, .rate = 11025, .loops = 1, .volume = 127, .status = DONE };
}

static int copy_buffer(SampleData *buffer, const void *bytes, unsigned int length)
{
    unsigned char *data = NULL;
    if (length) {
        if (!bytes || length > 32 * 1024 * 1024) return 0;
        data = malloc(length);
        if (!data) return 0;
        memcpy(data, bytes, length);
    }
    free(buffer->bytes);
    *buffer = (SampleData){ data, length, 1 };
    return 1;
}

static int get_channel(const unsigned char *bytes, int wide, int sign)
{
    if (!wide) return (sign ? (int)(signed char)bytes[0] : (int)bytes[0] - 128) * 256;
    unsigned int word = bytes[0] | ((unsigned int)bytes[1] << 8);
    return sign ? (int)(short)word : (int)word - 32768;
}

/* Speech and voice previews use their own gain, with 3 dB steps like Sound FX. */
static const int voice_gains[11] = { 0, 6, 8, 11, 16, 23, 32, 45, 64, 90, 127 };
static unsigned int voice_gain = 127;
unsigned char guest_voices_enabled = 1;

/* The native sound bank also holds short voice lines and some cutscene dialogue. */
static enum { EffectsArchive, VoiceArchive, IntroEffectsArchive } sound_archive;
static unsigned char bank_voices[128];
GUEST_LABEL(loc_1163B8); /* Sound FX enabled */

void HostAudioSetVoiceVolume(int step)
{
    HostMutexLock(audio_lock);
    voice_gain = voice_gains[step < 0 ? 0 : step > 10 ? 10 : step];
    guest_voices_enabled = voice_gain != 0;
    HostMutexUnlock(audio_lock);
}

static int is_voice(const Sample *sample)
{
    if (sample->voice || sample == &preview) return 1;
    uint32_t address = guest_addr(sample);
    return address && (address == G32(GL(loc_337760)) || address == G32(GL(loc_33776C)));
}

void HookAudioSoundArchive(HookRegs *r)
{
    const char *path = guest_ptr(r->eax);
    if (!host_stricmp(path, "INTRO\\INTROFX")) sound_archive = IntroEffectsArchive;
    else if (!host_stricmp(path, "INTRO\\SANTALK") || !host_stricmp(path, "INTRO\\INTROSP") ||
             !host_stricmp(path, "FX\\enemies") || !strncmp(path, "SNDS\\", 5)) sound_archive = VoiceArchive;
    else sound_archive = EffectsArchive;
}

void HookAudioBankCue(HookRegs *r)
{
    if (r->ebp >= sizeof bank_voices) return;
    const char *name = guest_ptr(r->ebx);
    bank_voices[r->ebp] = sound_archive == VoiceArchive || (sound_archive == IntroEffectsArchive &&
        (!host_stricmp(name, "V0.8") || !host_stricmp(name, "V1.8") || !host_stricmp(name, "V2.8")));
}

static int bank_cue_is_voice(const HookRegs *r)
{
    unsigned sound = HOOK_STACK(r, 1);
    return sound < sizeof bank_voices && bank_voices[sound];
}

void HookAudioBankCanPlay(HookRegs *r)
{
    int enabled = bank_cue_is_voice(r) ? guest_voices_enabled : G8(GL(loc_1163B8));
    hook_set_flag(r, HOOK_ZF, !enabled);
}

void HookAudioBankVoiceStart(HookRegs *r)
{
    Sample *sample = guest_ptr(r->edi);
    if (!sample || !bank_cue_is_voice(r)) return;
    HOOK_COUNT();
    HostMutexLock(audio_lock);
    sample->voice = 1;
    HostMutexUnlock(audio_lock);
}

static int mix_sample(Sample *sample, int *left, int *right)
{
    if (sample->status != PLAYING) return 0;
    int wide = sample->hd_rate || (sample->type & 1);
    int stereo = !sample->hd_rate && (sample->type & 2);
    unsigned int stride = (wide ? 2u : 1u) * (stereo ? 2u : 1u);
    SampleData *buffer = &sample->buffers[sample->current];
    unsigned int frame = (unsigned int)(sample->position / AUDIO_RATE);
    if (!buffer->queued || frame >= buffer->length / stride) {
        if (sample->streaming) {
            buffer->queued = 0;
            unsigned int other = sample->current ^ 1;
            if (!sample->buffers[other].queued) {
                if (sample->eof) sample->status = DONE;
                return 0;
            }
            sample->current = other;
            buffer = &sample->buffers[other];
            if (!buffer->length) {
                buffer->queued = 0;
                sample->status = DONE;
                return 0;
            }
        } else if (!sample->loops || sample->remaining > 1) {
            if (sample->remaining > 1) --sample->remaining;
        } else {
            sample->status = DONE;
            return 0;
        }
        sample->position = frame = 0;
    }
    if (!buffer->bytes || buffer->length < stride) return 0;
    const unsigned char *bytes = buffer->bytes + frame * stride;
    int sign = sample->hd_rate || (sample->flags & 1);
    int gain = (int)(sample->volume * (is_voice(sample) ? voice_gain : dig_volume));
    int l = get_channel(bytes, wide, sign);
    int r = stereo ? get_channel(bytes + (wide ? 2 : 1), wide, sign) : l;
    if (sample->hd_rate && frame + 1 < buffer->length / stride) {
        int phase = (int)(sample->position % AUDIO_RATE);
        int next = get_channel(bytes + stride, 1, 1);
        l += (int)(((int64_t)(next - l) * phase) / AUDIO_RATE);
        r = l;
    }
    *left += l * gain / (127 * 127);
    *right += r * gain / (127 * 127);
    sample->position += sample->hd_rate ? sample->hd_rate : sample->rate;
    return gain != 0 && (l || r);
}

enum { FADE_FRAMES = AUDIO_RATE * 3 / 4 };
static short fade_tail[FADE_FRAMES * 2];
static unsigned int tail_pos, tail_left, fade_in_left;

/* The music that was replaced or stopped: render_block goes on playing it while it fades out. It
 * owns its player and HD track once `music` has another (HostInitSequence); the game thread frees
 * them afterwards (free_music), because the HD decoder's thread is joined there. */
typedef struct Leaving {
    Sequence from;
    unsigned int left, fade_in;   /* frames of the fade-out still to play; of its own fade-in */
    int owned;
} Leaving;
static Leaving leaving;
static volatile int leaving_spent;   /* owned and played to the end */

static int has_hd_music(const Sequence *s)
{
    return s->hd && !s->hd->failed;
}

static void free_hd_music(HdMusic *track)
{
    if (!track) return;
    if (track->worker) {
        HostMutexLock(music_lock);
        track->cancelled = 1;
        HostMutexUnlock(music_lock);
        HostThreadJoin(track->worker);
    }
    free(track);
}

static void read_music(Sequence *s, short *backing, unsigned int count)
{
    if (s->status == PLAYING && has_hd_music(s)) {
        const HdMusic *track = s->hd;
        unsigned int written = 0;
        while (written < count) {
            unsigned int frames = track->ready - s->hd_position;
            if (!frames) break;    /* keep the playhead at the next undecoded frame */
            if (frames > count - written) frames = count - written;
            memcpy(backing + written * 2, track->pcm + s->hd_position * 2, frames * 2 * sizeof(short));
            s->hd_position += frames;
            written += frames;
            if (s->hd_position == track->frames) {
                if (!track->loop) { s->status = DONE; break; }
                s->hd_position = 0;
            }
        }
    } else if (s->status == PLAYING) {
        if (s->hd_position) {
            adl_positionSeek(s->player, (double)s->hd_position / AUDIO_RATE);
            s->hd_position = 0;
        }
        int generated = adl_play(s->player, count * 2, backing);
        if (generated <= 0 || adl_atEnd(s->player)) s->status = DONE;
    }
}

static double sequence_gain(Sequence *s, unsigned int *fade_in)
{
    if (s->volume_frames) {
        s->volume += s->volume_step;
        if (--s->volume_frames == 0) s->volume = s->target_volume;
    }
    double gain = s->volume / 127.0;
    if (*fade_in) {
        gain *= (double)(FADE_FRAMES - *fade_in) / FADE_FRAMES;
        --*fade_in;
    }
    return gain;
}

/* The next `count` frames (at most BLOCK_FRAMES) of the leaving music, faded, onto mix. */
static void mix_leaving(double *mix, unsigned int count)
{
    short next[BLOCK_FRAMES * 2] = { 0 };
    if (count > leaving.left) count = leaving.left;
    if (!count) return;
    read_music(&leaving.from, next, count);
    for (unsigned int i = 0; i < count; ++i) {
        double gain = sequence_gain(&leaving.from, &leaving.fade_in) * leaving.left-- / FADE_FRAMES;
        mix[i * 2] += next[i * 2] * gain;
        mix[i * 2 + 1] += next[i * 2 + 1] * gain;
    }
    if (!leaving.left && leaving.owned) leaving_spent = 1;
}

/* Plays the rest of the leaving music into the circular tail at once (about 60 ms of synthesizer
 * work). Only when its synthesizer is to start again, or the music changes again within the fade. */
static void finish_leaving(void)
{
    unsigned int total = leaving.left;
    for (unsigned int pos = 0; pos < total; pos += BLOCK_FRAMES) {
        double mix[BLOCK_FRAMES * 2] = { 0 };
        unsigned int count = total - pos < BLOCK_FRAMES ? total - pos : BLOCK_FRAMES;
        mix_leaving(mix, count);
        for (unsigned int i = 0; i < count * 2; ++i) {
            unsigned int index = ((tail_pos + pos + i / 2) % FADE_FRAMES) * 2 + (i & 1);
            double mixed = mix[i] + (pos + i / 2 < tail_left ? fade_tail[index] : 0);
            fade_tail[index] = (short)(mixed < -32768 ? -32768 : mixed > 32767 ? 32767 : mixed);
        }
    }
    if (tail_left < total) tail_left = total;
}

/* Under music_lock: what free_music may free after it. */
static Leaving take_spent(void)
{
    Leaving spent = { 0 };
    if (!leaving.left && leaving.owned) {
        spent = leaving;
        leaving = (Leaving){ 0 };
    }
    leaving_spent = 0;
    return spent;
}

/* Under music_lock: the playing music fades out from here. */
static Leaving retire_music(void)
{
    if (music.status == PLAYING) finish_leaving();
    Leaving spent = take_spent();
    if (music.status == PLAYING) {
        leaving = (Leaving){ .from = music, .left = FADE_FRAMES, .fade_in = fade_in_left };
        fade_in_left = 0;
        music.status = DONE;
    }
    return spent;
}

static void free_music(HdMusic *hd, struct ADL_MIDIPlayer *player)
{
    free_hd_music(hd);
    if (player) adl_close(player);
}

static void render_block(short *out)
{
    short backing[BLOCK_FRAMES * 2] = { 0 };
    int mixed[BLOCK_FRAMES * 2];
    int has_music = 0, has_effect = 0;
    HostMutexLock(music_lock);
    int hd_backing = has_hd_music(&music);
    double fading[BLOCK_FRAMES * 2] = { 0 };
    mix_leaving(fading, BLOCK_FRAMES);
    read_music(&music, backing, BLOCK_FRAMES);
    for (unsigned int i = 0; i < BLOCK_FRAMES; ++i) {
        double gain = sequence_gain(&music, &fade_in_left);
        double left = backing[i * 2] * gain + fading[i * 2], right = backing[i * 2 + 1] * gain + fading[i * 2 + 1];
        if (tail_left) {
            left += fade_tail[tail_pos * 2];
            right += fade_tail[tail_pos * 2 + 1];
            tail_pos = (tail_pos + 1) % FADE_FRAMES;
            --tail_left;
        }
        mixed[i * 2] = (int)(left * mdi_volume / 127.0);
        mixed[i * 2 + 1] = (int)(right * mdi_volume / 127.0);
        has_music |= mixed[i * 2] || mixed[i * 2 + 1];
    }
    HostMutexUnlock(music_lock);
    HostMutexLock(audio_lock);
    for (unsigned int i = 0; i < BLOCK_FRAMES; ++i) {
        int l = mixed[i * 2], r = mixed[i * 2 + 1];
        for (unsigned int j = 0; j < SAMPLE_COUNT; ++j)
            has_effect |= mix_sample(&samples[j], &l, &r);
        has_effect |= mix_sample(&preview, &l, &r);
        out[i * 2] = (short)(l < -32768 ? -32768 : l > 32767 ? 32767 : l);
        out[i * 2 + 1] = (short)(r < -32768 ? -32768 : r > 32767 ? 32767 : r);
    }
    HostMutexUnlock(audio_lock);
    if (has_music && !music_probe) {
        music_probe = 1;
        fprintf(stderr, "Native audio mixed non-silent %s music\n", hd_backing ? "HD" : "XMIDI");
    }
    if (has_effect && !effect_probe) {
        effect_probe = 1;
        fprintf(stderr, "Native audio mixed non-silent PCM effects\n");
    }
}

/* Called by the backend's sound output for every block it needs (its own thread). */
static void render_output(short *out, unsigned int frames)
{
    (void)frames; /* always BLOCK_FRAMES */
    render_block(out);
    if (mute_output) memset(out, 0, BLOCK_FRAMES * 2 * sizeof *out);
}

/* The settings screen (host-options-screen.c): "hdMusic" changed; the next piece of music follows it. */
void HostAudioSetHdMusic(int on)
{
    hd_music = on != 0;
}

static int start_audio(void)
{
    if (initialized) return output_open;
    initialized = 1;
    hd_music = HostHdMusicEnabled();
    read_hd_voice_index();
    if (custom_hd_count) {
        qsort(custom_hd_voices, custom_hd_count, sizeof *custom_hd_voices, compare_custom_hd_keys);
        fprintf(stderr, "Custom HD voice cues registered: %zu\n", custom_hd_count);
    }
    mute_output = getenv("JA_MUTE") != NULL;
    if (mute_output) fprintf(stderr, "Native audio output muted for this launch\n");
    audio_lock = HostMutexCreate();
    music_lock = HostMutexCreate();
    if (!audio_lock || !music_lock) return 0;
    /* On the virtual clock no device plays: HostAudioVirtualAdvance mixes (and drops) the blocks. */
    output_open = host_virtual_step_ns ? 1 : HostAudioOpen(AUDIO_RATE, BLOCK_FRAMES, render_output);
    return output_open;
}

/* The profile creator shares the mixer and volume with the game, with one replaceable preview. */
void HostPreviewPcm(const unsigned char *bytes, unsigned int length, unsigned int rate)
{
    if ((!length && !output_open) || !start_audio()) return;
    SampleData hd = {0};
    unsigned int hd_rate = 0;
    int use_hd = decode_hd_voice(&hd, &hd_rate, bytes, length, length, NULL);
    HostMutexLock(audio_lock);
    reset_sample(&preview);
    if (use_hd) start_hd_voice(&preview, hd, hd_rate);
    else if (length && copy_buffer(&preview.buffers[0], bytes, length)) {
        preview.rate = rate;
        preview.remaining = 1;
        preview.status = PLAYING;
    }
    HostMutexUnlock(audio_lock);
}

int HostPreviewPcmPlaying(void)
{
    if (!output_open) return 0;
    HostMutexLock(audio_lock);
    int playing = preview.status == PLAYING;
    HostMutexUnlock(audio_lock);
    return playing;
}

/* Virtual clock (host-clock.h): mixes as many blocks as a device would have asked for by now.
 * Called at every timer checkpoint (HostTickImpl). */
void HostAudioVirtualAdvance(void)
{
    static uint64_t mixed;   /* blocks */
    if (!initialized || !output_open || !host_virtual_step_ns) return;
    uint64_t due = host_virtual_ns / 1000 * AUDIO_RATE / 1000000 / BLOCK_FRAMES;
    short block[BLOCK_FRAMES * 2];
    while (mixed < due) {
        render_block(block);
        ++mixed;
    }
}
void HostAudioShutdown(void)
{
    if (!initialized) return;
    if (output_open && !host_virtual_step_ns) HostAudioClose();
    output_open = 0;
    tail_pos = tail_left = fade_in_left = 0;
    if (leaving.owned) free_music(leaving.from.hd, leaving.from.player);
    leaving = (Leaving){ 0 };
    leaving_spent = 0;
    free_music(music.hd, music.player);
    memset(&music, 0, sizeof(music));
    for (unsigned int i = 0; i < SAMPLE_COUNT; ++i) {
        reset_sample(&samples[i]);
        samples[i].used = 0;
    }
    reset_sample(&preview);
    free(hd_voices);
    free(hd_speech_join.bytes);
    hd_speech_join = (SampleData){0};
    hd_voices = NULL;
    hd_voice_count = 0;
    HostMutexDestroy(audio_lock);
    HostMutexDestroy(music_lock);
    audio_lock = music_lock = NULL;
    initialized = 0;
}

void *HostInstallDigital(const char *name, const void *options)
{
    (void)name;
    (void)options;
    return start_audio() ? &digital_driver : NULL;
}

void *HostInstallMidi(const char *name, const void *options)
{
    (void)name;
    (void)options;
    return start_audio() ? &midi_driver : NULL;
}

Sample *HostAllocateSample(const void *driver)
{
    if (driver != &digital_driver) return NULL;
    for (unsigned int i = 0; i < SAMPLE_COUNT; ++i) {
        if (!samples[i].used) {
            HostInitSample(&samples[i]);
            return &samples[i];
        }
    }
    return NULL;
}

void HostInitSample(Sample *sample)
{
    if (!sample) return;
    HostMutexLock(audio_lock);
    reset_sample(sample);
    HostMutexUnlock(audio_lock);
}

void HostSetSampleAddress(Sample *sample, const void *bytes, unsigned int length)
{
    if (!sample) return;
    sample->address = bytes;
    sample->length = length;
}

void HostSetSampleType(Sample *sample, unsigned int type, unsigned int flags)
{
    if (!sample) return;
    HostMutexLock(audio_lock);
    sample->type = type;
    sample->flags = flags;
    HostMutexUnlock(audio_lock);
}

void HostStartSample(Sample *sample)
{
    if (!sample || !sample->length) return;
    SampleData hd = {0};
    unsigned int rate = 0;
    int use_hd = !sample->type && !(sample->flags & 1) &&
                 decode_hd_voice(&hd, &rate, sample->address, sample->length, sample->length, NULL);
    HostMutexLock(audio_lock);
    if (use_hd) start_hd_voice(sample, hd, rate);
    else if (copy_buffer(&sample->buffers[0], sample->address, sample->length)) {
        sample->hd_rate = 0;
        sample->position = sample->current = 0;
        sample->remaining = sample->loops;
        sample->streaming = sample->eof = 0;
        sample->status = PLAYING;
    }
    HostMutexUnlock(audio_lock);
}

void HostEndSample(Sample *sample)
{
    if (!sample) return;
    HostMutexLock(audio_lock);
    sample->status = DONE;
    sample->buffers[0].queued = sample->buffers[1].queued = 0;
    HostMutexUnlock(audio_lock);
}

void HostSetSampleRate(Sample *sample, unsigned int rate)
{
    if (!sample || !rate || rate > 192000) return;
    HostMutexLock(audio_lock);
    sample->rate = rate;
    HostMutexUnlock(audio_lock);
}

void HostSetSampleVolume(Sample *sample, unsigned int volume)
{
    if (!sample) return;
    HostMutexLock(audio_lock);
    sample->volume = limit_volume(volume);
    HostMutexUnlock(audio_lock);
}

GUEST_LABEL(loc_92F4C);  /* open speech archive */
GUEST_LABEL(loc_758AD);  /* guest fread */
GUEST_LABEL(loc_96399);  /* digital audio available */
GUEST_LABEL(loc_96372);  /* speech channel needs streaming */

/* The inventory can resume as soon as the mixer owns the complete cue.
 * The caller then closes the archive using the native dialogue cleanup. */
void HookMergeSound(HookRegs *r)
{
    Sample *sample = guest_ptr(G32(GL(loc_33776C)));
    unsigned length = G32(GL(loc_337940));
    if (!sample || !G8(GL(loc_96399)) || !guest_voices_enabled) return;
    if (!length || length > 32u * 1024 * 1024) return;
    unsigned char *clip = malloc(length);
    if (!clip) return;
    HookRegs g = *r;
    g.eax = guest_addr(clip);
    g.edx = 1;
    g.ebx = length;
    g.ecx = G32(GL(loc_92F4C));
    host_guest_call(&g, GL(loc_758AD), 0, NULL);
    if (g.eax == length) {
        G16(GL(loc_96372)) = 0;
        HostInitSample(sample);
        HostSetSampleRate(sample, 22050);
        HostSetSampleVolume(sample, 70);
        HostSetSampleAddress(sample, clip, length);
        HostStartSample(sample);
        HostSetSampleAddress(sample, NULL, 0);
    }
    free(clip);
}

void HostSetSampleLoops(Sample *sample, unsigned int count)
{
    if (!sample) return;
    HostMutexLock(audio_lock);
    sample->loops = count;
    sample->remaining = count;
    HostMutexUnlock(audio_lock);
}

/* Read the envelope of the playing sample in 45 ms windows. The mixer's
 * position also handles interruptions, silence and the end of a short reply. */
int HostSpeechMouthFrame(void *handle)
{
    Sample *sample = handle;
    if (!sample || !audio_lock) return -1;
    int frame = -1;
    HostMutexLock(audio_lock);
    if (sample->status == PLAYING && !sample->streaming && sample->rate) {
        const SampleData *data = &sample->buffers[0];
        int wide = sample->hd_rate || (sample->type & 1);
        int stereo = !sample->hd_rate && (sample->type & 2);
        unsigned rate = sample->hd_rate ? sample->hd_rate : sample->rate;
        unsigned stride = (wide ? 2u : 1u)*(stereo ? 2u : 1u);
        unsigned pos = (unsigned)(sample->position / AUDIO_RATE);
        unsigned window = rate/22 + 1, start = pos/window*window, end = start+window;
        unsigned total = data->length/stride;
        if (end > total) end = total;
        unsigned sum = 0, count = 0;
        for (unsigned i = start; i < end; i += 4) {
            sum += (unsigned)abs(get_channel(data->bytes + i*stride, wide, sample->hd_rate || (sample->flags & 1)));
            ++count;
        }
        unsigned level = count ? sum/count : 0;
        frame = level < 350 ? 0 : level < 1800 ? 1 : level < 4500 ? 2 : 3;
    }
    HostMutexUnlock(audio_lock);
    return frame;
}

int HostSampleStatus(Sample *sample)
{
    if (!sample) return DONE;
    HostMutexLock(audio_lock);
    int status = sample->status;
    HostMutexUnlock(audio_lock);
    return status;
}

int HostSampleBufferReady(Sample *sample)
{
    if (!sample) return -1;
    HostMutexLock(audio_lock);
    int index = -1;
    if (!sample->hd_rate && !sample->eof) {
        if (!sample->buffers[sample->current].queued) index = (int)sample->current;
        else if (!sample->buffers[sample->current ^ 1].queued) index = (int)(sample->current ^ 1);
    }
    HostMutexUnlock(audio_lock);
    return index;
}

void HostLoadSampleBuffer(Sample *sample, unsigned int index, const void *bytes, unsigned int length)
{
    if (!sample || index > 1) return;
    if (sample->hd_rate) return;
    SampleData hd = {0};
    unsigned int rate = 0;
    int use_hd = !sample->streaming && !sample->type && !(sample->flags & 1) &&
                 decode_hd_voice(&hd, &rate, bytes, length, G32(GL(loc_337940)), hd_speech_entry);
    HostMutexLock(audio_lock);
    if (use_hd) {
        start_hd_voice(sample, hd, rate);
        HostMutexUnlock(audio_lock);
        return;
    }
    int refill_current = index == sample->current && !sample->buffers[index].queued;
    if (copy_buffer(&sample->buffers[index], bytes, length)) {
        if (sample->status != PLAYING && length) {
            sample->position = 0;
            sample->current = index;
            sample->status = PLAYING;
        }
        if (refill_current) sample->position = 0;
        sample->streaming = 1;
        if (!length) sample->eof = 1;
    }
    HostMutexUnlock(audio_lock);
}

void HostSetDigitalVolume(const void *driver, unsigned int volume)
{
    if (driver != &digital_driver) return;
    HostMutexLock(audio_lock);
    dig_volume = limit_volume(volume);
    HostMutexUnlock(audio_lock);
}

void HostSetMidiVolume(const void *driver, unsigned int volume)
{
    if (driver != &midi_driver) return;
    HostMutexLock(music_lock);
    mdi_volume = limit_volume(volume);
    HostMutexUnlock(music_lock);
}

Sequence *HostAllocateSequence(const void *driver)
{
    return driver == &midi_driver ? &music : NULL;
}

static unsigned long big_endian(const unsigned char *p)
{
    return ((unsigned long)p[0] << 24) | ((unsigned long)p[1] << 16) |
           ((unsigned long)p[2] << 8) | p[3];
}

static unsigned long sequence_length(const unsigned char *data)
{
    if (!data || memcmp(data, "FORM", 4) != 0) return 0;
    unsigned long size = big_endian(data + 4);
    if (size < 4 || size > 16 * 1024 * 1024) return 0;
    unsigned long length = 8 + size + (size & 1);
    if (memcmp(data + 8, "XDIR", 4) == 0) {
        if (memcmp(data + length, "CAT ", 4) != 0) return 0;
        size = big_endian(data + length + 4);
        if (size < 4 || size > 16 * 1024 * 1024) return 0;
        length += 8 + size + (size & 1);
    }
    return length;
}

/* The callback reads only the prefix published under music_lock. Decode the
 * remainder in chunks so replacing a track need only wait for the current chunk. */
static int decode_music_tail(void *context)
{
    enum { DecodeFrames = 8192 };
    HdMusic *track = context;
    HostMutexLock(music_lock);
    while (!track->cancelled && track->ready < track->frames) {
        unsigned int start = track->ready;
        unsigned int frames = track->frames - start;
        if (frames > DecodeFrames) frames = DecodeFrames;
        HostMutexUnlock(music_lock);
        int decoded = stb_vorbis_get_samples_short_interleaved(track->decoder, 2, track->pcm + start * 2, (int)frames * 2);
        HostMutexLock(music_lock);
        if (decoded != (int)frames) { track->failed = 1; break; }
        track->ready += frames;
    }
    int failed = track->failed;
    HostMutexUnlock(music_lock);
    stb_vorbis_close(track->decoder);
    if (failed) fprintf(stderr, "HD music decode stopped early, using XMIDI\n");
    return failed;
}

/* Miles supplies the bank bytes and sequence number, but no filename. Match the
 * shipped FM and GM banks; a modified or unknown bank retains its own score. */
static HdMusic *load_hd_music(const unsigned char *data, unsigned long length, int song)
{
    static const struct { unsigned long length; uint32_t hash; const char *name; } banks[] = {
        {24180, 0xffd311df, "intro"}, {27760, 0xa178fb7c, "intro"},
        {25878, 0xa888fa92, "day"},   {29860, 0xa3c31017, "day"},
        {25122, 0xbdd30653, "menus"}, {28316, 0x210231c8, "menus"}
    };
    if (!hd_music || song == 0) return NULL;
    uint32_t hash = 2166136261u;
    for (unsigned long i = 0; i < length; ++i) hash = (hash ^ data[i]) * 16777619u;
    const char *bank = NULL;
    for (size_t i = 0; i < sizeof banks / sizeof banks[0]; ++i)
        if (length == banks[i].length && hash == banks[i].hash) bank = banks[i].name;
    char path[HOST_PATH], relative[64];
    const char *root = HostModsDataDir();
    if (!bank || !root) return NULL;
    snprintf(relative, sizeof relative, "music" HOST_SLASH_TEXT "hd" HOST_SLASH_TEXT "%s-%d.ogg", bank, song);
    if (!HostPathJoin(path, sizeof path, root, relative)) return NULL;
    FILE *file = fopen(path, "rb");
    if (!file) return NULL;
    stb_vorbis *decoder = stb_vorbis_open_file(file, 1, NULL, NULL);
    HdMusic *track = NULL;
    if (decoder) {
        stb_vorbis_info info = stb_vorbis_get_info(decoder);
        unsigned int count = stb_vorbis_stream_length_in_samples(decoder);
        if (info.sample_rate == AUDIO_RATE && info.channels == 2 && count && count <= AUDIO_RATE * 600) {
            track = malloc(sizeof *track + (size_t)count * 2 * sizeof(short));
            if (track) {
                *track = (HdMusic){ .decoder = decoder, .frames = count };
                /* The HD menu edits and the first three daytime cues loop as whole files. */
                track->loop = !strcmp(bank, "menus") || (!strcmp(bank, "day") && song <= 3);
                /* A fresh track must have enough buffered audio to retire it into the fade. */
                unsigned int lead = FADE_FRAMES + BLOCK_FRAMES * BLOCK_COUNT;
                if (host_virtual_step_ns || !music_lock || count < lead) lead = count;
                int decoded = stb_vorbis_get_samples_short_interleaved(decoder, 2, track->pcm, (int)lead * 2);
                if (decoded == (int)lead) {
                    track->ready = lead;
                    if (lead < count) track->worker = HostThreadStart(decode_music_tail, track);
                    if (track->worker) decoder = NULL;
                    else if (lead < count) {
                        decoder = NULL;
                        if (decode_music_tail(track)) { free(track); track = NULL; }
                    }
                } else {
                    free(track);
                    track = NULL;
                }
            }
        }
        if (decoder) stb_vorbis_close(decoder);
    }
    fprintf(stderr, "HD music %s: %s\n", track ? "loaded" : "unusable, using XMIDI", path);
    return track;
}

int HostInitSequence(Sequence *sequence, const unsigned char *data, int song)
{
    if (sequence != &music || song < 0) return 0;
    unsigned long length = sequence_length(data);
    if (!length) return 0;
    struct ADL_MIDIPlayer *player = adl_init(AUDIO_RATE);
    if (!player) return 0;
    if (adl_switchEmulator(player, ADLMIDI_EMU_NUKED) != 0) {
        fprintf(stderr, "Native XMIDI synthesizer selection failed: %s\n", adl_errorInfo(player));
        adl_close(player);
        return 0;
    }
    adl_setNumChips(player, 2);
    adl_selectSongNum(player, song);
    if (adl_openData(player, data, length) != 0) {
        fprintf(stderr, "Native XMIDI open failed: %s\n", adl_errorInfo(player));
        adl_close(player);
        return 0;
    }
    HdMusic *track = load_hd_music(data, length, song);
    HostMutexLock(music_lock);
    Leaving spent = retire_music();
    HdMusic *old_track = sequence->hd;
    struct ADL_MIDIPlayer *old = sequence->player;
    if (old && leaving.from.player == old) {
        if (leaving.left) {   /* still fading: its now */
            leaving.owned = 1;
            old_track = NULL;
            old = NULL;
        } else leaving = (Leaving){ 0 };
    }
    *sequence = (Sequence){ .player = player, .hd = track, .volume = 127, .target_volume = 127, .status = DONE };
    HostMutexUnlock(music_lock);
    free_music(spent.from.hd, spent.from.player);
    free_music(old_track, old);
    fprintf(stderr, "Native XMIDI loaded sequence %d (%lu bytes)\n", song, length);
    return 1;
}

void HostStartSequence(Sequence *sequence)
{
    if (sequence != &music || !sequence->player) return;
    HostMutexLock(music_lock);
    Leaving spent = retire_music();
    if (leaving.from.player == sequence->player) finish_leaving();   /* the same synthesizer plays on */
    fade_in_left = FADE_FRAMES;
    sequence->hd_position = 0;
    adl_positionRewind(sequence->player);
    sequence->status = PLAYING;
    HostMutexUnlock(music_lock);
    free_music(spent.from.hd, spent.from.player);
}

void HostEndSequence(Sequence *sequence)
{
    if (sequence != &music) return;
    HostMutexLock(music_lock);
    Leaving spent = retire_music();
    sequence->status = DONE;
    HostMutexUnlock(music_lock);
    free_music(spent.from.hd, spent.from.player);
}

void HostSetSequenceVolume(Sequence *sequence, unsigned int volume, unsigned int milliseconds)
{
    if (sequence != &music) return;
    HostMutexLock(music_lock);
    sequence->target_volume = limit_volume(volume);
    sequence->volume_frames = (milliseconds < 60000u ? milliseconds : 60000u) * AUDIO_RATE / 1000;
    if (!sequence->volume_frames) sequence->volume = sequence->target_volume;
    else sequence->volume_step = (sequence->target_volume - sequence->volume) / sequence->volume_frames;
    HostMutexUnlock(music_lock);
}

int HostSequenceStatus(Sequence *sequence)
{
    if (sequence != &music) return DONE;
    if (leaving_spent) {
        HostMutexLock(music_lock);
        Leaving spent = take_spent();
        HostMutexUnlock(music_lock);
        free_music(spent.from.hd, spent.from.player);
    }
    return sequence->status;   /* polled often; a whole int, no lock needed */
}

void HostSequencePosition(Sequence *sequence, int *beat, int *measure)
{
    if (sequence != &music || !sequence->player) return;
    HostMutexLock(music_lock);
    double seconds = has_hd_music(sequence) ? (double)sequence->hd_position / AUDIO_RATE : adl_positionTell(sequence->player);
    int beats = (int)(seconds * 2);
    HostMutexUnlock(music_lock);
    if (beat) *beat = beats % 4;
    if (measure) *measure = beats / 4;
}
