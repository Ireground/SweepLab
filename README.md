# SweepLab

A simple transition synth (VST3 instrument) for risers, downers, sweeps and wobbles. It's the small version of a PlugRack transition setup in one plugin:

- **Osc lane**: SuperOsc (supersaw / square, up to 16 voices, ±48 st pitch) → its own filter
- **Noise lane**: Noise (white / pink / brown, stereo width) → its own filter
- **Filters**: MultiFilter (Moog Ladder, Sallen-Key, State Variable, Acid, Scream; 6/12/24 dB; anti-aliased drive; Mix)
- **One LFO per module** (two targets each). Click a module to show its LFO.
- **4 macros + Master**: the macros follow the Master with Rise / Fall delays and a Start point, like PlugRack. Reverse fall and Fall together work the same way.
- **Auto-run**: the Master can sweep by itself from a MIDI note.

## Playing it
Put it on a MIDI track. Both the oscillator and the noise play only while notes are held (each has its own Attack and Release).

## Macros
- **Right-click any knob → Assign to Macro 1–4.** That knob then goes from **start** (hollow handle) to **end** (filled handle) as the macro goes from 0 to 100 %. Drag the handles in the macro's list. Pitch snaps to semitones, and Shift snaps to octaves.
- The coloured outer ring on a knob shows its macro range. The white dot shows where it is right now.
- An inner coloured band shows how far the module's LFO moves that knob.
- Right-click a macro name to rename it or to remove all its targets.
- **Follow**: the macro follows the Master. **Rise / Fall**: how long after the Master it starts going up / coming down (note values or ms). **Start**: it waits until the delayed Master passes this point, then goes the full way.

## Auto-run (next to the Master)
- **Off**: the Master knob or its automation does everything.
- **First note**: the first note after a silence starts the sweep. The notes play as usual.
- **Trigger note (C-1)**: MIDI note 0 starts the sweep and never makes sound.
- **Length**: how long 0 → 100 % takes (½ bar to 32 bars, follows the tempo).
- **Release**: when the notes (or the trigger note) are released, the Master drops back, sweeps down over the same length, or stays at 100 %.
- Turning the Master knob, or its automation, always takes over from a running sweep.

## Skins
**Theme** (top right) switches between Midnight, Silver, Graphite and Simple, with brightness, accent colour, background tint and tint strength for each skin. The choice is shared with the other Ireground plugins.

## Oversampling
Off / 2x / 4x / 8x, set separately for **Live** (while you work) and **Render** (when REAPER renders or freezes). Defaults are 2x and 8x.

Anti-aliasing:
- The oscillator is band-limited (PolyBLEP).
- Drive uses ADAA, with an ultrasonic pre-filter in front of it.
- The clean path has no hidden saturation.

Measured at 44.1 kHz with a 5 kHz tone at -3 dB and 24 dB of drive, 8x:
- About -74 dB on Moog, Sallen-Key, SVF and Scream; -68 dB on Acid.
- A 5 kHz driven saw: -84 dB.

## Presets
Factory: Init, Riser, Riser (auto-run 8 bars), Downer, Wobble build. **Save preset as…** opens a normal Save As window (`.sweeplab` files).

## Build
GitHub Actions builds the Windows VST3 on every push and publishes it as the `latest` release (for PluginUpdater).
