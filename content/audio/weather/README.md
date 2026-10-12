# Weather recordings

`patter.wav` uses **rain rws natural 3-23-2019 151am.wav** by Andron827,
recorded over earth, fallen logs and plant leaves. Its retained source is the
public HQ MP3 preview; the original WAV is not included.
`wash.wav` retains recording 2 from **Rain (loopable)** by Ylmir, recorded at a
window and filtered into the low-frequency body. Both are offered under
**CC0 1.0**. Creator pages, download URLs, source hashes,
license verification date and processed hashes are in [sources.json](sources.json).
The CC0 legal text is included in [LICENSE-CC0.txt](LICENSE-CC0.txt).

- Andron827: https://freesound.org/people/Andron827/sounds/464334/
- Ylmir: https://opengameart.org/content/rain-loopable

**Rain on Window Loop** by alxl remains in `source/` with its original manifest
entry. It supplies the local mono `roof.wav` candidate, filtered 220–2,200 Hz;
it does not supply the global detail loop:
https://opengameart.org/content/rain-on-window-loop.
The local mono `drip.wav` candidate uses a separate segment of Andron827's
ground recording, filtered 450–3,200 Hz and gated offline for sparse transients.
These are authored roof/drip stand-ins, not recordings of the scene's roofs.

Source files are retained in `source/`. These are publicly licensed recordings,
separate from the private extracted game content. No audio from the YouTube
Cyberpunk 2077 reference is included.

Run `py -3.13 tools/prepare_weather_audio.py` from the project root to rebuild
the two stereo bed loops and two mono local loops, all ten-second, 48 kHz PCM16.
Authoring requires ffmpeg;
playback uses the existing engine WAV decoder. The recipe verifies source hashes,
filters rumble and harsh high frequencies, softens isolated ground/leaf transients
with an offline compressor, narrows stereo sides slightly, blends
the loop over half a second, removes DC, and scales with conservative peak limits.
There is no synthetic drop generator. The recordings provide their own water
detail. The bed profiles favor the broader wash;
body builds with intensity to the power of 1.5, retaining texture during lighter
rain. Following background-noise feedback, wash gains are about 20% lower and
the ground-detail low-pass is 3 kHz. Quiet procedural wind remains separate.

The existing intensity and shelter controls mix the recordings and synchronized
muffled copies. Device playback uses a bounded buffered queue (125 ms target,
167 ms maximum). Diagnostic `sample_frames` counts simulation time; the audible
recording cursor may read ahead. Pause/focus loss clears the queue immediately,
retains loop voices, and stops advancing them; Stop resets them. Field/battle
transitions retain the same owner. Deterministic review WAVs use a separate mixer
sharing the immutable clips, so capture length and samples do not depend on device
timing. The host retains five bed voices plus four mono spatial slots. Authored
scene geometry currently validates two roof locations and one drip point per
Outskirt view; the fourth candidate stays silent. Locals follow the active camera,
shared intensity and profile gains, and fade away indoors. Capture adds a matching
set of up to nine diagnostic voices only while explicitly requested; it shares
the immutable PCM clips.

Objective PCM and queue tests establish signal integrity and bounded scheduling
tolerance. Pleasantness, unwanted recording details and balance with game sounds
still require listening through the launcher.

The R2 listening feedback described a tarp-like patter. That mix has not received
sound-quality approval. The subsequent audio pass
replaces its window-detail recording and adjusts balance; this is an audition
candidate, not a claim of Unreal sound parity.
