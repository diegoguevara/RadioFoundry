// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// The spectrum sweep's engine (docs/spec/spectrum.md): the plan, the point being measured and the bins, with the last
// complete sweep published to other tasks. Pure state: the radio core (radio_sm.c) tunes, waits and reads; no RTOS,
// no board, no clock here
#ifndef RADIO_SPECTRUM_H
#define RADIO_SPECTRUM_H

#include <stdint.h>
#include <stdbool.h>
#include "radio/radio.h"

// The radio returns to its channel this long after the screen's last lease
#define SPECTRUM_LEASE_MS		1000u
// A point the board refused to tune or read (the bus busy): tried again this much later
#define SPECTRUM_RETRY_MS		10u
// Listening (automatic): how long a carrier is heard in DMR before it is taken for FM. DMR voice carries its sync in
// one burst of each 360 ms superframe, so a receiver tuned just after one waits ~410 ms (measured, spectrum.md 5)
#define SPECTRUM_DMR_CHECK_MS		450u
// A frequency found FM stays FM, its carriers played at once, until it has been this long without one
#define SPECTRUM_FM_QUIET_MS		5000u
// A carrier missed for less than this still counts for the DMR check: a weak signal's reading flickers at the
// squelch line (scan holds a carrier as long: RADIO_SCAN_DMR_CARRIER_MS). A DMR carrier is decided by its sync
#define SPECTRUM_CARRIER_HOLD_MS	150u

// Back to SPECTRUM_OFF with nothing measured (radio_sm_init)
void spectrum_engine_reset(void);
// A new sweep plan (spectrum_plan_make, inside [band_lo_hz, band_hi_hz]) from its first point, the bins cleared.
// False: no plan for these (the state is left as it was)
bool spectrum_engine_begin(uint32_t center_hz, uint8_t span, uint8_t bins, uint32_t band_lo_hz, uint32_t band_hi_hz);
// The frequency to measure next
uint32_t spectrum_engine_hz(void);
// The level measured there: its bin keeps the strongest of its points, and the next point comes. True when that
// finished a sweep: the bins are published whole and the sweep count moves
bool spectrum_engine_level(int16_t dbm);
void spectrum_engine_set_state(uint8_t state, uint8_t refused);	// spectrum_state_t, spectrum_refuse_t
uint8_t spectrum_engine_state(void);
// Listening at hz (spectrum_listen_mode_t): the receiver's mode to tune it in (RADIO_MODE_FM or RADIO_MODE_DMR). The
// same frequency keeps what was found on it (FM, within SPECTRUM_FM_QUIET_MS); another one starts afresh. dmr: the
// build has DMR (without it every listen is FM)
uint8_t spectrum_listen_begin(uint32_t hz, uint8_t mode, bool dmr, uint32_t now_ms);
// Each status poll while listening: a carrier heard (after the tune settled), DMR sync, the level. True when the
// receiver should be tuned again in *mode (the DMR check failed: FM; the FM frequency quiet: DMR again)
bool spectrum_listen_poll(uint32_t now_ms, bool carrier, bool sync, int16_t dbm, uint8_t *mode);
// A consistent copy for any task: the radio task may publish a sweep meanwhile, and the copy is taken again then
void spectrum_engine_view(radio_spectrum_view_t *out);

#endif
