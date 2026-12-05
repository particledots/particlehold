# Changelog

## 0.1.0 (milestone 1, in progress)

- First build: repo layout and build workflow from Tyche RVG 0.2.0 (equivalence test, plugin-layer check, universal
  AU + VST3, ad-hoc signing, auval as a MIDI effect, pluginval, package with the shared installer and INSTALL.txt,
  private draft release).
- The engine: `euclidean_rhythm_generator.js` line by line in C++, in beats; built without fused multiply-add so the
  arithmetic is the script's.
- The controls: the script's 37, same names, order, ranges, defaults and menu, on Logic's generic panel.
- Like the script: a note in resets the mutations and incoming MIDI does not pass through; starting exactly on a step
  skips that step. Added for a plugin: Reset Mutations springs back to off by itself; stop, bypass and reset end
  every note at once.
