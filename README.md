# OP-1 plugins by TimmyB

Synths and effects for the **original OP-1** running [Hundekraft](https://github.com/Hundekraft/op1r-src) custom firmware. Not for the OP-1 Field.

| Plugin | File | What it is |
| --- | --- | --- |
| ZENCHORD | `zenchord.knl` | Chord and strum synth with rhythms and bass |
| GOAT | `goat.knl` | Cross-modulating drone synth |
| GOAT Delay | `goatdelay.knl` | Modulated delay with freeze and shimmer |
| GOAT Hold | `goathold.knl` | Note hold for GOAT |
| Bobber Fet | `bobberfet.knl` | FET-style compressor |
| WHALE | `whale.knl` | Performance bass synth with arpeggio |
| STRIKE | `strike.knl` | **EFFECT, not a synth:** synthesised drum machine |

## Versions

**Release v1.0** (December 2026). Tested on an original OP-1 running Hundekraft 3.3.2.

| Plugin | Version |
| --- | --- |
| ZENCHORD | 1.0 |
| GOAT | 1.0 |
| GOAT Hold | 1.0 |
| GOAT Delay | 1.0 |
| Bobber Fet | 1.0 |
| WHALE | 1.0 |
| STRIKE | 1.0 |

## Shift lock

**Tap Shift twice quickly** to lock the Shift page on, so you can turn the Shift controls with one hand. Tap twice again to leave. The screen shows **LOCKED**.

| Plugin | While locked |
| --- | --- |
| ZENCHORD | Knobs and green push act as their Shift versions |
| WHALE | Knobs and all four pushes act as their Shift versions |
| STRIKE | Orange push fires the effect and stops it; unlock to play or stop the beat |
| GOAT | Knobs act as their Shift versions; use real Shift + push orange for the sub |
| GOAT Delay | Knobs act as their Shift versions; orange push switches shimmer |

Bobber Fet has no Shift functions.

## Install

You need an OP-1 with Hundekraft 3.2 or later, and the Hundekraft workshop.

1. Download the `.knl` files you want from the `downloads` folder.
2. In the workshop, open **Your plugins** and choose **Add your plugin files**.
3. Connect your OP-1, then **Review changes** and **Send**.
4. Press **T1** on the OP-1 when it asks.

A plugin runs as firmware code, so only install files from people you trust. These are used at your own risk. If the OP-1 fails to start, switch it off and on: it starts once without plugin files, and you can remove them in the workshop.

---

## ZENCHORD

Push blue and turn to choose the key.

**Keyboard**

- **Lower half (F to E):** each key plays a chord. Notes outside the key give a diminished chord, except the flat seventh in a major key, which is major.
- **Upper half:** strum the notes of the current chord.

**Two keys pressed together**

| Add the key | Chord |
| --- | --- |
| 1 above | Swap major / minor |
| 2 above | Seventh |
| 3 above | Major seventh |
| 4 above | Sus4 |

**Knobs**

| Knob | Turn | Push | Shift + turn |
| --- | --- | --- | --- |
| Blue | Strum sound (14) | Key | Tone |
| Green | String ring time | Vibrato / tremolo (strings) | Bass level |
| White | Rhythm (26, or off) | | Drums / chords balance |
| Orange | Level | Chords / strum balance | Chords off / on |

**Shift + push green:** bass down an octave.

**Tap Shift twice:** locks the Shift page on. Tap twice again to leave.

Rhythms follow the OP-1 tempo. The strum sound saves with your sound; tone and the Shift settings don't.

---

## GOAT

Six voices, each a pair of sine oscillators modulating each other.

| Knob | Turn | Push, then turn | Shift + turn |
| --- | --- | --- | --- |
| Blue | Wave: sine, triangle, square | Interval | Glide |
| Green | Cross-modulation | Total feedback | Chew (beat-synced chop) |
| White | LFO speed | Vibrato | Drift |
| Orange | Level | Hold (needs GOAT Hold) | Low pass |

**Shift + push orange:** sub octave on / off.

**Tap Shift twice:** locks the Shift page on. Tap twice again to leave. While locked, use real Shift + push orange for the sub.

Shift settings are not saved with the sound.

## GOAT Hold

Push orange on the GOAT screen. Tap a key to leave it droning and tap it again to stop it. Up to six notes.

---

## GOAT Delay

| Knob | Turn | Push | Shift + turn |
| --- | --- | --- | --- |
| Blue | Time | Mod speed page | Sync to tempo |
| Green | Feedback | Distortion | Tone |
| White | Mod depth | Mod source | Reverse |
| Orange | Mix | Freeze | Duck |

**Shift + push orange:** shimmer on / off.

**Tap Shift twice:** locks the Shift page on. Tap twice again to leave.

The Shift + turn settings are not saved with the sound.

---

## Bobber Fet

| Knob | Turn | Push, then turn |
| --- | --- | --- |
| Blue | Input | Ratio: 4, 8, 12, 20, ALL, NUKE |
| Green | Output | Distortion: off, 2, 3, 2+3 |
| White | Attack (clockwise is faster) | |
| Orange | Release (clockwise is faster) | |

---

## WHALE

A bass synth that sounds an octave under the key, with a sub an octave below that. Hold keys for a short, choppy arpeggio.

| Knob | Turn | Push | Shift + turn | Shift + push |
| --- | --- | --- | --- | --- |
| Blue | Cutoff | Wave: sine, saw, square, growl | Arp pattern (20) | Glide: off, short, long |
| Green | Resonance | Filter | Wobble | Roll (double speed) |
| White | Arp speed: off, 1/8 to 1/32 | Chop (note length) | Sub level | Groove: swing, accent |
| Orange | Level | Sub hold / chop | Drive | Dive |

**Filters:** LOW, ACID, BAND, TALK, COMB, FOLD, LADDER, CRUSH, SCREAM.

**Tap Shift twice:** locks the Shift page on. Tap twice again to leave.

**Sub level** (Shift + turn white) goes both ways from off: **right is SPKR** (adds a quiet octave so the OP-1 speaker carries it), **left is LINE** (a low sine with a little harmonic and no octave, for line out).

Shift settings and the sub switch are not saved with the sound.

---

## STRIKE (effect)

> **STRIKE is an EFFECT, not a synth.** Look for it in the OP-1's effects and load it into an effect slot. You won't find it in the synth list.

It is a drum machine built this way so it keeps playing while you play over it. 53 beats, eight drums and nine kits, which you can mix drum by drum. It starts stopped.

| Knob | Turn | Push | Shift + turn | Shift + push |
| --- | --- | --- | --- | --- |
| Blue | Beat | Swing | DJ filter | Fill |
| Green | Choose drum | Put the whole kit on one set | Busier / sparser | Mute chosen drum |
| White | Chosen drum's sound | Morph towards the next kit | Tune | All drums back |
| Orange | Drum level | Play / stop | Choose live effect | Fire the effect |

**Tap Shift twice:** locks the Shift page on. Tap twice again to leave. While locked, push orange to fire the effect and again to stop it; unlock to play or stop the beat.

A fired effect runs until you let go of Shift, or push orange again. The single-drum mix and the Shift settings are not saved with the sound.

---

## Build from source

Source is in `plugins`. Copy a plugin's folder into `ext/kennel/synth_sdk/plugins/` in the Hundekraft 3.2 source, then from `ext/kennel` run:

```
python3 tools/kennel/pack.py synth_sdk/plugins/zenchord -o zenchord.knl
```

You need a Blackfin (`bfin`) toolchain. See Hundekraft's plugin guide.

---

## Licence and credits

Copyright (C) 2026 Tim Bran. GPL-3.0-or-later with the OP-1 firmware permission: see `LICENSE` and `NOTICE`.

Thanks to Sam Wilkinson for the inspiration behind Bobber Fet.

GOAT Hold is adapted from `latch`, Copyright (C) 2026 Hundekraft. Built with the Hundekraft plugin SDK.

An independent project, not affiliated with or endorsed by Teenage Engineering or any other manufacturer.
