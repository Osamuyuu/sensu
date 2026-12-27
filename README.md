# Sensu — wider sides, livelier attack in the centre (VST3 / AU)

좌우는 더 넓게, 가운데에서 때리는 소리(킥 · 스네어 · 보컬 자음)는 더 또렷하게 만드는 플러그인입니다.

![Sensu, Simple](docs/screenshot_simple.png)

## 한눈에 보기

| 조절 | 하는 일 | 언제 만지나 |
|---|---|---|
| **WIDTH** | 좌우를 넓히거나 모읍니다 | 소리가 가운데로 몰려 답답할 때 올립니다 |
| **ATTACK** | 가운데 소리가 때리는 순간만 키웁니다 | 킥 · 스네어 · 보컬 자음이 묻힐 때 올립니다 |
| **LOUDNESS** | 원음보다 얼마나 커졌는지 보여줍니다 | 좋아진 것인지 커지기만 한 것인지 볼 때 |
| **MATCH** | 커진 만큼 OUTPUT을 되돌립니다 | 원음과 비교하기 전에 누릅니다 |
| **OUTPUT** | 나가는 크기를 정합니다 | 크기를 직접 맞출 때 돌립니다 |
| **OVER** | 출력이 0 dBFS에 닿으면 빨갛게 켜집니다 | 켜지면 OUTPUT을 내립니다 |
| **IN** | 내리면 원음이 그대로 나옵니다 | 걸기 전과 비교할 때 내렸다 올립니다 |

가운데 부채는 지금 소리의 좌우 폭만큼 펼쳐집니다. 점선은 원음의 폭입니다. 그 아래 막대의 표시가 빨간 쪽(모노 주의)에 머물면
모노로 들을 때 작아지는 소리가 많다는 뜻이니 WIDTH를 조금 내립니다.

## 이렇게 쓰세요

1. 마스터나 스테레오 버스에 걸고, 음악을 틀어 둔 채 WIDTH를 +2 ~ +4 dB로 올립니다. 부채가 점선 밖으로 벌어진 만큼이 넓어진 양입니다.
2. ATTACK을 +3 ~ +6 dB로 올립니다. 킥이나 스네어가 나올 때마다 노브 둘레에 띠가 차오르면 걸리고 있는 것입니다.
3. MATCH를 눌러 크기를 맞추고, IN을 내렸다 올리며 원음과 번갈아 듣습니다.

여기 적은 숫자는 시작값이고, 곡마다 다릅니다. 저음을 가운데로 모으거나(LOW MONO) 중저음의 공간감(SPACE), 때린 소리의 길이(LENGTH)까지 만지려면
오른쪽 위의 **Full**을 누릅니다. 소리와 설정, 창 크기는 그대로입니다. Full에서 바꿔 둔 것이 있으면 Simple에서 `Full (3)`처럼 개수가 보이고,
마우스를 올리면 맨 아래 줄에 무엇을 바꿨는지 나옵니다. 어두운 테마와 화면 크기(75 ~ 200 %)는 톱니바퀴에 있습니다.
이름이나 숫자, 램프가 무엇인지 궁금하면 마우스를 올려 보세요. 맨 아래 줄에 설명이 나옵니다.

![Sensu, Simple, Dark theme](docs/screenshot_simple_dark.png)

## 설치 / Installation

