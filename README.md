# Sensu — wider sides, livelier attack in the centre (VST3 / AU)

![Sensu](docs/screenshot.png)
![Sensu, Dark theme](docs/screenshot_dark.png)

**Sensu** (扇子, a folding fan) takes a stereo signal apart into what both channels share (the centre) and what
they do not (the sides), and works on the two separately: the sides get wider, all of them or only the lower
half; in the centre only the moments when something hits are raised, what goes on between them is left alone.
The fan in the window opens as far as the sound that leaves the plug-in is wide.

- Windows: VST3 · macOS: VST3 + AU (Apple Silicon / Intel universal, macOS 10.15+)
- Built with [JUCE](https://juce.com) 9 · mono and stereo · 32- and 64-bit processing · latency about 13 ms
  (609 samples at 48 kHz, host-compensated)

## 설치 / Installation

**Windows** — `Sensu-windows.zip` 압축 해제 → `설치.bat` 더블클릭 → 관리자 승인 → DAW 재시작
(`C:\Program Files\Common Files\VST3`). 제거는 `제거.bat`. Close the DAW first: a plug-in file that is in use cannot
be replaced, and the installer says so.

**macOS** — 터미널에 아래 한 줄을 붙여 넣고 Enter (관리자 암호 필요 없음) → DAW 재시작:

```
curl -fsSL https://raw.githubusercontent.com/Osamuyuu/sensu/main/install-mac.sh | bash
```

It downloads `Sensu-mac.zip` from the latest release, copies both plug-ins into `~/Library/Audio/Plug-Ins` (replacing an
earlier copy) and removes macOS's quarantine flag from them (the build is not notarized). `bash install.command` in the
unpacked zip does the same; `uninstall.command` removes them.

## 기능 / Features

| | |
|---|---|
| WIDTH | level of the sides, −9 … +9 dB (0) |
| SPACE | the same for the sides below SHUFFLE only, −9 … +9 dB (0) |
| SHUFFLE | the upper end of SPACE, 150 … 1500 Hz (600 Hz) |
| LOW MONO | takes the sides out below 80 / 100 / 120 / 160 / 200 / 300 Hz (off) |
| ATTACK | raises (or softens) the onsets of what lies in the centre, −12 … +12 dB (0) |
| LENGTH | how long the raised sound lasts after a hit, 10 … 100 ms (30 ms) |
| FOCUS | which hits ATTACK is for: from LO (a kick) to HI (a snare, a hi-hat, consonants) |
| DRIVE | harmonics and rounded peaks for the centre only, 0 … 100 % (0 %); a centre at −12 dBFS keeps its level |
| OUTPUT | −12 … +12 dB (0 dB) |
| LOUDNESS, MATCH | how much louder the sound has become (K-weighted, before OUTPUT, the last ten seconds at most); MATCH turns OUTPUT the other way by that much |
| LISTEN | MONO: the sum of both channels, SIDE: the sides alone. Only for listening: an export and a project that is opened are always in stereo |
| Fan, dots, bar | the width of the output (the fan) and of the input (the dashed lines), where the sound lies (the dots), the correlation of the two channels |
| IN | lever down = bypass (the host's bypass), latency-compensated. The processing goes on underneath, so that switching back is seamless: to free the CPU, switch the insert off in the DAW |
| A / B | two sets of settings, *Copy to B / A*; both saved with the project |
| Undo / Redo | one step (up to 100) per knob move, click, typed value and A / B switch. Bypass, LISTEN and automation played by the host are not recorded |
| Hint bar | a line of help (Korean) for whatever the mouse is over |
| Themes, size | Sakura (the default) or Dark, UI scale 75 / 100 / 125 / 150 / 200 %, from the gear button; remembered per computer |

Knobs: drag, wheel, double-click = default, Ctrl-drag (Cmd on a Mac) = fine (a tenth). The value under a knob:
double-click to type (Enter = apply, Esc = cancel). No presets.

## How it works

1. **Two halves.** mid = (L + R) / 2, side = (L − R) / 2. WIDTH, SPACE and LOW MONO act on the side only, so the sum of
   both channels — what a mono speaker plays — stays what it was, however wide the sound gets (measured: the
   difference is that of 32-bit rounding).
2. **SPACE and SHUFFLE.** Raising the sides more in the lows than in the highs is an old idea (Blumlein's "shuffling";
   Gerzon, [*Stereo Shuffling: New Approach — Old Technique*](https://www.audiosignal.co.uk/Resources/Stereo_shuffling_A4.pdf)):
   loudspeakers give low frequencies less width than high ones. Here it is a shelf on the side, half of its gain at SHUFFLE.
3. **Linear phase.** Every filter is made of moving averages, which delay all frequencies by the same time. A filter that
   turned the phase of the sides against that of the centre would move sounds about and change the width by itself;
   these change the levels and nothing else. The sums are kept in whole numbers (64-bit integers), so nothing drifts and the
   block size makes no difference to a single bit.
4. **Onsets.** The mid is split into three bands (160 Hz, 2.5 kHz) that add up to it again. In each band the short-time
   power is compared with the highest it has been shortly before; that memory lasts longer than a period of the lowest
   voices. What rises well above it is an onset; a steady tone, a voice's pulses, vibrato and tremolo are not. The gain is there
   by the time a tenth of the hit's first 20 ms' energy has passed (that is what the latency is for), and falls over LENGTH.
5. **Only the centre.** An onset counts as far as the mid's power rises more than the side's. A hit on one side alone is left
   as it is, bit for bit; one between the centre and a side is raised in mid and side alike, so that it stays in its place.
6. **DRIVE.** A soft, slightly asymmetric curve on the mid at four times the sample rate. Only what the curve adds goes
   through the oversampling filters; the mid itself does not.
7. **At rest.** With every control at its default the output is the input, bit for bit, later by the latency. The latency is the same
   with every setting. Controls move to a new value in 20 ms without corners.

## Things to know

- **ATTACK raises peaks.** On a master leave room, turn OUTPUT down or put a limiter behind it: Sensu has none.
- **It makes the sound louder**, and louder sounds better. On excerpts of 50 songs WIDTH +3, SPACE +3, LOW MONO 100 Hz and
  ATTACK +6 made it 1.5 LU louder on average (3.0 at most). Use MATCH before judging.
- **A mono source stays mono.** Sensu widens the difference between the channels; where there is none it adds none.
- **About 12 ms of latency**: not for monitoring while recording.
- **Correlation under 0**: with WIDTH and SPACE high, sounds that lie mostly in the sides (wide pads, reverb) can push it under 0.
  The mono sum is still that of the input, but what the sides have gained is not in it: such sounds are quieter in mono than in stereo.

`tests/check_sensu.py` measures the built plug-in in a host (`SensuHost`): the sides' gain against the formula at every
frequency and rate, the phase, the untouched mid; what ATTACK leaves alone and what it raises, in time, place and length; DRIVE's level,
harmonics and aliasing; neutral = bit for bit, latency, block sizes, 64-bit, reset, bypass, LISTEN, mono, state, typed values, NaN
and bursts, denormals, tail, speed, clicks. `tools/SensuUiShot` opens the real editor without a window and checks sizes, lettering, the knobs,
the fan against known widths, MATCH against a measurement, hints, themes and scales, Undo / Redo and A / B. CI runs all of it.

## Build

Requirements: CMake ≥ 3.22, a C++17 compiler (Visual Studio 2019+ / Xcode 12.4+). JUCE 9.0.6 is fetched
automatically (or put a JUCE checkout in `./JUCE`, or pass `-DSENSU_JUCE_DIR=/path/to/JUCE`).

```
cmake -S . -B build                    # macOS: add -G Xcode
cmake --build build --config Release
```

Artefacts: `build/Sensu_artefacts/Release/VST3/Sensu.vst3` (and `AU/Sensu.component` on macOS).

## License

AGPL-3.0 (see [LICENSE](LICENSE)). Sensu uses the JUCE framework under its AGPLv3 option; if you
distribute a closed-source build you need a commercial JUCE licence instead.
VST is a registered trademark of Steinberg Media Technologies GmbH.
