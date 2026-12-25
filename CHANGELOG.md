# Changelog

## 0.5.0 (finished, 2026-12-24)

- Tested in Logic on 2026-12-24: everything worked as described. The test, on the M4 Mac: a saved project as before with
  the menu on Init, the presets Slow Weather, Flicker Freeze, Wheel Trail, Touch and Your Pulse with Logic stopped, the
  seven from Soft Steps to Same Heartbeat while playing, choosing a preset again, and a changed control restored with a
  saved project. On the Intel Mac: the old project, the reload and two presets. One milestone was enough.
- Automatic checks (GitHub run 51721332130): engine test 248 checks, hold test 150, random section test 159, 626,172
  messages the same as the 0.2.0 engine's and 752,749 the same as the 0.3.0 engine's, mapper test 2,466, plugin-layer
  check 698, none failed; auval passed as a MIDI effect; pluginval passed at strictness 5 (AU and VST3); universal binary.

- A **Preset** menu at the top left of the window: Init and twelve presets (the README lists them). Opening a project
  never loads one; choosing the one already shown loads it again. Presets leave alone the MIDI out channel, Send as,
  the two CC number menus, the Tempo knob and the Trigger button.
- One new control at the end of the list (33rd, `preset`). The first 32 controls, their MIDI numbers and what they do
  are unchanged; the engine and the mapper are not touched.
- The plugin-layer check now uses fixed random numbers: a few checks, older ones included, could fail by chance. The
  plugin itself still gives every copy its own noise.

## 0.4.0 (finished, 2026-12-24)

- Tested in Logic on 2026-12-24: everything worked, no issues. The test: an old project as before, the hold following
  the random section's beat and its Random clock, legato notes and a chord, a quick rise with a slow fall, Signal moving
  a filter in the random rhythm through the mapper, and the settings restored with a saved project. One milestone was
  enough.
- Automatic checks (GitHub run 51687101471): engine test 248 checks, hold test 150, random section test 159, 626,172
  messages the same as the 0.2.0 engine's and 752,749 the same as the 0.3.0 engine's, mapper test 2,466, plugin-layer
  check 427, none failed; auval passed as a MIDI effect; pluginval passed at strictness 5 (AU and VST3); universal binary.

- Three new controls at the end of the list (30 to 32), each starting where it changes nothing:
  Hold follows (This clock, Random beat, Random clock), Count legato (every new note counts, chords within 30 ms as
  one) and Slew down (its own time for falling values).
- The first 29 controls, their MIDI numbers and what they do are unchanged, proved against frozen copies of the 0.2.0
  and 0.3.0 engines. The mapper is unchanged.
- The Hold and Clock boxes of the panel are rearranged to make room; the window keeps its size.

## 0.3.0 (finished, 2026-12-24)

- Tested in Logic on 2026-12-24 on both Macs (Apple Silicon M4 and Intel), all 8 steps worked, no issues seen or heard:
  an old project plays as before, the ticks landing with Logic's metronome, a one bar cycle and Stop, all six
  algorithms, Send as Note in a changing rhythm with nothing left sounding, a locked loop restored with a saved project,
  Tap, and the new mapper moving a knob from Random. One milestone was enough.
- Automatic checks (GitHub run 51675010370): engine test 248 checks, random section test 159, 626,172 messages the same
  as the 0.2.0 engine's, mapper test 2,466, plugin-layer check 390, none failed; auval passed as a MIDI effect;
  pluginval passed at strictness 5 (AU and VST3); universal binary.

- The random section, inspired by the tágh version 2: six algorithms (Classic stepped, Repeatable stepped, Chaos, LFO,
  Probability LFO, Downsampled LFO), one slider with the three-way toggle, CV, Lock, offset and level, the rhythm, and
  the tempo from Logic, Tap or the sample and hold's clock. Chaos and all the maths are our own.
