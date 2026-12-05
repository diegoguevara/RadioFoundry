<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 The RadioFoundry Authors -->

# Spectrum

The spectrum analyzer: the receiver measures the signal level at frequencies around the receive frequency, one at a
time, and the graph shows the levels. Receive only: nothing in it transmits. Which radios have it:
[feature-matrix.md](../feature-matrix.md).

Code: `core/radio/spectrum_plan.c` (which frequencies a sweep measures, the level byte), the board's sweep hooks
(`hal_radio_t.sweep_*`, section 3). Switch: `CONFIG_SPECTRUM` ([build-config.md](../build-config.md)).

## 1. The plan

A sweep covers a span around a center. The plan says which frequencies it measures and which bin of the graph each
one lands in.

| Span (each side) | `spectrum_span_t` |
|---|---|
| 100 kHz | `SPECTRUM_SPAN_100K` |
| 250 kHz | `SPECTRUM_SPAN_250K` |
| 500 kHz | `SPECTRUM_SPAN_500K` |
| 1 MHz | `SPECTRUM_SPAN_1M` |
| 2.5 MHz | `SPECTRUM_SPAN_2M5` |
| 5 MHz | `SPECTRUM_SPAN_5M` |

| Rule | Value |
|---|---|
| Raster | 12.5 kHz (`SPECTRUM_RASTER_HZ`): the narrowest channel, so no channel in a span goes unmeasured |
| Bins | 1 to 160 (`SPECTRUM_BINS_MAX`), one a pixel of the graph |
| Wide span (2 x half / raster >= bins) | step = raster, points = 2 x half / raster; a bin shows the strongest of its points |
| Narrow span | points = bins, step = 2 x half / bins: one point a bin |
| First point | center - half + step / 2 |
| Band edge | the window moves inside the band with its full width; it never crosses the band edge |
| Refused | a band narrower than the span, bins 0 or over the maximum, an unknown span: the plan is left empty and its helpers answer 0 |
| Point to bin | i x bins / points: points spread evenly, each bin one or more |
| Bin frequency | the middle of its points |

## 2. Levels

A bin holds its level in one byte: dBm + 160, clamped to 1..255 (-159 to +95 dBm). 0 means not measured yet.

| Function | Result |
|---|---|
| `spectrum_peak_bin` | the strongest bin, the first of equals; 0 when none is measured |
| `spectrum_floor_dbm` | the noise floor: the 20th percentile of the measured bins, so a few strong signals don't lift it; `SPECTRUM_DBM_NONE` when none is measured |

## 3. Board sweep hooks

A board can measure faster than `rx()` and `status()` by setting only the receiver chip's frequency. The four hooks
are optional and come together: a board gives all four or none. Without them the core sweeps through `rx()` and
`status()`. The radio task calls them, and the core keeps the speaker off.

| Hook | Contract |
|---|---|
| `sweep_begin(bw)` | into the sweep on filter `bw`: the transmit path, armed DMR keying and the digital receiver off (no sync or call from a swept frequency); a receiver asleep (battery save) woken. False while the board can't: transmitting, the bus busy |
| `sweep_tune(hz)` | the receiver chip to `hz` and receiving. False outside the radio's bands, in the other band than the sweep began in, the bus busy, or the receiver put to sleep since `sweep_begin` |
| `sweep_read(&dbm)` | the level in dBm at the last tune, valid `sweep_settle_us` after it. False when the chip can't be read now or was retuned behind the sweep: the core measures the point again |
| `sweep_end()` | out of the sweep. The core then calls `rx()` with the channel it returns to, which restores the mode's receiver: a DMR channel searches for the repeater again |
| `sweep_settle_us` | the wait between `sweep_tune` and a valid `sweep_read`, measured per receiver chip |

A sweep stays in one band: a point in the other band would need that band's receiver supply and its own power-up time.

The level is the same conversion the status poll uses, so a sweep and the channel's signal meter agree.
