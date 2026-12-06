# PITCH KING

Real-time vocal pitch correction VST3 by Hachitune, for FL Studio and other VST3 hosts.
Version 0.1.0: first working build. It has **not yet been tuned by ear on real vocals**.

## Build it on GitHub

1. Upload everything in this folder to the **top level** of your repository,
   including the `.github` folder (it may be hidden on your computer).
   If the web upload skips it: *Add file > Create new file*, name it
   `.github/workflows/build.yml`, and paste the contents in.
2. Open the **Actions** tab. "Build PITCH KING" starts on its own
   (or choose *Run workflow*).
3. When it finishes, open the run and download `PitchKing-Windows-VST3`
   or `PitchKing-macOS-VST3` from **Artifacts**.

## Install in FL Studio

1. Unzip, then copy the whole `PITCH KING.vst3` folder to
   * Windows: `C:\Program Files\Common Files\VST3\`
   * macOS: `/Library/Audio/Plug-Ins/VST3/`
2. macOS only (the build is unsigned):
   `sudo xattr -dr com.apple.quarantine "/Library/Audio/Plug-Ins/VST3/PITCH KING.vst3"`
3. FL Studio: *Options > Manage plugins > Find installed plugins*.
4. Add **PITCH KING** to your vocal's mixer insert, first in the chain.
5. Set **Key** and **Scale** to match the beat. The default is Chromatic.

**MIDI target mode:** in the plugin wrapper's settings (gear icon) set *MIDI input port*
to a number, add a *MIDI Out* channel with the same port, play notes on it, and set
**Target** to MIDI.

**Recording with it live:** use an ASIO driver with a small buffer and *Live* mode.

## Latency

The plugin reports its real latency to FL Studio (your interface buffer adds to it).
At 48 kHz:

| Voice range | Live | Studio |
|---|---|---|
| Auto | 24 ms | 39 ms |
| Low | 38 ms | 44 ms |
| Tenor | 20 ms | 26 ms |
| Soprano | 11 ms | 17 ms |

Choosing the range that fits your voice lowers latency. This is not zero-latency:
the shifter needs about two pitch cycles of your lowest note.

## How it works

| File (`Source/dsp`) | Job |
|---|---|
| `PitchDetectionEngine.h` | YIN pitch estimator with full-rate refinement |
| `PitchConfidenceAnalyzer.h` | Voiced/unvoiced decision, level gate, octave guard |
| `NoteTargetSelector.h` | Scales, custom notes, MIDI, manual note, anti-flutter hysteresis |
| `PitchCorrectionEngine.h` | Retune, humanize, flex, transition, amount |
| `VibratoProcessor.h` | Natural vibrato separation and synthetic vibrato |
| `PitchShifter.h` | Pitch-synchronous overlap-add (TD-PSOLA) |
| `FormantProcessor.h` | Formant preserve and shift (grain resampling) |

Processing is 64-bit internally. Stereo channels share pitch marks. Detection uses
the mono sum.

## Testing

```
cmake -B build -DPITCHKING_BUILD_PLUGIN=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release -V
```

All test signals are **synthetic** (sines and generated vowels with noise, jitter,
vibrato, slides and gaps). They show the maths is right, not that it sounds good on you.

Audition the engine on your own dry vocal without a DAW:
`pitchking_render in.wav out.wav key scale retuneMs formantSemitones`
(key 0 = C ... 11 = B; scale 0 = Major, 1 = Natural Minor, 6 = Chromatic).

## Listening checklist

Record a dry, mono take with no reverb or other tuning, then listen for:

- warble or flutter on held notes (try more Smoothing)
- wrong octave jumps (raise Octave Guard, pick a Voice Range)
- breaths, quiet words or word endings left untuned (raise Sensitivity)
- crackle or roughness at word starts
- a thin or hollow tone on big shifts

Note the time in the take and your settings for each problem.

## Not in this version

- **Naturalness** and **Low Frequency Protection** knobs: they would have duplicated
  Humanize/Flex and Voice Range, so they were left out rather than faked.
- Automatic switch to Studio mode on offline render. Choose Studio yourself.
- A spectral-envelope formant method. Formants are handled pitch-synchronously, which
  suits solo voice. Very large shifts will still sound processed.
- Polyphonic input. Use it on a single dry voice.
- Installer and code signing.

## Licensing

Built with [JUCE](https://juce.com), which is dual-licensed (AGPLv3 or a commercial
JUCE licence, with a free tier). Check which applies before you sell or share builds.
