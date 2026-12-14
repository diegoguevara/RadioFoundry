<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 The RadioFoundry Authors -->

# Spectrum

The spectrum analyzer: the receiver measures the signal level at frequencies around the receive frequency, one at a
time, and the graph shows the levels. Receive only: nothing in it transmits. Which radios have it:
[feature-matrix.md](../feature-matrix.md).

Code: `core/radio/spectrum_plan.c` (which frequencies a sweep measures, the level byte), `core/radio/radio_spectrum.c`
(the sweep's state and bins), `core/radio/radio_sm.c` (start, stop, stepping), the board's sweep hooks
(`hal_radio_t.sweep_*`, section 3), `core/ui/ui_spectrum.c` (the screen, section 7). Switch: `CONFIG_SPECTRUM`
([build-config.md](../build-config.md)).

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

## 4. The sweep

The radio task owns the sweep. Other tasks ask for it through requests and read it through `radio_get_spectrum`.

| Request | Effect |
|---|---|
| `radio_req_spectrum_start(center, span, bins)` | leaves the channel and starts sweeping. While sweeping, a new plan from its first point; with no plan for it, the old one goes on and `refused` is `BAND` |
| `radio_req_spectrum_lease()` | keeps the sweep going: without one for `SPECTRUM_LEASE_MS` (1 s) the radio returns to its channel |
| `radio_req_spectrum_stop()` | back to the channel; clears a refusal |
| `radio_req_spectrum_listen(hz, mode)` | the sweep pauses and the receiver plays `hz` (section 5) |
| `radio_req_spectrum_resume()` | back to sweeping from listening; a start while listening resumes too |

### Leaving the channel

The sweep borrows the receiver the way the debug link's detour does (`CONFIG_RADIO_DETOUR`, which `CONFIG_SPECTRUM`
turns on). One owner at a time: a sweep is refused while the debug link holds the detour, and the reverse.

| On start | |
|---|---|
| Scan | stopped; it resumes with the channel |
| A call being received | cut as a channel change cuts it: no last-call entry |
| Battery save | ended, so the receiver is awake |
| Monitor | off, and the speaker closed for the whole sweep; the return restores monitor |
| The channel, settings | untouched: nothing is saved, and the return restores the channel as it was |

While sweeping the radio core runs nothing else: no reception, no scan, no APRS, no reload.

### Refusals

The state goes to `SPECTRUM_REFUSED` with a reason; nothing changes on the radio, and the last plan and bins stay.

| `spectrum_refuse_t` | When |
|---|---|
| `TX` | transmitting, PTT held or transmit denied |
| `HOTSPOT` | the hotspot is on |
| `SFR` | a single-frequency repeater is running |
| `SATELLITE` | a satellite pass is running or pending |
| `BAND` | no plan for this center and span in the radio's band |
| `BUSY` | the bench, the debug link's detour, an APRS packet on air, settings not yet saved (the detour holds the saves), a DMR emergency running or about to start, or the board refused `sweep_begin` |
| `MODE` | a P25 or NXDN receiver is running |

### Stepping

Each step reads the point tuned in the step before and tunes the next. The radio task sleeps between steps; it does
not wait in a loop.

| | With sweep hooks | Without |
|---|---|---|
| Wait per point | `sweep_settle_us` rounded up to ms, + 1 ms | `SCAN_SETTLE_MS` (50 ms) |
| Tune, read | `sweep_tune`, `sweep_read` | `rx()`, `status()` (FM on the 12.5 kHz filter) |
| Tune refused | the point again after `SPECTRUM_RETRY_MS` (10 ms) | `rx()` refused: same |
| Read refused | the point tuned again at once, read after the settle | `status()` is never refused |

Between points the radio task wakes only to step: it publishes the radio view on its tick and poll as before, not on every point.

A bin keeps the strongest of its points. When the last point is read, the whole sweep is published at once and
`sweeps` counts up; the next sweep starts from the first point.

### Debug link

View section 42, `spectrum` ([debuglink.md](debuglink.md)).

## 5. Listening

The receiver leaves the sweep and plays one frequency. The radio holds it exactly as while sweeping: the lease, the
return and what it restores are the same, and listening never outlives the screen.

### The listened frequency

It is a temporary channel: `view.ch` is it until the resume or the return, so the home screen, the host API and the
debug link report what the receiver is on. `view.spectrum_listen` says so: `zone_pos` and `channel_number` are still
the home channel's. Nothing is saved; the home channel comes back as it was.

| Field | Value |
|---|---|
| Frequency | `hz`, receive only |
| Filter | 12.5 kHz |
| Tones | none |
| Monitor | on: FM plays with the squelch open; DMR hears any color code, both timeslots and every talkgroup |
| Own DMR ID | the radio's |
| Privacy and AES keys | none: they belong to the home channel, and an encrypted call stays encrypted |

Calls heard go to last heard and the call log as on any channel. While listening the radio sends no APRS and takes no
APRS job (held until the return).

### FM or DMR

`spectrum_listen_mode_t`: `AUTO`, `FM`, `DMR`. A forced mode is used as is, with no check. Without `CONFIG_DMR`,
and in an AM or broadcast listen band, every listen is FM. `heard` and `live_dbm` are valid while listening only:
any other state shows `NONE` and 0; `listen_hz` keeps the last frequency listened to. The automatic check takes scan's readings: a carrier from the noise reading, or on DMR from the
strength reading too, after `SCAN_SETTLE_MS`; sync from bursts heard within `RADIO_SCAN_DMR_SYNC_AGE_MS`.

