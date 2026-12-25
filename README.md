# Tyche RVG

Called **particlehold** until 0.1.0. The repo, the file names (`particlehold.component`), the bundle id and the codes
keep that name, so saved projects keep finding it and installing replaces the old version.

An original AU MIDI effect for Logic Pro: a sample and hold. Notes (or its own clock) in; the held value, the white
noise and the clock out as MIDI CC, which a Scripter mapper moves onto any knob on the same track. Inspired by the
Instruō tágh (legacy version), a sample and hold module. It is not a copy, contains no Instruō code or artwork, and is
not affiliated with Instruō. The tágh is an analog module with no published firmware; its manual was used only to
understand what the controls do. The maths is our own. It follows Bryn and reuses its engine.

Status: **version 0.5.0, finished** (the Preset menu; everything before it unchanged).
Tested in Logic on 2026-12-24: everything worked as described, on both Macs (Apple Silicon M4 and Intel). Version 0.4.0
(Hold follows, Count legato and Slew down) was tested in Logic on 2026-12-24 with no issues. Version 0.3.0 (the random section) was tested in Logic on 2026-12-24 on both Macs (Apple Silicon M4 and Intel): all 8 steps of
the test worked, with no issues seen or heard. Version 0.2.0 was tested in Logic on 2026-12-03 on the Intel Mac, 0.1.0
on 2026-11-22 on both Macs: they worked as described.

## What it does

Put Tyche RVG in a **MIDI FX slot** above any instrument. Your notes sound as normal; each new note also takes a
new value and holds it, the panel shows it, and it goes out as MIDI CC. Defaults: Sample and hold, Clock Notes,
Source Noise, Level 100%, rectifier off, Slew off, MIDI out channel 13, Signal and Clock on, Noise off, Send as CC.

