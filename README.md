# hdslave Mystik

**Downloads** · [SP-16 0.4.2-sp16.1](https://github.com/hdslave/hdslave-Mystik-Synth/releases/download/sp16-v0.4.2-sp16.1/Mystik-0.4.2-sp16.1-SP-16.zip) · [MPC Sample 0.4.3](https://github.com/hdslave/hdslave-Mystik-Synth/releases/download/v0.4.3/hdslave-Mystik-MPC-Sample-v0.4.3.zip)

**Current release 0.4.2** with SP-16 build 0.4.2-sp16.1. Yard Conga Alt, Yard Goblet Alt and Yard Udu Alt add drier alternative hand drum sounds.

> **Work in progress.**

**A west-coast physical hand drum, Buchla-style vactrol low-pass gate, and 6-mode sequencer as a CLAP plug-in for the Akai MPC Sample and SP-16.**

<table>
  <tr>
    <th width="34%">MPC Sample</th>
    <th width="66%">macOS and Windows · CLAP</th>
  </tr>
  <tr>
    <td align="center"><a href="docs/mystik-pages.webp"><img src="docs/mpc-loop.webp" alt="Mystik playing the hand drum, with the current step circling the PLAY page"></a></td>
    <td align="center"><a href="mac-clap/assets/desktop-preview.webp"><img src="mac-clap/assets/desktop-loop.webp" alt="Mystik percussion voices and sequencer during playback"></a></td>
  </tr>
</table>

## SP-16 touchscreen edition

[**Mystik 0.4.1-sp16.17** · Install and play](docs/sp16/README.md)

[![SP-16 PLAY with gesture pad and live waveform](docs/sp16/play.webp)](docs/sp16/README.md)
[![SP-16 STEPS with four directly editable lanes](docs/sp16/steps.webp)](docs/sp16/README.md)

The SP-16 build shares the sound engine, 18 presets and parameter ids with the MPC edition.
It has seven 780 × 285 touch pages, playable steps, graph controls for two parameters at once,
and 28 six-encoder banks. The images show the plug-in canvas. The host supplies its own header
and encoder strip. Physical SP-16 performance is unverified.

## Annotated control guides

[MPC Sample](docs/control-guides/mpc/README.md)

[![Mystik on MPC Sample with callouts for its controls](docs/control-guides/mpc/overview.webp)](docs/control-guides/mpc/README.md)

> **Desktop CLAP version (macOS & Windows):** A separate desktop CLAP build with all MPC screens on one interactive panel lives in [**`mac-clap/`**](mac-clap/) (`cd mac-clap && ./install-macos.sh`).

Built for the Akai MPC Sample running [Melodee](https://github.com/keremimo/melodee-sample) / [hdslaveOS](https://github.com/hdslave/hdslaveOS) (64-bit ARM Linux, Cortex-A55). Mystik pairs an 8-mode physical membrane (nine bodies from tabla to iron bell) and a wavefolding complex oscillator — struck by eight hand strokes through a modelled 292 vactrol low-pass gate — with a six-mode sequencer, four lo-fi effects, and seven acid-rave custom pages under **hdslaveOS** (other hosts show the standard parameter list).

[![Mystik playing across its seven MPC pages](docs/mystik-pages.webp)](docs/pages.png)

- **The gate** is the 292-style low-pass gate of Parker and D'Angelo's model: the vactrol's LDR curve, a light that
  rises in about 12 ms and falls in about 250 ms (slower as it darkens), the circuit's own transfer function for VCA,
  Combo and Lowpass and everything between, its resonance. A strike lights it; brightness and loudness fall together,
  as a struck object's do.
- **The drum** is a membrane (eight modes as rotations, so bends and slides stay clean) of nine bodies (tabla, conga,
  frame drum, udu, slit log drum, handpan, singing bowl, iron bell, goblet) struck by a hand: a contact that is shorter
  and brighter the harder it lands, a noise burst whose crack has its own band (a slap pops), a palm that damps what
  still rings, eight strokes (open, slap, bass, mute, ghost, flam, roll, press), a pitch bend that falls as the head's
  swing does (a talking drum's), no two hits quite alike (Human), all mixed with a complex oscillator (phase
  modulation by a second sine, feedback from the gate, a wavefolder) that the gate's light can open further (Bloom).
- **The sequencer** can be off; on, it plays 16 steps (pitch as a scale degree, trig, stroke, chance) as Pattern,
  Euclid, Turing, Automaton, Bounce or Rhythm (15 traditional timelines from tresillo to teental), with slides,
  303-style accents that build on each other, swing, density, rotation, mutation, twelve scales (Pelog and Slendro
  microtonal), a seed and Regenerate. While it is on, pads 1-16 play its steps in every bank, so a pattern can be heard step by step.
- **The effects**: Drive, Crush, a ping-pong Echo synced to the tempo with Absorb in its loop, Space (a spring-like
  tank of dispersive allpasses).
- **Cost**: about 91,000 instructions a 128-frame block playing (1.9 % of one of the MPC's cores), 2,060 stopped;
  a page frame about 380,000 instructions in the PLAY benchmark, redrawing only what moved.

Version 0.4.3. Not yet run on the MPC itself: tested in Melodee's own CLAP host and screen tool (see Testing); the
pads' drum map and banks (0.4) have not been tried on the device either.

## Donate

If you'd like to support the work on these plug-ins, you can donate at [ko-fi.com/hdslave](https://ko-fi.com/hdslave).

## hdslave plug-in license

You may use these plug-ins to make, perform, record and sell music, including paid client work, without royalties or credit to hdslave. You may share complete, unchanged official releases for free with their notices intact. Selling the software, including it in a paid product or subscription, or distributing a modified version requires prior written permission from hdslave. Third-party components keep their own licenses. [Full plug-in license](LICENSE.txt).

## MPC Sample installation

Copy `Mystik.clap` (built as below, or from the card's staging) to the card as
`Melodee/Plugins/hdslave/hdslave Mystik.clap`, with this README and `LICENSE-OFL-departure-mono.txt`.
Load it on a plug-in track. The custom screen uses `melodee.screen/1` on Melodee 0.7 and hdslaveOS based on it. Open Edit on the plug-in track or select PANEL on Stage.

Copy `assets/picker.png` beside it as `hdslave Mystik.png`: hdslaveOS 1.1 shows it in the Plug-ins picker. Other hosts
ignore it.

## Playing it

Minus and Plus turn the pages; Shift shows what the controls do on the page in view. hdslaveOS and Melodee keep
Shift + Push for themselves (Back); from a host that sends it, it is Regenerate on PLAY and plays the picked step on SEQ.

| Page | Picture | Wheel | Push | K1 / K2 / K3 |
|---|---|---|---|---|
| PLAY | a chrome smiley whose green enamel follows the vactrol’s light, the ring of steps (accents, slides, the step playing), a phosphor scope, the gate's cutoff now | picks a trio for the pots: TONE, HIT, SKIN, WEIRD, GROOVE, SPACE | Sequencer on/off (Regenerate is a row of MODE) | the trio (TONE: Timbre, Decay, Resonance) |
| SEQ | 16 lanes: pitch, trig, stroke letter, chance; the step playing lit | picks a step | cycles its trig (Rest, Hit, Accent, Slide, Acc+Slide); with the Sequencer on, its pad plays it | its Pitch, Stroke, Chance |
| SKIN | the body's modes as struck at Position, the drum head | moves the cursor (Push to edit: the wheel then sets the value, Shift + wheel finely, Minus/Plus coarsely) | edit / done | the cursor's row and the next two |
| OSC | one cycle of the oscillator as folded, at the gate's present light | as SKIN | | |
| GATE | the gate's response now (20 Hz to 20 kHz) and the light's last 1.4 s | as SKIN | | |
| FX | the chain, the echo's taps | as SKIN | | |
| MODE | the mode at work: the Euclid ring, the Turing register, the automaton's last 16 generations, the bounces, the timeline's strokes | as SKIN (rows a mode does not use are dimmed) | | |

**The step keys and lights (0.4.3).** On SEQ the MPC's **MUTE** key turns the picked step between Rest and Hit, and
**ERASE** clears it (Rest, pitch 0, Open, chance 100 %). With the Sequencer on, the pads show the sequence: a hit
violet, an accent pink, a slide blue, a rest almost dark, the step playing lime. With it off they keep the host's own
lights. Both need a host with the screen SDK's `keys()` and `pads()` (hdslaveOS, Melodee 1.1). Not yet run on the MPC.

Pads and keys. Mystik names its pads for hdslaveOS (a drum map in the plug-in), so a plug-in track plays them as
Drums: **pads A01-A16 are keys 36-51 whatever the track's octave, key or scale**, the Keys page names them Step 1 to
Step 16, and Minus / Plus on Stage move the **bank** (B 52-67, C 68-83, D 84-99) instead of the octave. Where the
pads are steps (the Sequencer on, or Notes: Steps), every bank plays the same 16 steps an octave higher than the bank
below: a key is pad (key - 36) mod 16 of bank (key - 36) / 16 (rounded down), and the bank counts -2 to +3 (A to D are
0 to 3 octaves up; keys under 36 are banks -1 and -2, keys over 99 play as D). So the step pads never shift to other
steps, transpose by surprise or fall silent after a bank change. Where a key plays a pitch or a stroke (Notes: Pitch
and Strokes, with the Sequencer off), it plays exactly what it played before 0.4.
**Sequencer on: pads 1-16 play steps 1-16**, whether the song plays or not, in every bank, an octave up a bank (bank B's
pad 1 is step 1 an octave up). A pad plays its step once, as the sequence plays it: its pitch in the scale, its
stroke, its accent (a hit at velocity 100 or more accents too). It plays a step that rests, or that Chance or Density
would drop, too. It does not move the sequence: the step the sequence plays next is the one it would have played
anyway, and it takes the drum back. In Euclid, Turing, Automaton, Bounce and Rhythm a pad plays the step's own Pitch,
Trig and Stroke (so not Turing's pitches, the accents Euclid and Automaton add, or a timeline's strokes). Two pads at
once: the louder plays. A pad struck just as the sequence plays a step gives way to that step. While a pad is held,
Hold keeps the gate lit, until the pad is let go or the sequence's next step takes over. (What 0.4 replaced: with the
Sequencer on, keys outside 36-51 transposed the pattern while the song played, and played the drum as Notes says while
it was stopped; every key is a step pad now, and nothing transposes the pattern. Notes: Steps played step
(key - 36) mod 16 at the same pitch in every octave; it now plays a bank an octave up.) A key that struck the drum (with the Sequencer off) keeps
Hold lit while it is held, through Play, Stop or the Sequencer switched off, until it is let go or a step of the
sequence, SEQ's Shift + Push, or a newer key or pad takes the drum. Hold
follows the key or pad that struck the drum last: an older one still held, let go before or after, ends nothing (in
Pitch the newer of two keys let go glides back to the older, which then plays the drum). Shift + Push's step keeps
its gate for Gate's share of an eighth of a second, whether a key is held or not, and through a Stop, unless a step
of the sequence takes the drum first (an older step's gate end no longer ends it; the step drops the audition's flam
or roll hits still to come, as it drops a pad's). A key let go meanwhile does not slide back to another one held; nor
does one let go once a step has taken the drum, nor onto a drum gone quiet (it would strike it anew). A step that
plays takes the drum from every older strike, so no older gate end still to come cuts its Hold: an older ball's in a
loop shorter than Bounce's cycle (each time round drops a new ball), a step's whose gate runs past a loop's wrap, or
one a Rate change or a tempo change left running. A gate end always comes: when the queue of hits still to come is
full (a burst of rolls, or such a loop in Bounce), a hit gives way to it.
**Sequencer off: the pads play
notes**, as Notes says: **Pitch** (the key sets the pitch from C3, so bank B's pad 1, key 52, is 16 semitones over
pad 1; velocity 100 or more accents; overlapping keys slide and hold), **Strokes** (keys 36-43 play the eight strokes
at Tune, each 8 keys up an octave: two drums, high and low, like a pair of bongos), **Steps** (pads 1-16 play steps
1-16, an octave up a bank, as the step pads do with the Sequencer on).
Pitch bend is +-2 semitones, the mod wheel folds.
Melodee's All Sound Off (CC 120 at 0) silences the drum and the tails, All Notes Off (CC 123 at 0) lets held notes go,
Reset All Controllers (CC 121) puts the bend and the mod wheel back at rest, a choke stops the drum.

## Parameters

Ids are fixed forever (a project keeps values by id); see `docs/design.md` for the table of ids.

**Skin**

| Name | Range | What it does |
|---|---|---|
| Tune | C-1 to C5 (default A2) | the drum's pitch; the sequencer's scale counts from it |
| Source | 0-100 % | the oscillator (0) to the membrane (100) |
| Body | Tabla, Conga, Frame, Udu, Slit, Handpan, Bowl, Bell, Goblet | the membrane's modes: ratios, how the strike's place weighs them, their decays (Conga and Goblet have their shell's air under the head: a palm at the centre booms) |
| Ring | 30 ms - 4 s | the membrane's fundamental falls 60 dB in this (higher modes sooner, by the body) |
| Position | centre to edge | where the hand lands: the centre rings the round modes, the edge the rest |
| Snap | 0-100 % | the hand's noise: through the skin and straight into the gate (a slap's crack) |
| Bend | -100 to +100 % | the hit raises the pitch, which falls back (negative: rises after, an udu's bloop); harder hits more |
| Drift | 0-100 % | a slow random wander of the pitch (up to 0.6 semitone) |
| Human | 0-100 % | no two hits alike: at 100 % each hit's force +-8 %, place +-0.08, contact +-20 %, bend +-25 % and each mode's tuning +-0.4 % (the same for the same hit) |

**Osc**

| Name | Range | What it does |
|---|---|---|
| FM Index | 0-100 % | phase modulation of the principal by the modulator (up to 8 radians) |
| FM Ratio | 1/2 ... 7, and 1.414, 1.594, 2.136, 2.296, 2.653, 2.918, 3.156 | the modulator's frequency; the last six are a membrane's own ratios (wooden, drum-like) |
| Feedback | 0-100 % | the gate's output back into the oscillator's phase: grit, then chaos |
| Timbre | 0-100 % | the wavefolder (a sine fold, up to 12 times) on oscillator and membrane alike |
| Symmetry | -100 to +100 % | the fold's bias: even harmonics |
| Bloom | 0-100 % | the gate's light opens the fold and the FM further: a strike brightens as it opens |

**Gate**

| Name | Range | What it does |
|---|---|---|
| Gate Mode | VCA ... Combo ... Lowpass | the 292's modes, morphed: VCA (loudness, little filtering), Combo (both, the classic), Lowpass (a resonant 2-pole) |
| Resonance | 0-100 % | the Lowpass mode's feedback (and its capacitor brought in): a bump at 0, ringing like a pinged filter near 100 |
| Strike | 0.5 - 30 ms | how long the LED is lit by a hit: longer opens the gate further and longer |
| Decay | 25 ms - 2.5 s | the vactrol's fall (the VTL5C3's 250 ms at 50 %) |
| Open | 0-100 % | a light that stays on: the gate never quite closes (a drone at 100 %) |
| Hold | 0-100 % | while a step's gate (or a key) is held the LED stays lit this much: sustained, 303-like notes |
| Memory | 0-100 % | a vactrol's light history: played often, it falls slower (up to 6 times) |
| Accent | 0-100 % | how much harder an accent strikes; consecutive accents build on a capacitor (300 ms) |
| Glide | 5 - 500 ms | a slide's time |

**FX**: Drive (soft clip, up to 18 dB), Crush (sample rate to 1.5 kHz and bits to 3, together), Echo (the wet level),
Echo Time (1/32 to 1/2, dotted and triplets, at the song's tempo), Repeats (to 105 %: it can run away, held by a soft
clip; a 20 Hz high-pass in the loop keeps DC from building up), Absorb (14 kHz to 600 Hz in the loop), Space (the
tank's level), Space Decay, Volume.

**Echoes with the song stopped, and Ring prints (0.4.3).** hdslaveOS puts a silent instrument to sleep after half a
second, so an Echo Time with a longer gap used to lose its repeats once the song stopped: they stood still in the echo
until the next note. Mystik now asks to be run on while a repeat that can be heard (over -100 dB) is still to come, and
sleeps after the last one. Repeats that go round with Volume or Echo down, unheard, don't keep it awake; what was still
ringing when it fell asleep (they, Space, Crush's last sample, the drum itself) is gone when it wakes, not late. Mystik sees that it slept from
the host's clock (CLAP's `steady_time`, which hdslaveOS runs on meanwhile since 0.9.1); under a host that tells none, they
still come late. It also tells the host how long Echo and Space can ring (`clap.tail`: none with both off, endless from
about 96 % Repeats, otherwise an upper bound), so a Ring print waits for the next repeat instead of ending in the gap
before it; the print still renders ten seconds of ringing at the most. Not yet run on the MPC.

**Sequencer**

| Name | What it does |
|---|---|
| Sequencer | Off / On. On, pads 1-16 play its steps; off, they play notes (see Playing it) |
| Seq Mode | Pattern, Euclid, Turing, Automaton, Bounce, Rhythm (below) |
| Rate | 1/2 to 1/64, triplets: a step on each from the song's top, so the same place always plays the same step (a host's pre-roll before the top plays the steps leading into step 1, each with its gate) |
| Length | 1-16 steps (Rhythm uses its timeline's) |
| Direction | Forward, Backward, Ping-Pong, Brownian (a random walk, mostly forward), Random |
| Swing | 50-75 %: every second step late, as an MPC's swing |
| Gate | how long a step's gate is held (Hold uses it); a slide after holds it through (if that step then does not play, the gate ends at its time). Bounce has one gate for the whole ball, to 95 % of its cycle |
| Scale | Chromatic, Major, Minor, Dorian, Phrygian, Hijaz, Bhairav, Pent Minor, Pent Major, Hirajoshi, Pelog, Slendro |
| Density | Pattern: under 50 % drops hits, over fills rests with ghost notes; Euclid: the pulses; Turing: how many register values play; Automaton: the first generation's cells; Bounce: the bounces |
| Rotate | where the cycle starts |
| Mutate | Pattern: some steps move a degree or two each pass; Euclid: hits flip; Turing: the chance the bit going round flips (0 locks the loop); Automaton: cells flip; Bounce: timing jitter; Rhythm: ghost notes in the rests |
| Range | Turing's pitch spread (0.25-3 octaves) |
| Accents | Euclid's accent ring, Turing's accents, the automaton's births, a timeline's bass strokes |
| Rule | the automaton's rule, 0-255 (90 draws Sierpinski's triangle, 30 is chaos, 110 complex) |
| Rhythm | Tresillo, Cinquillo, Son Clave, Rumba Clave, Bossa, Bell 12/8, Tumbao, Maqsum, Baladi, Saidi, Malfuf, Teental, Keherwa, Dadra, Rupak |
| Curve | Bounce: each bounce this much shorter (x0.50-0.92) |
| Seed | all the randomness (a hash of the step's place, the seed and a salt) |
| Regenerate | a new Seed (told to the host) |
| Notes | Pitch, Strokes, Steps: what the pads and keys play with the sequencer off (see Playing it) |

Per step: **Pitch** (a degree of Scale, -21 to 21), **Trig** (Rest, Hit, Accent, Slide, Acc+Slide: a slide glides
into the step without a new strike), **Stroke** (Open, Slap, Bass, Mute, Ghost, Flam, Roll, Press), **Chance**.

The song's place a little off its line, either way, by up to a 64th note, is followed as it is: hdslaveOS works
the place out from its ticks, so a swung tick, a tick on a block's edge or MTC's trim puts it up to 0.0021 of a
quarter off from block to block, and a plug-in two tracks play is run twice a block (its next block's first call told
a block back). A step back holds the steps already played until the song is past them again (a Rate change meanwhile
counts on from where the steps got to, so none plays again). Up to 0.3.5 a step back
of more than the call's own frames counted as a jump: with the calls in parts, at slow tempos or run twice a block, a
step could play twice or be lost (at 40 BPM with the place up to 0.002 of a quarter off, 22 of 96 sixteenths played
twice, 3 were lost). A move of more than a 64th note is a jump, as before (exactly a 64th, as hdslaveOS has it, is
not), and so is one on past two clocks (Swing 75 at 1/64): the step the song landed on plays, not the two passed on one
frame.

The modes:

- **Pattern**: the 16 steps as written, by Direction.
- **Euclid**: Density x Length pulses spread as evenly as can be (the Bjorklund rhythms Toussaint found in timelines
  the world over), each pulse playing its step; an accent ring among them.
- **Turing**: a shift register of Length bits; the bit going round flips by Mutate, and its bits make the pitch, the
  gate, accents and slides. Locked it loops; open it wanders.
- **Automaton**: an elementary cellular automaton on a ring of Length cells, a generation each pass, live cells
  playing their steps. The MODE page draws its history.
- **Bounce**: a ball dropped each cycle: its bounces quicken and soften, each playing the next step. Another Seq Mode,
  by the knob or with a patch loaded, ends the ball there.
- **Rhythm**: a traditional timeline and its strokes (a doumbek's dum and tek, a tabla's dha and na, a conga's heel,
  toe, slap and open), its pitches from the steps.

## Presets

Mystik (a conga line in Hijaz), West Bongo (the oscillator alone, pinged), Tabla Teental, Conga Tumbao, Udu Bloom,
Acid Gate (a 303-ish line through the Lowpass mode), Turing Acid, Singing Bowl, Slit Euclid (Slendro), Handpan Drift,
Maqsum Night, Feedback Witch, Bouncing Ball, Gankogui Bell (the standard bell pattern): the presets of 0.1, ported to
the 0.2 engine with their values exactly as they were and Human at 0 (0.1 had no variation from hit to hit). And
Goblet Maqsum (0.2): the maqsum on the Goblet body, the doumbek's own.

### Alternate hand drums

Choose an Alt preset for the drier sound. Return to **Conga Tumbao**, **Goblet Maqsum** or **Udu Bloom** for the original voicing.

**Yard Conga Alt**, **Yard Goblet Alt** and **Yard Udu Alt** are dry versions of the Tumbao, Goblet Maqsum and Udu Bloom
patterns. Switch Sequencer off to play individual strokes. Try the open conga and doumbek on key 36, then
the rising udu bass on key 38. All three use the membrane with less oscillator, no echo and no tank.
Tune, Ring, Bend and the gate follow the pitches and decay times measured in acoustic one-shots.
The patches synthesize every hit and need no sample files.

## Sources, and what is inferred

- The gate: Julian Parker and Stefano D'Angelo, "A Digital Model of the Buchla Lowpass-Gate", DAFx-13 (Maynooth,
  2013): the LDR mapping `Rf = A / If^1.4 + B` (A = 3.464, B = 1136.212 ohm, If to 40 mA), the light's 12 ms rise and
  250 ms fall, faster when bright, the transfer function `1 / (a1 + a2 s + a3 s^2)` and its coefficients, the component
  values of the three modes, the resonance limit `amax`, the DC gain. Realised here as a trapezoidal state-variable
  filter (each real pole prewarped, so the response holds to the analog one; the tests check it to 0.35 dB).
- Membranes: the ideal circular membrane's Bessel-zero ratios (1, 1.594, 2.136, 2.296, 2.653, 2.918, 3.156, 3.501);
  the tabla's near-harmonic modes from a loaded membrane (Raman); a free bar's ratios for the slit drum (1, 2.756,
  5.404, 8.933, 13.34).
- Euclidean rhythms: Godfried Toussaint, "The Euclidean Algorithm Generates Traditional Musical Rhythms" (2005):
  tresillo E(3,8), cinquillo E(5,8), the standard bell E(7,12).
- Inferred (chosen by ear and measurement, not from a source): how far a strike lights the vactrol (0.4 of full at
  full force), the "faster when bright" curve (`0.4 + 0.6 (1 - x)^2` of the fall), Memory's history (0.5 s, up to x6),
  the accent capacitor (half of what it lacks, 300 ms), Hold's level, the velocity level into the gate, the body tables
  past the first ratios (amplitudes, decays, the udu, handpan, bowl and bell modes, the conga's and goblet's air modes
  at 0.47 and 0.42), the strokes' shapes (contact lengths, the crack's bands from 450 Hz for a bass to 2.8 kHz for a
  slap, how much each damps the head and its fundamental), the bend falling at twice the fundamental's rate, Human's
  ranges, Resonance bringing in the Lowpass mode's capacitor in the other modes, the timelines' strokes on one drum.

## Building and testing

### SP-16

Use the [sp16plugins](https://github.com/hdslave/sp16plugins) unit toolchain with GCC 11,
its sysroot and QEMU. From the repository root inside the toolchain container, run
`make -j2 sp16-test` to build and exercise `build/Mystik-sp16.clap`. The tests render the
touchscreen pages and a stereo WAV in `build/sp16/`. The first 15 preset hashes and the remaining 37 non-preset hashes in
`tests/fingerprint-sp16.txt` come from the original 0.4.1 source compiled for the same
Cortex-A9 target. Three additional hashes cover the Yard presets. The existing MPC hashes are specific to the A55 toolchain.

Run `make sp16-parity BASELINE=/path/to/previous.clap` to compare the previous unit binary
with the new one. It exchanges saved states in both directions, plays changing parameters
across 64-frame and shorter blocks, and compares the pixels and dirty rectangles of 240 renders.
The second pass compares 532,480 stereo frames with block lengths from 1 to 64,
sample rates of 32, 44.1 and 48 kHz and all four ARM rounding modes.
The rounding-mode results come from QEMU with the toolchain's glibc 2.13 sysroot. Its `rintf`
rounds to nearest in every mode, as the ARM `roundIntegral` shortcut does. That is why
`sp16-math` passes in all four modes. A unit's own `libm` may follow the FPSCR mode instead, so
results in the three non-default modes are not proven for the unit. DriftOS always runs
round-to-nearest.
For comparisons across an intentional redesign such as sp16.7 to sp16.8, use
`make sp16-audio-parity BASELINE=/path/to/previous.clap`. It reports how many
images changed and still checks audio, presets, host redraw requests and dirty bounds.

#### SP-16 performance and compatibility

Version 0.4.1-sp16.17 fixes several edge cases and reduces Cortex-A9 DSP and UI paint cost
without changing any audio fingerprint or panel pixel.

- Packs the scope ring write cursor and valid-frame count into a single release/acquire
  atomic (`scopeState`) cleared by `hiddenPanel()` and `clearDisplay()`, eliminating a
  ring-buffer race across `reset()` and `on_open`.
- Requests a host parameter flush when an inactive `stateLoad()` or preset load cancels an
  open panel drag (`CLAP_EVENT_PARAM_GESTURE_END`).
- Resets `Voice::skippedTicks`, MIDI pitch bend and mod wheel on `pluginActivate()`, and
  syncs `shownBits` in `clearDisplay()`.
- Clears `audio_outputs[0].constant_mask`, masks `& 0x7f` on frame-0 MIDI CC 120/123
  checks, clamps `CLAP_EVENT_NOTE_ON` velocity NaN-safely, null-checks `preferred_size`,
  cancels any open drag on `on_open` re-entry or allocation failure, and avoids marking
  `dirty` on ignored idle touch moves.
- Replaces the `std::ceil` libm call in `Engine::render()`, outlines the cold
  `sinTurnsNearest` fallback, checks membrane energy with NEON in `Voice::control()`,
  caches stroke-only `burstCoef` and crack SVF coefficients, latches unchanged `foldDc`
  and `exp2Fast(semis)`, precomputes `1 / (2 pi fs)` and defers `gateResponse` pole
  `sqrt`s to complex poles, simplifies `Effects::tank()` HPF to scalar with NEON
  `vmla_n_f32`, gates `driveMakeup`/`retime()` in `Effects::set()`, replaces `memcpy` in
  stereo `Effects::process()` with a NEON/scalar copy, and skips unchanged lane rows on
  partial `Steps` repaints while caching the 266 Gate log frequencies.

Measured on the 26-workload Cortex-A9 QEMU fixture at 44.1 kHz (64-frame blocks; baseline
`0.4.1-sp16.15` SHA-256 `25b1e4db74f9554731337f9ff873d35f67b325cc5d823169f849a24ae110e6bb`,
`0.4.1-sp16.17` SHA-256 `1fba127782a31ad4272cb73959163f84b39ed867a930aef8ba60d1e1f4b719a7`):
all 26 stereo hashes match bit-for-bit. Typical mean fell from 63,442.0 to 60,689.7
instructions (peak 98,658 to 96,450), Acid mean from 60,501.0 to 56,783.4, 16 Rolls peak
from 161,557 to 158,627, split-1 mean from 116,721.3 to 106,758.3, volume-1 mean from
125,011.1 to 113,128.1, and the 1,104-block follow-up (`passage`) peak from 93,951 to
91,113 (idle 478 to 481). On the `dense` callback (block 128, peak 92,260 to 90,029),
the 32 KiB L1 model counted 299 distinct data lines (down from 301), 100 L1 instruction
misses (down from 102), and 137 / 132 L1 data misses on the short / long stacks (up from
121 / 122). Physical SP-16 timing and listening remain unverified.

Version 0.4.1-sp16.15 fixes three more cases found in review. None changes the
fingerprints.
- With Crush off, its held sample is let go at the exact sample the sound falls silent. Up to
  sp16.14 that happened only at the start of a whole silent host block, so after a tail that
  ended inside a 64-frame block, Crush turned on at the next block replayed an old sample that
  1-frame blocks did not. While the drum still sounds, Crush keeps the sample, as the original
  does.
- The Mode tab repaints the Turing bars whenever the register changes. At Length 1 with
  Mutate above 0 it could change with no strike and no step move, and the bars went stale.
- A key held by raw MIDI survives when the CLAP notes on another key are rebound, so
  releasing them slides back to it. A host that refuses note ends for 64 calls in a row no
  longer keeps Mystik awake (DriftOS sends only CLAP notes and takes every end).

Version 0.4.1-sp16.14 fixes four rare cases found in review. None changes the sound in
round-to-nearest, which DriftOS always uses.
- The strike damping and the voice's time constants are no longer reused after the host
  changes the FPSCR rounding mode. The strike duration already followed this rule.
- Opening the panel at an invalid size during a drag now ends the host's gesture at once.
- A failed allocation on re-open now hides the panel instead of leaving it marked visible.
- The scope ignores non-finite samples instead of converting them to screen heights.

Version 0.4.1-sp16.13 smooths both edges of the grin and tapers its shadow
at the corners. The original tilt, eyes and silver reflections stay in place.

Version 0.4.1-sp16.12 restores the original eye and grin curves from
`tools/rave_art.py`, including the lime fill and shadow. The silver highlights
wrap around the top and sides of the ball, leaving the centre clear.

Version 0.4.1-sp16.11 gives the PLAY smiley a 108-pixel silver ball with
a soft reflection underneath. The lime oval eyes and rounded grin still
brighten with the gate. The step lights and touch areas stay in place.

Version 0.4.1-sp16.10 replaces the small shared smiley on PLAY with a 96-pixel
chrome face. The eyes and grin brighten with the gate. A smooth ring shows all
sixteen steps. The controls, touch areas and presets are unchanged.

The editable artwork lives in `tools/sp16-smiley.cpp`. It samples each face pixel
256 times and writes the face and one quadrant of the ring to `src/sp16/smiley.h`.
The plug-in uses the embedded pixels and colors the lights during playback.
To regenerate the header from the repository root, run

```sh
mkdir -p build
c++ -std=c++17 -O2 tools/sp16-smiley.cpp -o build/smiley
build/smiley > src/sp16/smiley.h
```

Version 0.4.1-sp16.9 gives the control rows matching aqua, violet and rose
accents. A softer grid brings the waveform forward, and brighter stroke names
make rests easier to read. The layout, gestures, sound and presets stay the same.

Version 0.4.1-sp16.8 adds an illuminated step ring, a cyan waveform over a wireframe
landscape, rotary indicators and stroke icons. The Bounce chart follows the engine’s
hit count and force. New artwork is shared between instances. Animations reuse the
previous frame and leave static controls alone. Graph labels no longer move the
sound, and diagonal drags keep their initial axis. Audition and Regenerate expire
independently, and deactivation clears both. Restarting one CLAP address repeatedly
keeps a single held-key entry so another pitch can still play.

Version 0.4.1-sp16.7 keeps the last note alive when Pitch slides back to a key
whose own completion was already sent. This prevents DriftOS from retiring the
track in a silent gap before an echo. The sound, controls and saved patches are
unchanged. Completion records take eight bytes each, down from twelve. The plug-in
stops checking queued hits once every outstanding address is accounted for. It can
send a batch of finished notes without rebuilding the index on every refused block.

Version 0.4.1-sp16.6 reports `CLAP_EVENT_NOTE_END` on the SP-16 and in its Linux preview.
Each address includes port 0, channel, key and the original note ID. The audio thread
waits for the last hit, slide or release and checks for a pending delay before the
last end. It sends completions at the last frame of the block, after the parameter
reports. Replaying an address supersedes an undelivered end at that address.
Storage is fixed at 832 distinct outstanding addresses per instance. A full output
queue is retried on the next process call. Sustained refusal beyond that storage
limit can lose further notifications. Reset and activation clear the records.

The ARM build skips stateless variation calculations with Human at zero and uses
VFP rounding for the normal oscillator and folder paths. Non-default rounding
modes keep the scalar sine path. The normal 64-frame idle block uses NEON clears.

Version 0.4.1-sp16.5 keeps the pitch stack in order through overlapping note IDs
and supports every MIDI pitch. A host reset now restarts Human and Drift and clears
the waveform before the next block. A reset after auditioning a pad therefore plays
the same first hit as a fresh instance. A new press during a preset change waits
for that preset. Re-enabling Crush after silence no longer plays an old sample,
even with a delayed echo pending. The panel layout and saved controls are unchanged.

On the unit build, Volume automation reuses the Crush and Absorb coefficients
when their inputs, rate and rounding allow. The voice selects a scalar or NEON
loop once per span. Space processes the left and right allpasses together.
Simultaneous scheduled hits run in order before the queue is compacted once.

Version 0.4.1-sp16.4 uses ARMv7 NEON for membrane tuning, resonance and output
filtering when the floating-point settings match. It reuses the strike duration at
a fixed rate and setting, removes pending rolls in one pass and skips position
conversion while stopped. A targeted choke now releases the last Hold owner even
after overlapping hits and pitch slides. The PLAY waveform clears after sustained
notes are cut. Loading a preset takes precedence over an older Regenerate event.
The sound controls, panel layout, plug-in ID, preset keys and state format are unchanged.

Version 0.4.1-sp16.3 tracks chokes by note ID, channel and key through releases,
flams and rolls. It preserves the first step across split blocks and orders MIDI panic
messages with notes on the same frame. It also keeps touchscreen edits in sync with
host values, clears the old waveform after hidden playback and keeps negative octaves
on sharp notes. The regression tests in `tests/sp16-events.cpp` run with `make sp16-test`.

Version 0.4.1-sp16.2 reuses damping coefficients across matching strikes and time constants
across unrelated knob movements. It reduces math library calls in the oscillator, gate,
echo and spring. The preset keys, controls, display layout and state format are unchanged.

The Cortex-A9 QEMU fixture in `tests/sp16-bench.cpp` counts guest instructions inside
`process` at 44.1 kHz, 64 frames per call. The typical groove averaged 200,039.5 instructions
in sp16.1, 103,527.2 in sp16.2, 103,508.7 in sp16.3 and 68,333.4 in sp16.4. The peak
across 64 groups of three strikes was 395,871, 155,627, 155,486 and 102,408 respectively.
Stereo hashes matched in all 18 workloads, including event spacings
of 1, 2, 3, 4, 7 and 15 frames. These measurements exclude drawing and host processing.
They do not establish timing or audio quality on physical hardware.

The dense test plays eight pads together and repeats them 12 samples later. Mystik is
monophonic. The table covers callback 128 after warming the modeled L1 caches on calls
48–127. Each cache has 32 KiB, four ways and 32-byte lines. The two stack layouts
change the addresses used by the guest.

| Build and guest stack | Instructions | L1 data misses | L1 instruction misses | Distinct data lines |
| --- | ---: | ---: | ---: | ---: |
| sp16.1 short | 335,756 | 153 | 367 | 337 |
| sp16.2 short | 143,727 | 125 | 285 | 302 |
| sp16.3 short | 143,129 | 129 | 396 | 312 |
| sp16.4 short | 99,883 | 122 | 117 | 302 |
| sp16.1 long | 335,756 | 160 | 367 | 337 |
| sp16.2 long | 143,727 | 125 | 285 | 302 |
| sp16.3 long | 143,129 | 129 | 396 | 312 |
| sp16.4 long | 99,883 | 122 | 117 | 302 |

Compared with sp16.3, sp16.4 used 34.0% fewer instructions on the typical groove and
30.2% fewer at the dense peak. The cache model counted seven fewer data misses and
279 fewer instruction misses in the dense callback on both layouts.
Real-time headroom on the SP-16 still needs a physical hardware test.

The expanded fixture adds Volume changes every one, two and seven frames and
16 simultaneous Roll notes in Strokes mode. Rebuilding the fixture changes
code and stack addresses, so the following comparison reruns both binaries
with the same expanded fixture. The original 18-workload figures above use
the previous fixture.

| Expanded test at 44.1 kHz | sp16.4 | sp16.5 |
| --- | ---: | ---: |
| Typical mean instructions | 68,334.4 | 65,311.2 |
| Volume every frame, peak | 730,356 | 136,798 |
| 16 Rolls, peak | 174,651 | 172,370 |
| Three-strike follow-up peak | 102,409 | 99,258 |
| Dense peak, both stacks | 99,884 | 96,061 |
| Dense L1 data misses, both stacks | 121 | 119 |
| Dense L1 instruction misses, both stacks | 117 | 70 |
| Dense distinct lines, both stacks | 301 | 299 |

Both the average and peak instruction count fell in each of 22 workloads.
All stereo hashes matched. QEMU and the L1 model do not measure real device
latency or CPU headroom.

The sp16.6 fixture adds 256 overlapping note IDs, anonymous retriggers, 16 rolls
followed by a choke, and cycling through all eight strokes. The same fixture
measured both binaries at 44.1 kHz. All 26 stereo hashes matched. Each workload
had a lower mean and peak instruction count. The callback ending all 256 notes
together rose from 30,173 to 39,802 instructions, the only increase in 4,729 calls.
The additional reporting code also increased modeled L1 misses.

The sp16.7 build uses fewer guest instructions on all 4,729 calls in the
same fixture. All 26 stereo hashes still match. The 64 follow-up strikes in the
passage have a 95th percentile of 89,969 instructions, down from 90,175.
The 256-note panic takes 14.5% fewer instructions with the accepting callback.
With DriftOS's output queue copying all 256 events, a separate ARM replay
measured 53,372 instructions in sp16.6 and 47,602 in sp16.7.

The sp16.8 build matched all 26 stereo hashes. Of 4,729 process calls, 4,675 took
fewer guest instructions and 35 took more, with the largest increase at 27.
The same 256-note panic with DriftOS copying the events took 47,596 instructions.
The new PLAY graphics take more work to initialize. The first frame rose from
1.46 to 6.39 million guest instructions. Across eight subsequent playback updates
at 1,920 audio frames per update, the mean fell from 2.65 to 1.67 million.
These UI counts include drawing and comparing retained pixels on the main thread.

| 26-workload fixture | sp16.5 | sp16.6 | sp16.7 | sp16.8 | sp16.9 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Typical mean instructions | 65,311 | 63,838 | 63,807 | 63,803 | 63,421 |
| Idle | 630 | 501 | 471 | 464 | 472 |
| 16 Rolls, peak | 172,370 | 163,904 | 161,871 | 161,847 | 161,404 |
| Three-strike follow-up peak | 99,258 | 94,529 | 94,278 | 94,231 | 93,847 |
| 256-note panic, block 144 | 30,173 | 39,802 | 34,032 | 34,026 | 33,794 |
| Dense peak, both stacks | 96,061 | 93,601 | 92,662 | 92,580 | 92,172 |
| Dense L1 data misses, short / long stack | 121 / 118 | 131 / 127 | 131 / 131 | 125 / 125 | 127 / 128 |
| Dense L1 instruction misses, both stacks | 67 | 111 | 102 | 99 | 106 |
| Dense distinct data lines, both stacks | 303 | 313 | 306 | 309 | 306 |

The dense block is the first note burst following 80 warm-up calls. The smaller
records reduce the working set, but data misses still depend on cache conflicts.
In sp16.7 the long stack incurs four more data misses than sp16.6. In a separate stress
case with one refused end and 254 held notes, 63 callbacks took up to 743 extra
instructions. Once the host refused a fully retired list, a retry took 940
instructions, down from 11,417. These are QEMU counts and modeled cache misses.
Physical SP-16 timing and listening remain unverified.

In sp16.9 only the panel drawing code and version label changed. The dense
callback used 408 fewer guest instructions and touched three fewer data lines
than sp16.8. The model counted two or three more data misses and seven more
instruction misses, depending on the stack. Idle calls took eight extra
instructions. The first PLAY frame fell from 6.39 to 6.29 million guest
instructions. The next eight playback updates still averaged 1.67 million.

In sp16.10 the first PLAY frame fell from 6.29 to 5.33 million guest
instructions. Eight playback updates averaged 1.57 million, down 5.8% from
sp16.9. The embedded artwork added 16 KiB to the ARM binary.

All 4,729 measured audio calls and 1,829 calls with DriftOS copying the
events took the same guest instructions as sp16.9. The three-strike follow-up
peak stayed at 93,847 and the dense peak at 92,172 on both stack layouts.
The dense callback touched 308 data lines, up from 306. Modeled L1 data misses
fell from 127 and 128 to 123, and instruction misses from 106 to 96. In the
separate burst test the short stack added one data miss.

In sp16.11 the larger silver face adds 4 KiB to the ARM binary. QEMU counted
5.05 million guest instructions for the first PLAY frame, down from 5.33 million.
Eight playback updates averaged 1.58 million, up 0.37%. The 4,729 audio calls
and 1,829 DriftOS event-copy calls matched sp16.10 in guest instructions.
On both stack layouts the dense callback touched 305 data lines, down from 308.
The model counted 128 L1 data misses, up from 123, and 93 instruction misses,
down from 96. These counts do not measure timing on the physical SP-16.

In sp16.12 eight playback updates averaged 1.55 million guest instructions,
down 2.13% from sp16.11. The ARM binary size, audio instruction counts and
modeled cache misses matched sp16.11 across the same tests. In sp16.13 the
average for eight playback updates rose 0.14% from sp16.12. The binary size,
audio instruction counts and modeled cache misses stayed the same.

Unit binary SHA-256 values

- sp16.1 `2cf69ab1c54ca9d177f1f3969ce6cb05d4dd61c35bb5eba35e78a0b46bb5eca2`
- sp16.2 `a61c207453dc3ce7c0e857dd86da02b2febbb8fd946b67834e19a15c60359a56`
- sp16.3 `442bfdf23e8eee1dcfdfd2760dbb59a491791cb36013b22c913249b27de78c4e`
- sp16.4 `573bcbe913fc0fb46e70f5130e6f9241ecc1f7d1e797f940eb187b280a694e82`
- sp16.5 `c1062378b1f585d8cd02feb0f8f06b7f6dfb66c01a968358fb3e5f3a39f50ef9`
- sp16.6 `129bba2bcbce4ffc22b8c783be6f5400b9ebea20a895aab81de939c9f94d5685`
- sp16.7 `ef6e0ec7abf92fd49cb65aac28f6cd707e94411d0599f67c7ce368663725c794`
- sp16.8 `14b6fdc25e7df7d731176e2e3b04ed3e2f12794078ca5dec025312c8d982e89c`
- sp16.9 `f97c1f5ac8fcdea2b0cafe6f65c058738a082a2bbb2f57277ef3f3f4ed3d6533`
- sp16.10 `4a7be28146c0599e6018610a6f480486acd99720ad33185b432c008cbaac8bf6`
- sp16.11 `46c1a9de1c581f4b69ec7ceb5b6f0d81dcbb14c7c5d8b0b3d554e3df8389e0d0`
- sp16.12 `312f9d266c477eae9a88d18d6aa001df307e295a65d75821059192d4d15e961a`
- sp16.13 `05bcc2bc71e8124e6c2d5d2495a53bd18866f50c0ba6c5be21185d90c6c6bdb7`
- sp16.14 `35a869ec38308a0ecf43bb173cc44329651946d4870a3338db7b90a946739feb`
- sp16.15 `25b1e4db74f9554731337f9ff873d35f67b325cc5d823169f849a24ae110e6bb`
- sp16.16 `1fba127782a31ad4272cb73959163f84b39ed867a930aef8ba60d1e1f4b719a7`

#### Packaging

With a sp16plugins checkout at `$KIT` and its unit checker built, run the following checks.
Run the first command in the toolchain container with the kit mounted, and the last two
on the desktop. The contents of the ZIP, `Mystik.clap` and the `Mystik` folder with the guide and
licences, are dragged into the stick's `Plugins` folder.

```sh
qemu-arm -cpu cortex-a9 -L /opt/sp16/sysroot "$KIT/build-unit/conformance/sp16plugins-check" --unit -j 2 --timeout 1800 build/Mystik-sp16.clap
tools/package-sp16.sh "$KIT" build/Mystik-sp16.clap build/Mystik-0.4.3-sp16.1-SP-16.zip
"$KIT/build/conformance/sp16plugins-check" --zip build/Mystik-0.4.3-sp16.1-SP-16.zip
```

For the Linux desktop host, `make sp16-preview` builds the same interface for the
build machine in `build/preview/Mystik.clap`. Keep this separate from the unit package.

### MPC Sample

Built and tested in Melodee's build image (Debian bookworm, g++ 12) in the Colima profile `melodee`:

    ./build.sh               # build/Mystik.clap, then the tests and the fingerprint
    ./build.sh sanitize      # the host tests against an AddressSanitizer + UBSan build
    tools/bench.sh           # instructions a block (callgrind): worst, acid, typical, stopped, a page frame
    ./build.sh fingerprint-update   # only after a change meant to change the sound

- `tests/host.cpp` (1,319,650 checks): the drum map in the binary (16 pads, keys 36-51, named Step 1-16), the description, every parameter's text both ways (a step's Pitch by its note's
  name too), state (a 0.1 state keeping Human at 0, a newer version refused), presets, the gate held
  to the 292's response at seven settings, the vactrol's timing, steps to the sample (swing too), every sequencer mode,
  stop and Play again, a loop the host tells a block late sounding as one told on time in Turing, Brownian and
  Automaton (and staying silent with the Sequencer off), the place off its line (up to 0.002 of a quarter either
  way, also in parts; swing 60's ticks; run twice a block; at 127 and 40 BPM: each step once, near its place) and
  moved back under and over a 64th note, a note and a step pad on Play's frame and on Stop's, a
  stop (or the Sequencer off) taking the sequence's queued roll
  and bounce hits while a key's flam completes, the echo at its set time after All Sound Off through the plug-in
  (a new time sent with the panic too), every repeat in its time through hdslaveOS's idle gate and the drum asleep
  after the last, or while a runaway is unheard, what stood still in that sleep (or in a track left out of the song) gone when it wakes, under a held key too, the reported tail (never shorter than Echo and Space measure, none with
  both off, endless at 105 % Repeats, the host told when it changes), a state loaded into a
  sounding instance settling at once, a press interrupted letting its bend fall back and a fresh hit once it has
  rung out, or after a choke, starting unbent, the same output in blocks of 1, 37, 128 and 4096 frames,
  keys and MIDI, Hold ending with the note (a flam's, roll's or bounce's later hits do not light it again; a key
  struck while stopped, or with the Sequencer off, and let go once the sequence runs; Stop and the Sequencer off
  leaving a held key's Hold; SEQ's Shift + Push taking the drum from a key, let go during its gate or held on past it, Play
  or not, two keys held and the newer let go sliding nowhere, and giving it to a key struck after; while the sequence
  plays, step 1's gate end and a Stop leaving it; two keys held through Play, the newer let go after Stop; a gate end
  held for a slide whose step Density then stops; a key let go onto a sleeping drum striking nothing; Hold following
  the key or pad that struck last, an older key held: through an audition and a step pad, in Strokes, two pads, a step
  taking the drum while playing; Pitch's glide back to the older key; a full queue of rolls not losing an audition's
  gate end; no older gate end cutting a step's Hold, the light read off a sine through the gate: Bounce at 1/2 in a
  one-bar loop, a 3-beat loop whose step 2's gate runs past the wrap, told on time and late, a Rate change in a
  step's gate; a pre-roll from beat -2, its step before the top lit for its gate; a pad, the page's audition and a key
  on the frame a late wrap is told, lit and pitched as told on time; a call of no frames telling the wrap, then Stop;
  a Roll audition on a step's frame, its later hits dropped), the step
  pads (each pad against Notes: Steps and against the sequence playing that step, their pitches stopped and playing,
  the sequence left as it was, Turing's register too, every bank's pads playing bank A's steps an octave up a bank
  and transposing nothing, D three octaves up and keys past it held there, Notes: Steps alike, Pitch's and Strokes'
  keys with the sequencer off as before 0.4, two pads on a frame, on/on/off, a pad on Play's frame, Hold while the sequence plays, a pad's roll
  giving way to the next step, CC 120/123 storms and chokes, block sizes), Regenerate (for desktop hosts, which may
  refuse an output event when their queue is full and flush an inactive plug-in: a refused release sent first in the
  next call, before that call's own presses (one release a press, in order; a later press's release never clearing
  it), a refused new Seed after the call's own events (a Seed the host sends there is answered with itself, not the
  older one), each with its flags, the release never pressing again; a press flushed while inactive doing
  nothing but reporting its release; an inactive flush with no output queue asking for no flush; a page value refused
  asking to be run again), the echo's loop shedding DC,
  extreme settings at 44.1, 48 and 96 kHz, and the page (its pictures in `build/`).
- `tests/fingerprint.cpp`: a hash of every output sample over 55 scenarios (each preset, each mode, keys, MIDI, rates,
  the transport, random settings, the step pads stopped and playing, the banks, block sizes). 0.4.0 moved 9 and added
  five (`banks-stopped`, `banks-playing`, `banks-pitch`, `banks-strokes`, `banks-steps`). The 9 are exactly the
  scenarios that play step pads or Notes: Steps with keys outside 36-51: `pads-stopped`, `pads-playing`, `blocks-*`
  (the Sequencer on: those keys transposed or played the drum before), `random-1`, `-3`, `-5` (Notes: Steps) and
  `random-6` (the Sequencer on). Every other scenario hashes as on 0.3.6, `banks-pitch` and `banks-strokes` too (run
  on the 0.3.6 build); with the keys outside 36-51 left out, the two builds hash the same in all 52. 0.3.6 moved six. `pads-stopped` and
  `pads-playing`: a pad let go there while an older pad or key is held (pad 4 at 1.96 s with pad 6 held, pad 9 at
  2.23 s with pad 6 held, a MIDI pad struck and let go on one frame with pad 14 held, pad 2 with key 35 held) now ends
  Hold there; what follows rings on from that and differs by at most 0.048. `blocks-128`, `-1`, `-37` and `-4096`, one
  scene: after its Rate change at 120,007 the step at 121,191 comes before the older step's gate end (due 122,519),
  which no longer cuts its Hold; the only older gate end a step drops in any scenario. 0.3.5 moved one,
  `knobs-moving`: a Rate change there stops the step a gate end was held for, and that gate now ends at the step's
  clock.
- In Melodee's own host: `clap_check` (loads and plays it as Melodee does) and `melodee --melodee-plugin-screen` (its
  pages in Melodee's screen, the K1-K3 bindings), with the hdslaveOS checkout mounted read-only.

Cost (callgrind, 128-frame blocks at 48 kHz; about 4.8 million cycles a block on the MPC's 1.8 GHz A55): worst
97,500, acid 88,700, typical 91,300, stopped 2,060 instructions a block; a PLAY frame while it plays about 380,000.
The voice runs at twice the rate (a 47-tap half-band filter brings it down, its 12 symmetric pairs as three NEON
multiply-adds), the membrane is two four-lane vectors, the spring's two sides one two-lane vector,
the slow parts (pitch, the membrane's angles, the vactrol's time constants, the gate's coefficients) are worked out
every 8 inner samples and only when they moved, and a silent drum and silent effects cost nothing.

## Licence

The page's font is Departure Mono (SIL Open Font License, `licenses/OFL-departure-mono.txt`);
the CLAP headers are MIT (`third_party/clap/LICENSE`); `src/melodee_screen.h` and `src/sample_screen.h` are MIT.
