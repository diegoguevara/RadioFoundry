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
// A consistent copy for any task: the radio task may publish a sweep meanwhile, and the copy is taken again then
void spectrum_engine_view(radio_spectrum_view_t *out);

#endif
