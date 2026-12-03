"""Regenerates the voice alert pack with Microsoft's neural voices (edge-tts, online).

usage: python make_voice.py [voice]     (default en-US-AriaNeural)
needs: pip install edge-tts miniaudio

Only the phrases in phrases.txt are sent to the speech service. The clips are decoded to
16 kHz mono and packed by voice_pack.py into espsoup/components/cyd_c5 (voice.bin, cyd_voice.h).
"""
import asyncio
import subprocess
import sys
import tempfile
import wave
from pathlib import Path

import edge_tts
import miniaudio

HERE = Path(__file__).resolve().parent
VOICE = sys.argv[1] if len(sys.argv) > 1 else 'en-US-AriaNeural'
# Cockpit-warning delivery: a little quicker and lower than the default read.
RATE, PITCH = '+6%', '-4Hz'


async def speak(text, mp3):
    await edge_tts.Communicate(text, VOICE, rate=RATE, pitch=PITCH).save(str(mp3))


def main():
    lines = [l for l in (HERE / 'phrases.txt').read_text().splitlines() if l.strip() and not l.lstrip().startswith('#')]
    out = Path(tempfile.mkdtemp(prefix='SignalScout-voice-'))
    for line in lines:
        name, text = (s.strip() for s in line.split('|', 1))
        mp3 = out / f'{name}.mp3'
        asyncio.run(speak(text, mp3))
        pcm = miniaudio.decode_file(str(mp3), output_format=miniaudio.SampleFormat.SIGNED16,
                                    nchannels=1, sample_rate=16000)
        with wave.open(str(out / f'{name}.wav'), 'wb') as w:
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(16000)
            w.writeframes(pcm.samples.tobytes())
        print(f'{name}: {text}')
    subprocess.run([sys.executable, '-I', str(HERE / 'voice_pack.py'), str(HERE / 'phrases.txt'), str(out),
                    str(HERE.parent.parent / 'espsoup' / 'components' / 'cyd_c5')], check=True)


if __name__ == '__main__':
    main()
