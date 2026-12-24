# OP-1 plugins by Tim Bran

Synths and effects for the **original OP-1** running [Hundekraft](https://github.com/Hundekraft/op1r-src) custom firmware. Not for the OP-1 Field.

| Plugin | File | What it is |
| --- | --- | --- |
| ZENCHORD | `zenchord.knl` | Chord and strum synth with rhythms and bass |
| GOAT | `goat.knl` | Cross-modulating drone synth |
| GOAT Delay | `goatdelay.knl` | Modulated delay with freeze and shimmer |
| GOAT Hold | `goathold.knl` | Note hold for GOAT |
| Bobber Fet | `bobberfet.knl` | FET-style compressor |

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

## Build from source

Source is in `plugins`. Copy a plugin's folder into `ext/kennel/synth_sdk/plugins/` in the Hundekraft 3.2 source, then from `ext/kennel` run:

```
python3 tools/kennel/pack.py synth_sdk/plugins/zenchord -o zenchord.knl
```

You need a Blackfin (`bfin`) toolchain. See Hundekraft's plugin guide.

---

## Licence and credits

Copyright (C) 2026 Tim Bran. GPL-3.0-or-later with the OP-1 firmware permission: see `LICENSE` and `NOTICE`.

GOAT Hold is adapted from `latch`, Copyright (C) 2026 Hundekraft. Built with the Hundekraft plugin SDK.

An independent project, not affiliated with or endorsed by Teenage Engineering, Suzuki or any other manufacturer.