- **Mode** (the module's toggle):
  - *Sample and hold*: a new value at every rising edge of the clock (a new note, an internal clock tick, the
    Trigger button), held until the next.
  - *Hold and track*: follows the input while the clock is high (a note held, the first half of each internal tick,
    the button held), and holds the value it had when the clock fell.
- **Source** (the module's Signal input; with nothing plugged in, the module samples its own white noise):
  - *Noise* (the default): white noise, every value from the bottom to the top equally likely.
  - *CC*: the controller chosen in the **Source CC** menu (1, the mod wheel, by default), from any channel. A
    controller's middle (64) counts as 0 V. If the number is the first half of a 14-bit pair (CC 0-31 with 32-63, or
    the particledots pairs: Bryn's 80 / 81, Strange Drift's 106-112 / 113-119), the second half is read too, so a
    plugin sitting above Tyche RVG is sampled at full detail.
  - *Aftertouch* (channel or polyphonic, the latest of either), *Pitch bend*, *Velocity* (of the latest note).
- **Level** (0 to 100%): scales the input towards 0 V. At 100% with the rectifier off a sampled controller comes out
  at exactly the value it went in.
- **Rectifier** (off / on): flips everything below 0 V upward, so the output only goes up from 0 V.
- **0 V**: with the rectifier off, 0 V is the middle of the output (8192 of 16,383): values go both ways from it.
  With the rectifier on, 0 V is the bottom (0). Level and the rectifier work on the input, as on the module: they
  change the next value, not the one being held.
- **Slew** (Off, or 5 ms to 10 s; the knob's far left is Off, its centre 224 ms): each new value is reached by a glide
  that starts fast and slows as it arrives, like the module's analog slew. A big jump and a small one take the same
  time; the glide arrives exactly Slew after the sample moment. A new value during a glide starts from where the output
  is: no jump. In hold and track the output chases the moving input smoothly (the manual's "inverse low pass filter").
- **Clock** (the module's normalled internal clock and its Clk In):
  - *Notes* (the default): your notes are the clock.
  - *Internal*: **Rate** and **Range**, Low 0.05 to 4 Hz (one step every 20 s up to 4 a second), High 0.5 to 40 Hz;
    equal ratios for equal turns, centre 0.45 Hz Low, 4.5 Hz High. High for the first half of each tick.
  - *Button only* (the module's "dummy cable"): only the Trigger button.
  - The round **Trigger button** works with all three (it and the clock act as one gate: pressed while the clock is
    already high it adds nothing). It can be automated; a project never opens with it held.
- **Outputs**, each with its own switch:
  - *Signal*: the held value, after the slew, as 14-bit CC. Switched off it sends 0 V once, then nothing.
  - *Noise* (off by default): the white noise as 14-bit CC, a new value about every 6 ms (as fast as a CC usefully
    goes); about 330 MIDI messages a second, hence off by default.
  - *Clock*: high while the clock is high, at least 20 ms (back-to-back notes merge into one longer gate).
    **Send as**: *CC* (127 while high, then 0; for the mapper), *Note* (C2, velocity 100, released when it falls;
    plays the instrument, for example a drum pad) or *Both*, on the MIDI out channel.
- **The panel** shows, live: the last 4 seconds (the input faint, the output cream, a gold ring at each sample
  moment); the present value with its + and - lamps (brighter further from 0 V), the number and *holding / tracking /
  gliding*; the clock and track lamps; each output's level bar and lamp. See *The panel* below.
- **Resizing**: drag the bottom-right corner; 80% to 200% (1056 x 480 to 2640 x 1200), proportions locked, size saved
  with the project. Projects saved by 0.1.0 and 0.2.0 open at the same scale (the window is wider: 1320 x 600 at 100%,
  was 780 x 600), and never wider than the screen.

## Presets (0.5.0)

The **Preset** menu, top left of the window. Choosing a preset sets the controls; choosing the one already shown sets
them again. The menu shows the last preset picked, also after you change a control. **Opening a project never loads a
preset**: it brings back the controls as they were saved. A project from before 0.5.0 shows *Init* with its own
settings (picking Init there resets them).

| Preset | What you hear or see |
|---|---|
| Init | Everything back to the start: each new note takes a new value; the random section off. |
| Slow Weather | No notes and no Play needed: Signal drifts somewhere new about every 3 1/2 seconds. |
| Flicker Freeze | Hold a key and the value flickers wildly; let go and it freezes where it landed. |
| Wheel Trail | While a key is held, Signal follows the mod wheel (the Source CC) up quickly and sinks slowly. |
| Touch | How hard you play sets the value, soft low and hard high, legato notes included. |
| Soft Steps | Random: a new value every beat, with rounded edges. |
| Eight-Step Phrase | Random: eight steps locked in a loop. Turn Lock off for new ones. |
| Loose Wire | Random: chaos, fluttering, swinging and drifting. |
| Bar Wave | Random: a smooth triangle, one rise and fall a bar. |
| Stutter Wave | Random: a ramp over half a bar that sometimes doubles or triples its speed. |
| Stair Wave | Random: climbs and falls in eight stairs a bar. |
| Same Heartbeat | With Logic playing, both halves step together in a changing rhythm. |
| Your Pulse | No Play needed: your notes set the beat, Random steps in time and sometimes splits it. |

*Soft Steps* to *Same Heartbeat* switch Random and Random clock on and, with Logic's tempo, run while Logic plays.
Presets leave alone the MIDI out channel, Send as, Source CC, the CV controller number, the Tempo knob and the Trigger
button, and they do not set up the mapper.

## Three additions to the sample and hold (0.4.0)

All three start where they change nothing.

- **Hold follows** (This clock / Random beat / Random clock): what makes the sample and hold step.
  - *This clock* (the default): the Clock section, as always.
  - *Random beat*: every beat of the random section. *Random clock*: every pulse of its rhythm, so both halves of the
    plugin move together. High for the first half of each (hold and track tracks then). The Clock output follows too.
    It works with Random and Random clock switched off (nothing of theirs is sent). With Logic's tempo it steps only
    while Logic plays.
  - The Trigger button works with all three. Changing it never makes a sample moment.
  - The random section always listens to the Clock section itself, never to the hold. So with its tempo on S&H clock and
    the hold on Random clock, your notes set the beat and the hold steps in the rhythm made from it.
- **Count legato** (off / on, for Clock on Notes): a new note while another is held is a sample moment too, and the Clock
  output ends and starts again. Notes within 30 ms of the last one counted are fingers of the same chord and do not
  count. Releases never count.
- **Slew down** (Same, Off, or 5 ms to 10 s): the time for falling values; Slew is then the time for rising ones. Far left
  is *Same*: Slew works both ways. In hold and track a quick rise and a slow fall ride along the peaks of the input.

## The random section (0.3.0)

Beside the sample and hold, on the right of the window: two more outputs, **Random** and **Random clock**, both off by
default. With both off the section is asleep. It never changes what the sample and hold does or sends.

- **Tempo** (what makes the beats):
  - *Logic* (the default): the song's tempo and position; **Beat** sets a beat's length (4, 2 or 1 bars of 4/4, 1/2,
    1/4, 1/8, 1/16). It runs only while Logic plays; Stop sends 0 V. Started in the middle of a beat, it waits for the
    next one (the LFOs start at once, at their place in the beat).
  - *Tap*: always runs, at the **Tempo** knob (10 to 300 BPM). Two presses of **Tap** set the knob and start the beat;
    more in the same rhythm are averaged. The LFOs' speed, and a turned knob, glide to the new tempo in half a second.
  - *S&H clock*: every sample moment of the sample and hold (notes, internal clock, Trigger button) is a beat. A beat's
    length is the time between the last two. After the last one no more steps come; the LFOs run on.
- **The slider and what it moves** (the module's three-way toggle):
  - *Algorithm*: the slider sets the algorithm; one pulse a beat.
  - *Rhythm*: the slider sets the rhythm: each beat is split into 1, 2, 3 or 4 equal pulses. 0%: always 1. Up to 33%:
    1 or 2; up to 67%: 1 to 3; above: 1 to 4. At each beat the chance of a new pick is the slider's percentage. The
    algorithm keeps the setting it had when the toggle went to Rhythm (saved with the project).
  - *Both*: the slider sets both. Never faster than 40 pulses a second.
- **Algorithms** (stepped ones step at each pulse) and **CV** (the knob, -5 to +5 V, plus what its menu adds: a
  controller read as 0 to +5 V or as -5 to +5 V, aftertouch 0 to +5 V, pitch bend -5 to +5 V, or velocity 0 to +5 V):

| Algorithm | Slider | CV |
|---|---|---|
| Classic stepped | slew: 0 to 100% of the step (at 100% it arrives as the next one comes) | up: adds slew. Down: the chance of a new step, 100% at 0 V to 0% at -5 V |
| Repeatable stepped | the loop's length, 1 to 16 steps | 4.71 V or more locks the loop |
| Chaos | up: plain steps; down: full chaos | adds to the slider (5 V = its whole length) |
| LFO | sine, triangle, ramp, square, inverted sine, crossfading; one cycle a beat | adds to the slider and runs on into the upside-down shapes (falling saw at slider 50%, +5 V) |
| Probability LFO | the same | the same; one cycle a pulse, so its speed follows the rhythm |
| Downsampled LFO | the same shapes | down: steps tied to the cycle, 32 a cycle to 2 at -5 V. Up: free steps, 50 a second to 0.5; +5 V stalls it |

- **Lock**: Repeatable repeats its last steps as a loop; the loop starts at its first step after Stop and is saved with
  the project. The other algorithms freeze their output; the Random clock runs on.
- **Offset, then Level**: (value + offset) x level, kept within -5 to +5 V. Level 0% is always 0 V. Offset +5 V and
  Level 50% give 0 to +5 V.
- **Random clock**: high for half of each pulse, at least 20 ms. It follows **Send as**.
- 0 V is the middle (8192). Stop, bypass, Logic resetting the plugin: 0 V at once and the Random clock ended.

## The panel (0.2.0, widened in 0.3.0)

The particledots "gold sections" look, taken from Anamnesis 0.3.1: black, gold hairline frames, cream knob caps in
gold range arcs, spaced capitals, the title in Marcellus between two ornament lines, and blue lamps as the only colour
(meaning on or chosen). Sections: **Output** (the last 4 seconds and the present value), **Input** (Source, Source CC,
Level, Rectifier), **Hold** (Mode, Slew), **Clock** (Clock, Rate, Range, Trigger), **Outputs** (the three switches,
Send as); the MIDI out channel is top right. Flow lines: Input and Clock into Hold, Hold to the trace and to the Signal
output, Clock to the Clock output. The Noise output has none: it is the raw noise. A controller name too long for the
Source CC box is written under it. The fixed artwork is drawn once into a stored picture; only the live areas are
redrawn up to 30 times a second. Fonts: Space Grotesk and Marcellus (SIL Open Font License, in `plugin/Fonts/`).

## Notes and the clock

The same rules as Bryn (its `Keys` is used unchanged):

- With Clock on Notes, the clock is high while **any** key is held (any channel), or while the Trigger button is held.
- **A chord** is one sample moment. **Overlapping (legato) notes**: a new key while another is held is not a new
  sample moment (unless Count legato is on, 0.4.0). **Back-to-back notes** (one ends at the exact sample the next starts) are two.
- A key pressed twice without a release counts once; its first release lets it go (a missing note-off can never hold
  the clock high). Velocity 0 is a release. All Notes Off / All Sound Off release that channel's keys.
- A zero-length note (on and off at the same sample) is a one-sample clock: one sample moment.
- **Rest**: transport stop, Logic resetting the plugin, bypass, and a pause of more than a second in Logic's calls send
  Signal and Noise straight to 0 V (sent if not already there), end the Clock (CC 0 and/or note-off), release every
  key and forget the Trigger button until it is let go. A key's later release then does nothing. The internal clock
  starts again: its next tick comes half a tick later, so 0 V is always sent first. The Noise output runs on whenever
  Logic runs the plugin.
- **A sample and hold holds**: after the last note the Clock goes low but Signal keeps its value (that is the point of
  it) until the next note or a rest.
- **Changing a control never makes a sample moment or starts the Clock.** A new Clock source is taken as it stands:
  if it is high (a key already held), it counts once it has been low. Switching to hold and track while the clock is
  high waits for the next edge; switching back to sample and hold holds where it is. Changing Send as or the channel,
  or switching an output off, ends whatever it had on at once; changing the channel sends 0 V on the old channel.
- Zero latency: every incoming message (notes, controllers, pitch bend, aftertouch, program changes, sysex) passes on
  unchanged, at its own sample, in order. One limit: a plugin cannot send MIDI while it is being removed from its slot.

## How the values reach a knob in Logic

Logic has no CV. Signal and Noise go out as 14-bit CC pairs (16,384 steps instead of 128), the Clock as a CC (127 / 0),
a note, or both, all on channel 13:

| Output | Signal | Noise | Clock | Random | Random clock |
|---|---|---|---|---|---|
| coarse CC | 75 | 77 | 79 | 94 | 92 |
| fine CC | 76 | 78 | | 95 | |
| note (Note / Both) | | | 48 (C2) | | 49 (C#2) |
| from | 0.1.0 | 0.1.0 | 0.1.0 | 0.3.0 | 0.3.0 |

None of these numbers is used by Bryn (channel 14: CC 80-83, 90, notes 45-47), Hillside (channel 16: CC 3, 35, 9, 41,
85-89, notes 40-44), Ogdoad (channel 16: CC 12-31, 44-63, 102-105, notes 36-39) or Strange Drift (channel 15:
CC 106-119), on any channel, so all five can share a track (even all on one channel). Every CC that MIDI leaves
completely without a job is taken by those four; CC 75-79 are the next best: MIDI names them "sound controllers 6-10"
and only suggests uses for 75-78 (decay, vibrato rate, depth, delay); 79 has none. The mapper stops them before the
instrument. The pairs are direct pairs (75 / 76, 77 / 78), as Bryn's 80 / 81.

The **Tyche RVG Mapper** (a Scripter script, in the download as `Tyche RVG Mapper (paste into Scripter).txt`,
source in `tools/mapper/particlehold-Mapper.js`) sits in a MIDI FX slot below particlehold. It has 8 lanes; each lane
has a Source (Off, Signal, Noise, Clock, Random, Random clock), a Target (Logic's *Learn plug-in parameter*), and Min % / Max %. It moves the
learnt knob on any plugin below it on the same channel strip and stops Tyche RVG's CC from reaching the instrument;
everything else passes through, the other four plugins' CC included. The Clock source jumps the knob from Min to Max
while high (Send as CC or Both). With the rectifier off, 0 V sits in the middle of Min..Max; with it on, at Min.
`INSTALL.txt` in the download has the steps.

**With Bryn, Hillside, Ogdoad and Strange Drift on the same track:** the plugins first, then the mappers in any order.
Tyche RVG only hears what comes from above it, so to sample another plugin's output put Tyche RVG below it and
choose that CC as the Source (CC 20 is Ogdoad's LFO 1: the manual's "Track & Hold Synth Voice" patch). Trigger notes
from a plugin above (Ogdoad's, or Bryn's gates with Send as Note) clock it too (the manual's "West Coast Synth Voice").

**Smoothness and CPU.** As Bryn (its `CcStream` rules): a value is sent once it has moved at least 0.2% and 6 ms have
passed, or after 100 ms for smaller moves, and at most once per audio block; nothing while it stands still. Every new
value (without the slew) and every glide's arrival is exact: sent at its own sample. That is why the fastest clock is
40 Hz: every step still reaches Logic at any buffer up to 1024 (checked at 44.1 kHz). At Logic's usual 256-sample
buffer, glides of about **50 ms or longer** move a knob smoothly. Measured in the engine test (buffer 256): a 4 Hz
clock with a 100 ms slew sends about 110 MIDI messages a second (Signal and Clock); the Noise output alone about 330;
hold and track on noise about 170. The engine uses under 0.1% of one core at its heaviest settings.

## The manual, and how it was read

1. **Signal input** (no CV in Logic): the Source menu: the noise (as on the module with nothing plugged in), any
   controller (14-bit where it is a pair), aftertouch, pitch bend or velocity.
2. **White noise output**: raw noise changes every sample and cannot travel as MIDI CC. The noise stays inside, as the
   default Source; its output jack becomes the optional Noise output, a new value at every MIDI step (about 6 ms).
3. **Clk In**: notes (Clock: Notes). The dummy cable: Clock: Button only.
4. **Clock speeds**: not given. Low 0.05-4 Hz, High 0.5-40 Hz (MIDI cannot carry the module's audio rates).
5. **Internal clock high time**: not given; hold and track needs one. Half of each tick.
6. **Noise**: its spread and loudness are not given. Evenly spread, full scale at Level 100%.
7. **Slew**: times and curve not given. Off to 10 s, a fast-then-slowing glide taking the same time for any jump (an
   analog slew through a capacitor), which fits the manual calling it an inverse low-pass control.
8. **Hold and track** "locks onto a steady voltage derived from the input": the input's value at the last sample the
   clock was high.
9. **Manual Trigger with a clock running**: the button and the clock are one gate.
10. **Level before or after the rectifier**: not said; the result is the same either way.
11. **Bipolar and unipolar**: the output's 0 V is the middle (rectifier off) or the bottom (on); the mapper's Min and Max
    place it on the knob.
12. **The LED** (white positive, amber negative, brightness = amplitude): the panel's big light, the scope's colours
    and the Signal light.

## The version 2 manual (0.3.0), and how it was read

The random section follows the tágh version 2's manual (32 pages, 2023). It gives no maths; all of it here is our own.

1. **Chaos** (page 16 says it "might flutter, cycle, wobble", give a random voltage or drift): **invented**. At each
   step, with the chance the slider gives, one of five moves: a zigzag of 3 to 6 turns, 1 to 3 smooth waves, swings
   that settle, a plain step, or a straight drift. The lower the slider, the wider the swings.
2. **The rhythm**: the splits 1 to 4 are the ones the manual draws (page 7); the odds are ours.
3. **Downsampled LFO, negative CV** (page 19): the text says nearly the same for both directions; the drawing marks
   negative "BPM related". So negative ties the steps to the cycle, positive runs free. The patch on pages 29-30 sets
   "steps per cycle" with a positive voltage, which fits the negative side better.
4. **Lock voltage**: 4.71 V on page 15, +5 V on page 24. 4.71 here.
5. **The toggle up** (page 8, "clocked by the tempo or random trigger signals"): the random triggers. What the
   algorithm's own setting then is, the manual does not say: it stays where it was.
6. **LFO phase**: not aligned to the beat on the module. With Logic's tempo it is here, so playback repeats.
7. **Lock** joins two things: the gate that locks Repeatable, and the Tap button's lock of the output (page 11).
8. **Clock In**: S&H clock. **CV In**: the CV knob and its menu.

## Left out

- From version 2: stalling the clock (page 11 and 12 also differ on what the slider does then), the Shift button's
  combinations, factory reset, the audio patches.

- The audio patches (audio-rate downsampling, the slew as a low-pass filter on audio), audio-rate clocks, the noise as
  audio: MIDI carries none of these.
- CV into the Signal input beyond the MIDI sources above.

## Later (not planned; only built if asked)

- Tapping the tempo with a note or a pedal.
- Bell-shaped noise (crowding near the middle).
- A "positive / negative" gate output.

## Folders

| Folder | What it is |
|---|---|
| `engine/` | The engine. Plain C++, no plugin code. From Bryn 0.1.0, unchanged except the namespace: `Keys`, `Curve`. From Bryn with one addition (a rest value per output): `CcStream`. Adapted from Bryn: `Pulses` (the Clock output), `Engine`. New: `Clock` (the internal clock), `Noise`, `Glide` (the slew, on `Curve`), `Outputs.h` (the MIDI numbers). 0.3.0: `RandomEngine`, `RandomClockOut`. `frozen-0.2.0/` is an untouched copy of the 0.2.0 engine, for the test that nothing changed; `frozen-0.3.0/` the same for 0.3.0. |
| `plugin/` | The plugin wrapper: what Logic sees (an AU MIDI effect), the list of controls (`Parameters`), and the panel (`PluginEditor`, `Style`). |
| `check/` | `particleholdCheck`: a console program that tests the plugin layer without a host; `golden/` holds the control list and a saved state of each version. |
| `tools/mapper/` | The Scripter mapper script. |
| `tools/install/` | `Install-Unofficial-Plugin.command`, the same installer as the other particledots plugins (Audio Unit only). |
| `.github/workflows/` | The automatic build. |

## Checks run on every push

- **Engine self-test** (Linux): the defaults; timing: the same trace sample for sample at every block size (1, 32 to
  1024 and random) in five setting groups, every step and glide arrival at its exact sample in the MIDI; internal
  clock ticks within one sample of (k + 0.5) / rate at 44.1, 48 and 96 kHz from 0.15 to 40 Hz; slews of 5 ms to 3 s
  arriving within one sample at all three rates; notes at their own samples at all three rates; sample and hold and
  hold and track; Level and the rectifier and the 0 V point; every source (14-bit pairs of every particledots plugin,
  aftertouch, pitch bend, velocity); the slew's shape, same time for any jump, no jump mid-glide or on a new Slew;
  Rate and Range; Internal / Notes / Button only and the Trigger button; rate changes keeping the phase; the note rules
  (chords, legato, back-to-back, zero-length, double presses, All Notes Off); rest (0 V and the Clock's end at the
  first sample, the later release ignored, bypass); 200 control changes while a key is held starting nothing; outputs
  switched off and channel changes; every step reaching the receiver at 40 Hz with a 1024 buffer; the 6 ms / 0.2%
  rule; the noise evenly spread; two stuck-note fuzzes of about 50,000 random events each; CPU and MIDI rate.
- **Unchanged test** (0.3.0): the engine against the frozen 0.2.0 engine in 24 long random sessions (480,000 blocks),
  half of them with the random section on and changing: every old message the same, in order, at the same sample.
- **Unchanged since 0.3.0 test** (0.4.0): the same against the frozen 0.3.0 engine, random section included, with the
  three 0.4.0 controls at their defaults: 24 sessions, 480,000 blocks.
- **Hold test** (0.4.0): every beat and pulse followed at its own sample with each tempo source and buffer size; no
  circle with the S&H clock; legato notes, chords, runs, back-to-back notes; rising and falling times exact at three
  sample rates, no jumps; two fuzzes of 60,000 blocks.
- **Random section test** (0.3.0): beats on the song's grid at every beat length, tempo, sample rate and buffer size;
  cycles, jumps, tempo changes, starting mid-beat; Tap; the S&H clock; the rhythm's splits and odds; each algorithm's
  slider and CV; every loop length; the lock voltage; the LFO shapes with no jumps; the downsampling steps; offset and
  level; every CV source; switches and channels; the same result at every buffer size; two fuzzes of 60,000 blocks; CPU.
- **Mapper test**: the real mapper script in a stand-in for Scripter, fed by the engine's real MIDI stream: Signal and
  Noise lanes value for value, Min / Max, upside down, 14-bit detail, the Clock source following the real Clock stream
  (and the Clock note passing to the instrument in Note and Both), Off lanes, the channel setting, notes and everyone
  else's CC passing, and the five mappers (Tyche RVG, Bryn, Hillside, Ogdoad, Strange Drift) chained in all 120
  orders, with Tyche RVG on its own channel and on Hillside's and Ogdoad's.
- **Plugin-layer check** (`particleholdCheck`): golden control list and saved state; MIDI-effect flags, no audio buses,
  no latency, the defaults; the MIDI path (everything passes unchanged and in order, channel 13, 0 V at the start, a new
  value and the Clock at the note's sample, velocity 0, 0- and 1-sample blocks, another out channel, Note and Both, the
  internal clock without notes, every source read from real MIDI); automation of every control with and without a held
  note; transport stop, reset, releaseResources, prepareToPlay, All Notes Off, bypass and a pause in Logic's calls while
  tracking, with the Clock as CC and as notes; the internal clock after a stop; two stuck-note fuzzes through the real
  plugin (one with bypass); the look (the title inside its area at every window size, every text fitting, the live update lighter than
  drawing the whole panel); the panel (design size, every control live and moving only its own parameter, the texts
  under the knobs, the Trigger button, the clock and track lights, the output lights, the scope, resizing limits, saved
  size); since 0.5.0 the presets (each sets exactly its controls and leaves the others, does what its line says, is
  never loaded by opening a project, and 80 changes while playing leave nothing on). The run uploads pictures of the window (artifact **particlehold-window-pictures**).
- **macOS build**: universal binary (Apple Silicon + Intel), ad-hoc signing, Apple's `auval -v aumi Phld Pdot`,
  pluginval at strictness 5 (AU and VST3; since 0.3.0 a failure of either turns the build red), and the package (installer identical to the shared one, INSTALL.txt with
  the mapper steps, the mapper).

## Getting the plugin

1. Open the **Actions** tab of this repo and click the latest **Build particlehold** run.
2. At the bottom, under **Artifacts**, download **particlehold-macOS** and unzip it (twice: the download is a zip
   containing `particlehold-macOS.zip`).
3. Inside the `particlehold-macOS` folder are `particlehold.component`, `particlehold.vst3`, `INSTALL.txt`,
   `auval.log`, the pluginval logs, `Tyche RVG Mapper (paste into Scripter).txt` and
   `Install-Unofficial-Plugin.command`.
4. In Terminal, once, clear the download block: `xattr -dr com.apple.quarantine ~/Downloads/particlehold-macOS/*`
   (adjust the path if you unzipped elsewhere).
5. **Easy install (Logic, Audio Unit):** double-click `Install-Unofficial-Plugin.command`. It asks for your Mac
   password once, installs the AU for all users and restarts the AU registrar.
6. In Logic it is a MIDI effect: MIDI FX slot of a Software Instrument track, **Audio Units > particledots >
   Tyche RVG**.

## Fixed names

Plugin code `Phld`, manufacturer `Pdot`, bundle id `com.particledots.particlehold`, AU type MIDI effect (`aumi`),
target `particlehold`, engine library `particlehold_engine`. Parameter ids, in order: `mode`, `level`, `rectify`,
`slew`, `rate`, `range`, `clock`, `source`, `sourceCc`, `trigger`, `outChannel`, `signalOn`, `noiseOn`, `clockOn`,
`sendAs`; added in 0.3.0: `randomOn`, `randomClockOn`, `algorithm`, `randomSlider`, `sliderMoves`, `randomLock`, `randomCv`,
`randomCvFrom`, `randomCvCc`, `randomOffset`, `randomLevel`, `randomTempoFrom`, `randomBeat`, `randomTempo`; added in 0.4.0: `holdFollows`, `countLegato`, `slewDown`; added in 0.5.0: `preset` (its menu order is fixed too). Saved with
the project besides the parameters: `editorWidth` (the width of the left 780 units), `randomLoop`, `randomHeld`. The CC and note numbers above and the mapper's
Source menu order are fixed too. These never change, so saved projects keep finding the plugin and its settings; new
controls can only be added at the end.