- Two new outputs, off by default: Random (CC 94 + 95) and Random clock (CC 92 and / or note C#2).
- 14 new controls at the end of the list (16 to 29). The first 15, their MIDI numbers and what they do are unchanged,
  proved against a frozen copy of the 0.2.0 engine.
- The window is 1320 x 600 at 100%: the old panel on the left, the random section on the right. Dim controls are drawn
  more lightly.
- The mapper has two new sources at the end of its list, Random and Random clock.
- The build now turns red when auval or pluginval fails (before, it only noted it).

## 0.2.0 (finished, 2026-12-03)

- Tested in Logic on the Intel Mac on 2026-12-03: works, no issues detected. Not tried on the M4 Mac.
- New name: **Tyche RVG** (was particlehold). Codes, bundle id, file names, controls and MIDI numbers unchanged.
- New look: the "gold sections" look of Anamnesis 0.3.1, as in the approved mock-up (2026-12-03). The window is
  780 x 600 at 100% (was 780 x 470). Clock is now three lamps instead of a menu. Amber is gone: the + and - lamps show
  which side of 0 V the value is.
- The mapper's wording and its channel setting's name say Tyche RVG (the 0.1.0 mapper still works).
- Checks added: the title inside its area at every window size (also in the drawn pixels), every text fits, the live
  update lighter than drawing the whole panel, the name inside the built Audio Unit; golden list and state for 0.2.0.

## 0.1.0 (finished, 2026-11-22)

- Tested in Logic on both Macs (Apple Silicon M4 and Intel), all 9 steps worked as described: install, notes and
  chords taking new values with the scope and the LED, the mapper moving a filter cutoff, the slew gliding, hold and
  track wandering while held and freezing on release, the internal clock stepping on its own, Send as Note (C2) with
  nothing left sounding after Stop, the settings, mapper lane and window size restored with a saved project, and
  Logic's CPU meter on the Intel Mac with the Noise output and a second mapper lane running. One milestone was enough.
- Automatic checks (GitHub run 45070522103): engine test 248 checks, mapper test 1,975, plugin-layer check 264, none
  failed; auval passed as a MIDI effect; pluginval passed at strictness 5 (AU and VST3); universal binary.


- First build: repo layout, build workflow (engine self-test, mapper test, plugin-layer check with window pictures,
  universal AU + VST3, ad-hoc signing, auval as a MIDI effect, pluginval, package with the shared installer,
  INSTALL.txt and the mapper, private draft release), all from Bryn 0.1.0.
- AU MIDI effect (type `aumi`), no audio buses, zero latency. Codes `Phld` / `Pdot`.
- The engine (plain C++): Bryn's `Keys` and `Curve` unchanged (namespace only); Bryn's `CcStream` with a rest value per
  output; `Pulses` (the Clock output) and `Engine` adapted from Bryn; new `Clock` (internal clock, Low 0.05-4 Hz,
  High 0.5-40 Hz, half-high ticks), `Noise` (evenly spread white noise), `Glide` (the slew: Off, 5 ms to 10 s, the
  same time for any jump, on Bryn's Log curve). Sample and hold, hold and track, Level, the rectifier, the 0 V point
  (middle, or bottom with the rectifier on); Sources Noise, CC (14-bit pairs), Aftertouch, Pitch bend, Velocity;
  Clock Internal, Notes, Button only, with the Trigger button; rest on stop, reset, bypass and pauses.
- Outputs on channel 13 (changeable): Signal as 14-bit CC 75 + 76; Noise as CC 77 + 78 (off by default); Clock as
  CC 79, note 48 (C2) or both (Send as). Each with its own switch.
- The window as approved in the draft: the scope (input and output, 4 s), Source, Source CC, Level, Rectifier, Slew,
  Clock, Rate, Range, Trigger button, Mode switch, the present value with its LED and the clock and track lights,
  outputs with switches, numbers, level bars and lights, Send as. Resizable 80% to 200%.
- Full control list fixed (15 controls). Golden control list and a 0.1.0 saved state in `check/golden/`.
- The particlehold Mapper Scripter script (8 lanes: source, Learn target, min, max; sources Off, Signal, Noise, Clock);
  works alongside the Bryn, Hillside, Ogdoad and Strange Drift mappers.
