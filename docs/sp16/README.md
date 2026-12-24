# hdslave Mystik for SP-16

**0.4.3-sp16.1** · Hand drum, complex oscillator and six-mode sequencer

Unzip the download on your computer. On the USB stick you start DriftOS from, open the
`Plugins` folder (make it at the root of the stick if there is none) and drag `Mystik.clap` and
the `Mystik` folder into it. If the computer asks, replace the older copies of these two. This
guide and the licences are in `Mystik/docs/`; the older `PluginDocs/hdslave Mystik-docs/` can be
deleted. In DriftOS, load **hdslave Mystik** on a plug-in track and open its panel.
Use the host preset browser for the 15 factory sounds and your own saved patches.

## First groove

![The PLAY page with a strike, waveform and step strip](play.webp)

Tap any numbered pad to hear its step, even a rest. Sweep across the strip to play a run.
Tap the chrome smiley or press the big selector to repeat the selected step. The lime
eyes and grin brighten with each hit. The white line under a pad and the white dot on
the ring mark the selected step. The current pad lights up lime.
The ring starts at twelve o’clock and reads clockwise. Purple marks a hit, pink an accent,
cyan a slide, lime an accented slide and a dim segment a rest. Press the host's Play button to start the
sequence. **SEQ ON** in the top right arms the internal sequencer and **SEQ OFF** leaves
the drum under note control. This switch leaves the host transport alone.

Drag in the waveform to fold the sound on X and lengthen the decay on Y. The trace
in cyan shows the dry voice, scaled to make quiet hits visible. The purple grid is a fixed
backdrop. Touching the value strips above and below the graph leaves the sound unchanged.

The six encoders start on Timbre,
Decay, Resonance, Position, Echo and Volume. Tap Body, Scale or Rate to cycle choices,
or drag to choose in either direction. Tap the logo to return to PLAY.

## Write a pattern

![All 16 steps, four lanes and the current playhead](steps.webp)

Tap a number to audition and select that step. Turn the selector to move between steps and
press to audition. Touch any cell to select its column. Drag up or right to increase a value,
down or left to decrease it. The drag stays on its original cell even if your finger crosses
into the next one. The first four pixels of movement select the horizontal or vertical axis.
Lift your finger to change axes.

| Lane | Edit |
| --- | --- |
| Pitch | Drag through degrees of the chosen scale. The first encoder shows the full pitch including cents. |
| Trig | Tap through rest, hit, accent, slide and accented slide, or drag to choose. |
| Stroke | Tap or drag to choose Open, Slap, Bass, Mute, Ghost, Flam, Roll or Press. |
| Chance | Drag to set the step probability from 0 to 100 percent. |

The encoders follow the selected column with Pitch, Trig, Stroke, Chance, Gate and Swing.
DriftOS 0.0.6-alpha and newer restore the selected step's encoders after a track switch.
On older DriftOS builds, check the knob labels after switching tracks. If they show PLAY while
STEPS is open, tap another step, wait for its knob labels, then select the step you want.
Tapping a step also plays it.

STEPS always shows the stored pattern. A generator can play a different rhythm or pitch.

## Shape a sound

On the sound pages, tap a parameter and turn the selector for fine adjustment. The lime
edge marks the selection. Aqua marks the top row, violet the second and rose the third
where present. You can also drag a parameter or tap a choice. Each graph doubles as a
two-axis touch surface. Its top and bottom readouts show the current values.

| Page | Horizontal | Vertical | Display |
| --- | --- | --- | --- |
| SKIN | Position | Ring | The eight membrane modes at the strike position |
| OSC | FM Index | Timbre | One cycle after phase modulation and folding |
| GATE | Decay | Resonance | Low-pass gate response from 20 Hz to 20 kHz |
| FX | Echo | Space | Alternating echo taps with the selected delay time |
| MODE · Timing | Swing | Gate | Pattern or generator activity |
| MODE · Generate | Density | Mutate | Pattern or generator activity |

![Skin and modal weights](skin.webp)
![Folded oscillator](osc.webp)
![Gate response](gate.webp)
![Effects](fx.webp)

## Choose a sequencer

![Timing and mode selection](mode.webp)
![Generator controls](generate.webp)

Tap Pattern, Euclid, Turing, Automaton, Bounce or Rhythm. **TIMING** sets the clock,
pattern length, direction, swing, gate, scale, note mapping, rotation and seed.
**GENERATE** includes the mode-specific settings. Try Density in Euclid, Range in Turing,
Rule in Automaton, Curve in Bounce, or a timeline in Rhythm. Rhythm uses the timeline's
own length. Bounce shows the force of each hit from left to right. Density sets the hit
count from 2 to 16 and Curve controls the falloff. The lime line tracks the clock step.
**REGENERATE** picks a new seed. Saving the patch keeps the seed.
For automation, a rising edge on Regenerate picks a seed and a falling edge rearms it.

## Notes, transport and compatibility

- With the sequencer enabled, notes 36–51 play steps 1–16. Each 16-note bank up plays
  an octave higher. At the host's pitch zero, note 60 plays step 9 one octave up.
  A manual hit leaves the song position alone. A sequenced hit on the same frame wins.
- With the sequencer off, choose Notes on MODE · Timing. Pitch plays chromatically
  around key 60. Strokes assigns notes 36–43 to the eight strokes. Steps keeps the step mapping.
- A regular note release lets the tail ring. Choking one note cancels its remaining
  flam or roll hits, even after release. Other notes on the same key keep their scheduled
  hits. A wildcard choke silences the drum, echo and space.
- Mystik sends CLAP `NOTE_END` for completed notes, including choked notes. A release
  can outlast the key press while the drum rings, a roll repeats or a delayed echo is pending.
  With OPEN above 0 the gate never closes fully, so the last note's end comes with the next
  note, a choke or a panic. A host that refuses note ends for 64 calls in a row is no longer
  asked to run Mystik for them; they go with its next call. If 832 different notes wait for
  an end the host refused, later notes get none. DriftOS takes every end.
- The CLAP id is `com.hdslave.mystik`. The instrument keeps Mystik's 116 parameter ids,
  MYST v1 state and factory preset keys. User presets belong to the host under `Presets/Plugins/`.
- Built for ARMv7-A softfp, 44.1 kHz and 1–64 frame host calls. Supports sp16plugins
  0.2 with screen versions 2 and 1, plus 28 six-encoder pages. Physical SP-16 performance
  and touch response have yet to be tested.

See LICENSE.txt and THIRD_PARTY.md for the plug-in terms and component notices.
