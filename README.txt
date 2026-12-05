MIDEsser - crayon-drawn de-esser VST3 (JUCE 8)
==============================================
Same layout and options as the Waves DeEsser (per its user manual), drawn in the MIDDrum crayon style.

CONTROLS (as in the original)
- Threshold (0 to -80 dB): level above which attenuation happens in the sidechain. Drag the tag, mouse wheel
  (Shift = fine), double-click = back to 0.
- Audio: Split / Wide. Split applies the reduction only to the high band; Wide to the whole signal.
- Frequency (2 kHz - 16 kHz, default 5506): drag up/down (Shift = fine), mouse wheel, or double-click and type (6500 or 6.5k).
- SideChain: HighPass (looks at everything above Freq) / BandPass (a narrow band around Freq). Default HighPass.
- Monitor: Audio / S Chain (listen to just what the sidechain hears, to dial in Freq).
- Meters: Energy (sidechain level, aligned with the threshold scale), Atten (gain reduction, red), Output.
  The three numbers under them are infinite peak holds - click one to reset it.
- Toolbar: Undo / Redo, previous / next preset, A -> B (copy this setup to the other one), Setup A/B (switch),
  Save (preset file), menu. Click the preset bar for the list.
- Factory presets (from the manual): Default Preset 5506 Hz HighPass Split | Male Ess 4500 | Male Shh 3385 |
  Female Ess 6779 | Female Shh 5077 (the last four are BandPass + Split). The manual gives no thresholds for presets,
  so loading one sets Threshold to 0 dB - then pull it down until the esses are tamed.
- Your own presets are .mdpreset files (default folder: Documents\MIDEsser\Presets, listed in the preset bar).

HOW IT WORKS (manual, chapter 5)
Input -> sidechain (filter -> energy detector -> hard-knee compressor) -> attenuation -> applied to the audio path.
The filter only affects the sidechain, not the audio. Below threshold there is no attenuation; above it, more energy
means more attenuation.

CHOICES THE MANUAL DOESN'T SPECIFY (all constants at the top of Source/PluginProcessor.h)
- Ratio: infinite (the sidechain energy is held at the threshold), hard knee.
- Energy detector: 1 ms RMS. Attack 0.4 ms, release 40 ms.
- Sidechain filters: HighPass = 4th-order Butterworth (24 dB/oct); BandPass = two cascaded sections, Q 3 each.
- Split crossover: Linkwitz-Riley 4th order, half an octave below Freq. This reproduces the manual's description that
  the default 5506 Hz "will attenuate down to about 3 kHz, the main attenuation taking place from 5 kHz up" with less and
  less maximum reduction below Freq.
- Improvements over a plain implementation: 1.5 ms lookahead (latency is reported to the host, so it stays in time)
  so the reduction arrives before the 'ess' does; stereo-linked detection (the louder channel drives both, so the image
  doesn't wobble); smoothed frequency changes (no zipper noise when automating Freq); mono and stereo.

INSTALL (no coding) - same as MIDDrum
1. Create a NEW repository on GitHub called MIDEsser and upload everything inside this folder (including the
   hidden .github folder - if the Actions tab asks you to "set up a workflow yourself", paste the contents of
   .github/workflows/build-windows.yml there instead).
2. Actions tab > "Build MIDEsser (Windows VST3)" > wait ~10 min > download the artifact "MIDEsser-VST3-Windows".
3. Copy the MIDEsser.vst3 FOLDER into C:\Program Files\Common Files\VST3, then Re-scan in REAPER.

TESTED (Linux, headless; see Tests/EngineTest.cpp)
Transparency at 0 dB, reduction amount vs threshold, Split vs Wide, HighPass vs BandPass, Monitor, stereo link, mono,
silence, frequency automation, presets, A/B, undo/redo, preset files, host state, editor. The Windows build itself
has not been compiled by the author - if it prints an error, send it over. Not yet compared by ear against the
original Waves plugin.