[최신 버전 내려받기 / Download the latest release](https://github.com/Osamuyuu/sensu/releases/latest)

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

## Full view

![Sensu, Full](docs/screenshot.png)
![Sensu, Full, Dark theme](docs/screenshot_dark.png)

**Sensu** (扇子, a folding fan) takes a stereo signal apart into what both channels share (the centre) and what
they do not (the sides), and works on the two separately: the sides get wider, all of them or only the lower
half; in the centre only the moments when something hits are raised, what goes on between them is left alone.
The fan in the window opens as far as the sound that leaves the plug-in is wide.

- Windows: VST3 · macOS: VST3 + AU (Apple Silicon / Intel universal, macOS 10.15+)
- Built with [JUCE](https://juce.com) 9 · mono and stereo · 32- and 64-bit processing · latency about 13 ms
  (609 samples at 48 kHz, host-compensated)

## 기능 / Features

| | |
|---|---|
| Simple / Full | two views of the same window. Simple: WIDTH, ATTACK, OUTPUT, MATCH, LOUDNESS, IN and OVER, larger, each with a few Korean words. Full: everything. The switch touches neither the sound nor the project nor Undo; the choice is remembered per computer, a new installation opens in Simple |
| `Full (3)` | in Simple: three settings that only Full shows are changed and have an effect now; the hint bar lists them. When LISTEN is on, Simple shows a red mark, and a click on it goes back to stereo |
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
| LISTEN | MONO: the sum of both channels, SIDE: the sides alone. Only for listening: an ordinary export and a project that is opened are always in stereo. An export in real time, or a recording of the output, takes what is heard: switch it off first |
| Fan, dots, bar | the width of the processed sound (the fan) and of the input (the dashed lines), where the sound lies (the dots), the correlation of the two channels; the stereo sound, whatever LISTEN is set to |
| IN | lever down = bypass (the host's bypass), latency-compensated. The processing goes on underneath, so that switching back is seamless: to free the CPU, switch the insert off in the DAW |
| A / B | two sets of settings, *Copy to B / A*; both saved with the project |
| OVER | the output has reached 0 dBFS (lit for 1.5 s), in bypass too |
| Undo / Redo | one step (up to 100) per knob move, click, typed value, A / B switch and Copy. Bypass, LISTEN and automation played by the host are not recorded |
| Hint bar | a line of help (Korean) for whatever the mouse is over: the controls, their names, scales and lamps |
| Themes, size | Sakura (the default) or Dark, UI scale 75 / 100 / 125 / 150 / 200 %, from the gear button; remembered per computer. A window that would be larger than the screen opens as large as fits, the chosen scale stays saved |

Knobs: drag, wheel, double-click = default, drag with Ctrl (Cmd on a Mac) or Shift = fine (a tenth). The value of a knob:
double-click to type (Enter = apply, Esc = cancel). SHUFFLE takes 1200, 1,200, 1.2k and 1.2 for 1200 Hz. No presets.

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
   as it is, bit for bit; one between the centre and a side is raised in mid and side alike, and in the side as SPACE and
   LOW MONO have left it, so that it stays in its place and the lows stay in the middle.
6. **DRIVE.** A soft, slightly asymmetric curve on the mid at four times the sample rate. Only what the curve adds goes
   through the oversampling filters; the mid itself does not.
7. **At rest.** With every control at its default the output is the input, bit for bit, later by the latency. The latency is the same
   with every setting. Controls move to a new value in 20 ms without corners.

## Things to know

- **ATTACK raises peaks.** On a master leave room, turn OUTPUT down or put a limiter behind it: Sensu has none.
- **It makes the sound louder**, and louder sounds better. On excerpts of 50 songs WIDTH +3, SPACE +3, LOW MONO 100 Hz and
  ATTACK +6 made it 1.5 LU louder on average (3.0 at most). Use MATCH before judging.
- **A mono source stays mono.** Sensu widens the difference between the channels; where there is none it adds none.
- **About 13 ms of latency**: not for monitoring while recording.
- **Correlation under 0**: with WIDTH and SPACE high, sounds that lie mostly in the sides (wide pads, reverb) can push it under 0.
  The mono sum is still that of the input, but what the sides have gained is not in it: such sounds are quieter in mono than in stereo.

`tests/check_sensu.py` measures the built plug-in in a host (`SensuHost`): the sides' gain against the formula at every
frequency and rate, the phase, the untouched mid; what ATTACK leaves alone and what it raises, in time, place and length; DRIVE's level,
harmonics and aliasing; neutral = bit for bit, latency, block sizes, 64-bit, reset, bypass, LISTEN, mono, state, typed values, NaN
and bursts, denormals, tail, speed, clicks. `tools/SensuUiShot` opens the real editor without a window and checks the knobs, the fan against known
widths, MATCH against a measurement, the wheel in small parts, hints, themes, scales and small screens, Undo / Redo and A / B, both views and the
switch between them, and measures in the picture how large every text is and how much it stands out from what is behind it. CI runs all of it.

## Changes in 1.1.0

New:

- Two views, switched beside the gear: Simple shows WIDTH, ATTACK, OUTPUT, MATCH, LOUDNESS, IN and OVER, large and with a few
  words on what each does; Full has everything, arranged as before. An update opens in Simple the first time, one click on Full brings
  the panel back, and that choice stays. `Full (3)` counts what is changed there and not visible in Simple.
- Larger letters. At 100 % and in em px, what a text program calls "15 px": names and numbers had 11.3 px and values 12, now
  names have 18 or more and values 20 or more in Simple, 14 in Full, and no text is under 13.
- Easier to read, measured on the picture of the window: the lowest contrast of a text went from 4.3 : 1 to 5.5 : 1, that of
  switched-off buttons from 2.4 to 3.6 : 1; pointers, scales, the fan's edges and the bar, some of them at 1.5 : 1 before, all
  have 3 : 1 or more in both themes.
- The names, scales, rings and lamps have a hint too, not only the controls.
- Shift-drag is fine movement, like Ctrl-drag (Cmd on a Mac).
- Nothing opens larger than the screen; the chosen scale stays saved.

Fixed (each reproduced on 1.0.0):

- ATTACK put the lows that LOW MONO had taken out of the sides back into them while a hit was raised, and did not follow SPACE:
  a hit beside the centre moved. See "The sound" below.
- LOUDNESS went on showing the old sound's number when a control was moved while the host was stopped, and MATCH went by it. Now
  it shows "-" until the new setting has been heard.
- MATCH asked for more than a second of sound for ever when only single hits played, one every two seconds for example.
- Small messages of the wheel (a touchpad, a fine wheel) moved a knob by at least one step of its value each: one notch in 120
  parts sent WIDTH and ATTACK to the end of their range, and SHUFFLE and LENGTH did not move at all. They add up now.
- Copy to B / A was no step of Undo, and Undo / Redo past it lost the copy.
- LISTEN's SIDE was silence on a mono track. LISTEN does nothing there now.
- SHUFFLE typed as `1,200` or `1.2` became 150 Hz.
- OVER stayed dark in bypass although the output was over 0 dBFS.
- A right or a middle click turned knobs, flipped IN and pressed buttons.
- With very large buffers (16384 samples at 48 kHz) the fan's dots faded between one block and the next.
- One failed reading of the settings file threw an open window back to Sakura at 100 %; with a write-protected file every choice
  held the window up for a second.
- `설치.bat` / `제거.bat`: an apostrophe in the folder's path no longer ends in "permission was not granted" without a prompt. From
  folders in which Windows cannot start a batch file as administrator (`&` or `^` in the path, `( , ; =` in a path without a blank,
  `@` in one with a blank) the scripts say so before the prompt, and what to do, instead of "in use". A path that is too long to
  copy from is refused before the installed version is touched.

The sound: a project that uses ATTACK together with SPACE or LOW MONO sounds different in one point: hits beside the centre keep
their place, and the lows that LOW MONO gathers stay in the middle while a hit is raised. The sum of both channels is the same.
With every other setting the output is that of 1.0.0, bit for bit (195 renders of the test suite and 132 random settings, compared
on Windows), and so are the parameters and what a project saves.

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
