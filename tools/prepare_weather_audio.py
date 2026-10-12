"""Rebuild the checked-in CC0 rain loops; needs ffmpeg only during authoring."""
import hashlib
import json
import math
import subprocess
import wave
from array import array
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1] / 'content/audio/weather'
RATE, FRAMES, OVERLAP = 48000, 480000, 24000


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def prepare(source, output, offset, highpass, lowpass, rms_target, peak_limit, compression=None, channels=2):
    filters = f'highpass=f={highpass},lowpass=f={lowpass}'
    if compression:
        filters += ',' + compression
    pcm = subprocess.check_output([
        'ffmpeg', '-v', 'error', '-i', str(ROOT / source), '-ss', str(offset),
        '-t', '10.5', '-ar', str(RATE), '-ac', str(channels),
        '-af', filters, '-f', 'f32le', 'pipe:1'])
    samples = array('f', pcm)
    if len(samples) != (FRAMES + OVERLAP) * channels:
        raise ValueError(f'Incomplete recording: {source}')
    # Retain the recordings' stereo detail, gently bringing the sides together.
    for i in range(0, len(samples) if channels == 2 else 0, 2):
        left, right = samples[i:i + 2]
        samples[i], samples[i + 1] = .85 * left + .15 * right, .85 * right + .15 * left
    for frame in range(OVERLAP):
        weight = .5 - .5 * math.cos(math.pi * frame / OVERLAP)
        for channel in range(channels):
            i = frame * channels + channel
            samples[i] = samples[i] * weight + samples[FRAMES * channels + i] * (1 - weight)
    del samples[FRAMES * channels:]
    for channel in range(channels):
        dc = sum(samples[channel::channels]) / FRAMES
        for i in range(channel, len(samples), channels):
            samples[i] -= dc
    rms = math.sqrt(sum(v * v for v in samples) / len(samples))
    scale = min(rms_target / rms, peak_limit / max(abs(v) for v in samples))
    encoded = array('h', (round(v * scale * 32767) for v in samples))
    with wave.open(str(ROOT / output), 'wb') as wav:
        wav.setparams((channels, 2, RATE, FRAMES, 'NONE', 'not compressed'))
        wav.writeframes(encoded.tobytes())
    return {'file': output, 'source': source, 'offset_seconds': offset,
            'highpass_hz': highpass, 'lowpass_hz': lowpass, 'frames': FRAMES,
            'rms_target': rms_target, 'peak_limit': peak_limit, 'compression': compression,
            'sha256': digest(ROOT / output)}


if __name__ == '__main__':
    manifest = json.loads((ROOT / 'sources.json').read_text())
    for source in manifest['sources']:
        if digest(ROOT / source['file']) != source['sha256']:
            raise ValueError(f"Source changed: {source['file']}")
    manifest['loops'] = [
        prepare('source/rain-ground-andron827-hq.mp3', 'patter.wav', 20, 180, 3000, .018, .10,
                'acompressor=threshold=.003:ratio=4:attack=.5:release=80:detection=peak:link=maximum'),
        prepare('source/rain-ylmir-2.ogg', 'wash.wav', 8, 65, 650, .024, .10)]
    manifest['local_loops'] = [
        prepare('source/rain-window-alxl.wav', 'roof.wav', 0, 220, 2200, .045, .20, channels=1),
        prepare('source/rain-ground-andron827-hq.mp3', 'drip.wav', 42, 450, 3200, .035, .22,
                'agate=threshold=.008:ratio=6:attack=.5:release=100:range=.03', channels=1)]
    (ROOT / 'sources.json').write_text(json.dumps(manifest, indent=2) + '\n')
    print('Prepared two stereo bed loops and two mono local loops with half-second loop blends.')
