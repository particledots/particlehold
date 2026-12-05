# Euclidean Rhythm

An AU MIDI effect for Logic Pro made from the particledots Scripter script **Euclidean Rhythm Generator**
(`tools/script/euclidean_rhythm_generator.js`, kept here unchanged). Four voices, each a Euclidean rhythm with its
own steps, hits, rotation and rate (polymeter), with cumulative mutation that a note in or Reset Mutations undoes.

Status: **0.1.0, milestone 1**: the script's controls on Logic's generic panel (no panel of its own yet), and an
automatic check that the C++ does exactly what the script does.

## How it is checked (every push, GitHub Actions)

- **Equivalence test** (Linux, and again on the Mac with Apple's compiler): the real script runs in Node.js with a
  stand-in for Scripter, next to the C++ engine, through 81 scenarios (defaults at 120 BPM; random settings with
  stops, relocations, tempo changes, count-ins and tiny steps back; cycle loops), with the same random numbers. Every
  note must come at the same beat to the last bit, with the same pitch, velocity and note-off beat, and every voice
  must end on the same step with the same pattern. Also: all 34,848 shapes (steps 0-32, hits 0-32, rotation 0-31),
  and the control list against the script's `PluginParameters`.
- **Plugin-layer check** (no host): the plugin's MIDI is the engine's notes at the exact samples (odd block sizes,
  44.1 / 48 / 96 kHz, tempo changes, cycle loops); note in and Reset Mutations reset; nothing left sounding after
  stop, bypass or reset; saved state; a stuck-note fuzz.
- **macOS build**: universal AU + VST3 (Apple Silicon and Intel, macOS 11+), ad-hoc signed, auval as a MIDI effect
  (`aumi Eucr Pdot`), pluginval, and a package with the shared installer and INSTALL.txt.

## Layout

- `engine/`: the script line by line in C++ (beats in, notes out), and the control list. No JUCE.
- `plugin/`: the JUCE wrapper: beats to samples, note offs across blocks, stop / bypass / reset.
- `check/`: the plugin-layer check. `tools/script/`: the original script. `tools/install/`: the shared installer.

## Fixed identifiers (never change)

Bundle id `com.particledots.euclidean`, codes `Eucr` / `Pdot`, file `euclidean.component`, and the control ids
(`reset`, `v1_enabled` ... `v4_gate`). The name Logic shows ("Euclidean Rhythm") can change later.