| State (`spectrum_heard_t`) | Receiver | Next |
|---|---|---|
| `NONE` | DMR | sync: `DMR`. A carrier: `CHECKING` |
| `CHECKING` | DMR | sync: `DMR`. The carrier for `SPECTRUM_DMR_CHECK_MS` (450 ms) with none: `FM`, retuned in FM. A gap shorter than `SPECTRUM_CARRIER_HOLD_MS` (150 ms) still counts as carrier (a weak signal's reading flickers); the carrier gone longer: back to `NONE` or `DMR` |
| `DMR` | DMR | as `NONE`: a later carrier with no sync is checked again |
| `FM` | FM | every carrier plays at once. `SPECTRUM_FM_QUIET_MS` (5 s) with none: `NONE`, retuned in DMR |

DMR voice carries its sync in one burst of each 360 ms superframe, so a receiver tuned just after one waits about
410 ms: the window is that plus a margin. Only the first transmission on an FM frequency loses its first 450 ms; the
replies of a conversation play whole.

The FM memory is one frequency's. Listening to the same frequency again within the quiet keeps it; another frequency,
or a forced mode, starts afresh.

### Resume

The board goes back into its sweep, the speaker closes, `view.ch` is the home channel again and the sweep goes on
where it was. A refused `sweep_begin` returns the radio to its channel with `BUSY`.

## 6. No transmission

While the spectrum holds the receiver, sweeping or listening, nothing transmits. `tx_held` refuses every keying
(`key_tx`), so the rule covers each path at once: PTT, VOX, DMR data and its answers, APRS, CW ID, tone bursts.

| What | While open |
|---|---|
| PTT (the radio's own) | denied with `TXDENY_SPECTRUM`: the deny tone and "Leave Spectrum first". The sweep or the listen goes on |
| PTT from a host audio session | refused with no deny at the radio; the host reads the spectrum's state |
| VOX | not keyed |
| DMR answers (call alert ack, radio check, data responses) | not sent. An answer held there never goes out after the return: the data service drops it when the channel changes ([dmr-data.md](dmr-data.md) 3) |
| An APRS beacon due | waits; it goes at the return, its listen before talk first |
| A satellite pass | not started; it starts at the first update after the return |
| Emergency key (`CONFIG_DMR_EMERGENCY`) | ends the spectrum at once (the return), then the alarm or hot mic runs on the home channel |

Requests that would retune, scan, change the listened channel or transmit are refused while open: those flagged
`RQ_RETUNES` or `RQ_SELECTED`, and `RQ_NOT_SPECTRUM` (monitor, privacy, the hotspot's, scan, dual watch, tone burst,
DTMF, the satellite arm, trunking, the air bench). Volume, beeps, settings, focus, reload and power off still work.
Settings a host changes while open are live only until the return, which puts back the stored ones.

## 7. The screen

Tools > Spectrum, tool 11: past the digits, so Up from the first row of Tools reaches it. It opens centered on the
receive frequency (`view.ch.rx_hz`) with the 1 MHz span each side. The screen asks through `ui_svc_spectrum_*`; the
radio task does the rest.

| Line | Sweeping | Listening |
|---|---|---|
| Top | the whole width of the span, then `peak` and the strongest bin's level | the span, `LISTEN` and the live level |
| Graph | one bar a bin, bins = the screen's width in pixels up to 160 (wider screens: whole pixels a bin) | the last sweep, dimmed |
| Cursor | a dotted line at a bin | the same |
| Bottom | the cursor bin's frequency and level | the listened frequency, then `Checking`, `FM`, or `DMR` with the color code, timeslot, talkgroup or ID and the caller as the digital monitor hears them |

Scale: the noise floor (`spectrum_floor_dbm`) at the bottom, the floor + 60 dB at the top. A bin not measured yet has
no bar. The spans show their whole width (`2 MHz` for 1 MHz each side): the font has no plus-minus sign.

| Key | Does |
|---|---|
| Up / Right, the knob clockwise | the cursor one bin up in frequency; held, four bins a step |
| Down / Left | one bin down; held, four |
| OK | sweeping: listen at the cursor. Listening: resume |
| Long OK | the options: Span, Jump to peak, Center here, Listen as (Automatic, FM, DMR; not without `CONFIG_DMR`) |
| Back | listening: resume. Otherwise: leave, the radio back on its channel |
| 1-6 (a keypad) | the spans, narrowest first |
| 0 (a keypad) | the cursor to the strongest bin |

A span or center change starts a new plan around the center, the cursor in the middle. One the band refuses
(`SPECTRUM_REFUSE_BAND`, the radio's old plan going on) puts back the span, center and cursor in use, with the
refusal's toast. An open spectrum, sweeping or listening, counts as use for auto power off. A mode chosen while listening
retunes the same frequency in it.

### Lease and leaving

| Event | Screen |
|---|---|
| In the stack (shown, its options shown, or under another screen) | renews the lease every 250 ms, well inside `SPECTRUM_LEASE_MS` |
| Left (Back, Home, any pop) | the leave hook asks for the stop at once |
| Another screen on top (quick settings, volume) | the sweep or listen goes on; requests that would retune are refused there (section 6) |
| The radio ends a spectrum it ran while another screen covered it (an emergency) | on top again, a new sweep starts with the same center, span and cursor |
| The radio ends a spectrum it ran while shown | the screen and its options close, with the toast `Spectrum closed` |
| No sweep yet, or refused `BUSY` | asks again every 500 ms |
| Refused for another reason | shows why (turn off hotspot mode, stop satellite tracking, a narrower span...); the options stay open to it |

PTT on the screen is the radio's own deny (section 6): the banner shows over the graph.

