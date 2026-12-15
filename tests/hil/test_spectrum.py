# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioFoundry Authors
"""The spectrum (docs/spec/spectrum.md), opened from Tools with the radio's own keys and read from the debug link's
spectrum view (spectrum.built, .state, .sweeps, .peak_hz, .floor_dbm ...).

test_spectrum_opens_and_gives_back: no transmission. On the FM VFO, Tools > Spectrum (OK, 6, Up from the first row,
OK) sweeps, the screen is "spectrum", and Back stops the sweep and puts the radio back on the VFO's frequency.

test_sweep_finds_carrier (rf, bench_service): the VFO on --fm-mhz, the spectrum open around it, the bench board's FM
transmitter sends a 1 kHz tone, and the sweep's peak lands within two steps of --fm-mhz, 10 dB over the floor read
before. The radio never transmits: the spectrum refuses every keying while it is open."""
import time

import pytest

from rfoundry_hil import skip
from hil_config import rig

SWEEP, OFF = "1", "0"           # spectrum_state_t
RISE_DB = 10                    # the peak over the quiet floor that counts as the bench's carrier
BENCH_S = 4.0
PROGRAM = [{"kind": "tone", "hz": 1000, "s": BENCH_S, "level": 0.6}]


def spectrum(radio):
    return radio.view(["spectrum"])


def wait_spectrum(radio, pred, timeout, what):
    end = time.monotonic() + timeout
    while True:
        s = spectrum(radio)
        if pred(s):
            return s
        if time.monotonic() > end:
            raise AssertionError(f"{what}: not within {timeout} s ({s})")
        time.sleep(0.2)


def open_spectrum(radio):
    """Home, then OK, 6 (Tools), Up (the last tool), OK. Returns the view once two sweeps are in"""
    if spectrum(radio).get("spectrum.built") != "1":
        skip("not_built", "built without CONFIG_SPECTRUM")
    radio.go_home()
    if radio.screen() == "hotspot":
        skip("state", "the radio is in hotspot mode")
    for key in ("ok", "6", "up", "ok"):
        radio.press(key)
    assert radio.screen() == "spectrum", f"Tools > Spectrum opened screen {radio.screen()}"
    s = spectrum(radio)
    if s.get("spectrum.state") == "3":
        skip("state", f"the radio refused the spectrum (spectrum.refused={s.get('spectrum.refused')})")
    first = int(s.get("spectrum.sweeps", "0"))
    return wait_spectrum(radio, lambda v: (v.get("spectrum.state") == SWEEP
                                           and int(v.get("spectrum.sweeps", "0")) >= first + 2), 10.0, "two sweeps")


def close_spectrum(radio):
    if radio.screen() in ("spectrum", "spectrum-options"):
        radio.go_home()
    wait_spectrum(radio, lambda v: v.get("spectrum.state") == OFF, 3.0, "the spectrum stopped")


@pytest.mark.feature("spectrum")
def test_spectrum_opens_and_gives_back(radio):
    with radio.vfo_session() as hz:
        try:
            s = open_spectrum(radio)
            lo, step, points = int(s["spectrum.lo_hz"]), int(s["spectrum.step_hz"]), int(s["spectrum.points"])
            assert lo <= hz <= lo + step * (points - 1), f"the sweep {lo}..{lo + step * (points - 1)} misses {hz}"
            radio.press("back")
            assert radio.screen() == "tools", f"Back left screen {radio.screen()}"
            wait_spectrum(radio, lambda v: v.get("spectrum.state") == OFF, 3.0, "Back stopped the spectrum")
            radio.wait_for(lambda v: v.get("rx_hz") == str(hz), 3.0, what=f"back on {hz} Hz")
        finally:
            close_spectrum(radio)


@pytest.mark.feature("spectrum")
@pytest.mark.rf
@pytest.mark.bench_service
def test_sweep_finds_carrier(radio, sdr_bench, pytestconfig):
    mhz = rig(pytestconfig, "fm-mhz", "the bench's carrier needs")
    hz = round(mhz * 1e6)
    radio.skip_out_of_band(hz)
    with radio.vfo_session():
        radio.link.vfo_set(hz)
        radio.wait_for(lambda v: v.get("rx_hz") == str(hz), 3.0, what=f"VFO at {hz}")
        try:
            quiet = open_spectrum(radio)
            floor = int(quiet["spectrum.floor_dbm"])
            step = int(quiet["spectrum.step_hz"])
            seen, s = None, {}
            with sdr_bench.lease():
                tx = sdr_bench.fm_tx_start(mhz, PROGRAM)
                end = time.monotonic() + BENCH_S + 2.0
                while tx.poll() is None and time.monotonic() < end:
                    s = spectrum(radio)
                    if (int(s.get("spectrum.peak_dbm", "-200")) >= floor + RISE_DB
                            and abs(int(s.get("spectrum.peak_hz", "0")) - hz) <= 2 * step):
                        seen = s
                        break
                    time.sleep(0.2)
                tx.wait(BENCH_S + 5)
            assert seen, f"no peak within {2 * step} Hz of {hz}, {RISE_DB} dB over the floor {floor} dBm ({s})"
            print(f"peak {seen['spectrum.peak_hz']} Hz at {seen['spectrum.peak_dbm']} dBm, floor {floor} dBm")
        finally:
            close_spectrum(radio)
