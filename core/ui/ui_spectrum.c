// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The RadioFoundry Authors
// Tools > Spectrum (docs/spec/spectrum.md 7): the receiver swept around the receive frequency, one bar a bin with the
// noise floor at the bottom. OK listens at the cursor and resumes the sweep, a long OK opens the options, Back resumes
// or leaves. The radio task sweeps and holds the radio only while this screen renews its lease (ui_spectrum_tick), so
// a screen left any way gives the channel back; nothing here tunes, saves or transmits
#include "config.h"
#if CONFIG_SPECTRUM
#include <string.h>
#include "ui_nav.h"
#include "fmt.h"
#include "i18n.h"

#define LEASE_EVERY_MS	250u	// well inside the radio's lease (SPECTRUM_LEASE_MS, 1 s)
#define RETRY_MS	500u	// no sweep yet (a busy radio, a request lost): ask again
#define SCALE_DB	60	// the floor at the bottom, the floor + 60 dB at the top
#define FAST_BINS	4	// a held Up / Down moves this many bins a step

enum { OPT_SPAN, OPT_PEAK, OPT_CENTER, OPT_MODE, OPT_COUNT };
enum { OPTS_MAIN, OPTS_SPAN, OPTS_MODE };	// SCR_SPECTRUM_OPT's arg

// The whole width of each span (spectrum_span_t): the sweep reaches half of it each side of the center
static const char *const span_names[SPECTRUM_SPAN_COUNT] = {
	"200 kHz", "500 kHz", "1 MHz", "2 MHz", "5 MHz", "10 MHz",
};

static radio_spectrum_view_t sv;	// the radio's last copy (too big for the UI task's stack)
static uint32_t center_hz, kept_center;
static uint8_t span, mode, bins, cursor, kept_span, kept_cursor;
static uint32_t started_ms, lease_ms;
// A new plan asked for while sweeping: the radio either takes it or refuses it (BAND) and goes on with the kept one
static bool asked;
// Another screen covered this one (quick settings, volume, an emergency): the lease went on, but the radio may have
// ended the sweep meanwhile, so back on top a sweep that ended starts again instead of closing the screen
static bool away;
// The radio swept for this screen: an end after that is the radio's (an emergency). The radio task outranks the UI
// task, so a stop asked for on leaving is taken before this screen reads the radio again: a sweep it reads is its own
static bool running;

static const char *refused_text(uint8_t why);

static bool on(void)
{
	return sv.state == SPECTRUM_SWEEP || sv.state == SPECTRUM_LISTEN;
}

// One bin a pixel up to SPECTRUM_BINS_MAX, then whole pixels a bin
static int bin_px(void)
{
	int w = gfx_width();
	return (w + (int)SPECTRUM_BINS_MAX - 1) / (int)SPECTRUM_BINS_MAX;
}

static void start(void)
{
	started_ms = ui_st.now_ms;
	ui_svc_spectrum_start(center_hz, span, bins);
}

// A new sweep around center_hz (the span or the center changed); the cursor goes to the middle. While sweeping, the
// span, center and cursor in use are kept for a refusal to restore
static void replan(void)
{
	asked = on();
	if (asked) {
		kept_center = sv.plan.lo_hz + sv.plan.step_hz * ((sv.plan.points - 1u) / 2u);
		kept_span = sv.plan.span;
		kept_cursor = cursor;
	}
	cursor = (uint8_t)(bins / 2u);
	start();
	ui_dirty();
}

static uint32_t cursor_hz(void)
{
	return spectrum_bin_hz(&sv.plan, cursor);
}

static void listen(void)
{
	if (sv.state == SPECTRUM_SWEEP || sv.state == SPECTRUM_LISTEN)
		ui_svc_spectrum_listen(sv.state == SPECTRUM_LISTEN ? sv.listen_hz : cursor_hz(), mode);
}

static void move(int by)
{
	int c = (int)cursor + by;
	int last = sv.plan.bins > 0 ? sv.plan.bins - 1 : bins - 1;
	cursor = (uint8_t)(c < 0 ? 0 : c > last ? last : c);
	ui_dirty();
}

static void enter(void)
{
	center_hz = ui_view()->ch.rx_hz;
	span = SPECTRUM_SPAN_1M;
	mode = SPECTRUM_LISTEN_AUTO;
	bins = (uint8_t)(gfx_width() / bin_px());
	memset(&sv, 0, sizeof sv);
	running = false;
	asked = false;
	away = false;
	lease_ms = ui_st.now_ms;
	replan();
}

static void leave(void)
{
	ui_svc_spectrum_stop();
	running = false;
}

bool ui_spectrum_active(void)
{
	return running && on();
}

// The UI task's every pass while the screen is in the stack: the lease, so a screen over it (quick settings, volume)
// keeps the sweep; leaving it any way runs its leave hook, which stops the radio at once. On top, the radio's copy
void ui_spectrum_tick(void)
{
	if (!ui_in_stack(SCR_SPECTRUM))
		return;
	uint32_t now = ui_st.now_ms;
	if (now - lease_ms >= LEASE_EVERY_MS) {
		ui_svc_spectrum_lease();
		lease_ms = now;
	}
	uint8_t scr = ui_frame()->scr;
	if (scr != SCR_SPECTRUM && scr != SCR_SPECTRUM_OPT) {
		away = away || running;
		return;
	}
	uint16_t sweeps = sv.sweeps;
	uint8_t state = sv.state, refused = sv.refused, heard = sv.heard;
	int16_t live = sv.live_dbm;
	if (!ui_svc_spectrum(&sv))
		return;
	if (away) {
		away = false;
		if (running && !on()) {	// ended while covered: sweep again where it was
			running = false;
			asked = false;
			start();
			ui_dirty();
			return;
		}
	}
	if (on())
		running = true;
	if (running && !on()) {
		while (ui_frame()->scr == SCR_SPECTRUM_OPT)
			ui_pop();
		ui_pop();
		ui_toast(TR(SPECTRUM_TOAST_CLOSED, "Spectrum closed"));
		return;
	}
	// A new span or center the radio refused while sweeping: the old plan goes on, so the screen shows its span,
	// center and cursor again. The radio outranks this task, so its copy already answers the request
	if (asked) {
		asked = false;
		if (on() && sv.refused == SPECTRUM_REFUSE_BAND) {
			span = kept_span;
			center_hz = kept_center;
			cursor = kept_cursor;
			ui_toast(refused_text(sv.refused));
			ui_dirty();
		}
	}
	if (!running && !on() && (sv.state != SPECTRUM_REFUSED || sv.refused == SPECTRUM_REFUSE_BUSY) &&
	    now - started_ms >= RETRY_MS)
		start();
	if (sv.sweeps != sweeps || sv.state != state || sv.refused != refused || sv.heard != heard ||
	    sv.live_dbm != live)
		ui_dirty();
}

static void sb_dbm(sbuf_t *b, int16_t dbm)
{
	sb_i32(b, dbm);
	sb_str(b, " dBm");
}

static const char *refused_text(uint8_t why)
{
	switch (why) {
	case SPECTRUM_REFUSE_TX: return TR(SPECTRUM_WHY_TX, "Wait for the transmission to end");
	case SPECTRUM_REFUSE_HOTSPOT: return TR(SPECTRUM_WHY_HOTSPOT, "Turn off hotspot mode first");
	case SPECTRUM_REFUSE_SFR: return TR(SPECTRUM_WHY_SFR, "Turn off the repeater role first");
	case SPECTRUM_REFUSE_SATELLITE: return TR(SPECTRUM_WHY_SATELLITE, "Stop satellite tracking first");
	case SPECTRUM_REFUSE_BAND: return TR(SPECTRUM_WHY_BAND, "This span doesn't fit in the band");
	case SPECTRUM_REFUSE_MODE: return TR(SPECTRUM_WHY_MODE, "Leave the P25 or NXDN channel first");
	default: return TR(SPECTRUM_BODY_STARTING, "Starting the sweep");
	}
}

// While listening: what the receiver hears, as the digital monitor shows a DMR call
static void sb_heard(sbuf_t *b)
{
	switch (sv.heard) {
	case SPECTRUM_HEARD_CHECKING: sb_str(b, TR(SPECTRUM_HEARD_CHECKING, "Checking")); return;
	case SPECTRUM_HEARD_FM: sb_str(b, "FM"); return;
	case SPECTRUM_HEARD_DMR: break;
	default: return;
	}
	sb_str(b, "DMR");
#if CONFIG_DMR
	const radio_dmr_view_t *d = &ui_view()->dmr;
	if (d->state != RDMR_RX && d->state != RDMR_RX_OTHER)
		return;
	sb_str(b, " CC");
	sb_u32(b, d->rx_cc, 1);
	if (d->rx_ts != 0) {
		sb_str(b, " TS");
		sb_u32(b, d->rx_ts, 1);
	}
	sb_str(b, d->call.group ? " TG " : " ID ");
	sb_u32(b, d->call.dst, 1);
	sb_chr(b, ' ');
	if (d->call.src_name[0] != '\0')
		sb_str(b, d->call.src_name);
	else
		sb_u32(b, d->call.src, 1);
#endif
}

static void line(int y, const char *s, color_t c)
{
	char fit[64];
	gfx_text_fit(ui_layout.small, s, gfx_width(), fit, sizeof fit);
	gfx_text(ui_layout.small, 0, y, fit, c);
}

// Word-wrapped, at most three lines (a refusal: translations run longer than the English)
static void wrapped(int y, const char *s, color_t c)
{
	const font_t *f = ui_layout.small;
	int w = gfx_width();
	for (int n = 0; n < 3 && *s != '\0'; n++, y += f->h + 1) {
		char buf[64];
		size_t len = 0, fit = 0;
		while (s[len] != '\0' && len + 1 < sizeof buf) {
			buf[len] = s[len];
			len++;
			buf[len] = '\0';
			if (gfx_text_width(f, buf) > w)
				break;
			if (s[len] == ' ' || s[len] == '\0')
				fit = len;
		}
		if (fit == 0)
			fit = len > 1 ? len - 1 : len;	// one word wider than the screen: cut where it overflows
		buf[fit] = '\0';
		gfx_text(f, 0, y, buf, c);
		s += fit;
		while (*s == ' ')
			s++;
	}
}

static void draw_graph(int top, int base)
{
	int bw = bin_px(), n = sv.plan.bins;
	int x0 = (gfx_width() - n * bw) / 2, h = base - top;
	int16_t floor_dbm = spectrum_floor_dbm(sv.bins, (uint8_t)n);
	color_t bar = sv.state == SPECTRUM_LISTEN ? ui_col.dim : ui_col.rx;	// frozen while listening
	gfx_hline(0, base, gfx_width(), ui_col.line);
	if (h < 2 || n == 0)
		return;
	for (int i = 0; i < n; i++) {
		if (sv.bins[i] == 0)
			continue;	// not measured yet
		int bh = (spectrum_byte_to_dbm(sv.bins[i]) - floor_dbm) * h / SCALE_DB;
		bh = bh < 1 ? 1 : bh > h ? h : bh;
		gfx_fill(x0 + i * bw, base - bh, bw, bh, bar);
	}
	// The cursor: a dotted line, so the bar under it still shows
	int cx = x0 + cursor * bw + bw / 2;
	for (int y = top; y < base; y += 2)
		gfx_pixel(cx, y, ui_col.focus);
}

static void spectrum_draw(void)
{
	char buf[64];
	sbuf_t b;
	gfx_clear(ui_col.bg);
	int y = ui_draw_top(ui_view(), &ui_st, TR(TITLE_SPECTRUM, "Spectrum"), NULL) + 1;
	int lh = ui_layout.small->h + 1;
	int bottom = ui_layout.hint_y - lh - 1;		// the cursor's line, above the hint
	// The span, then the strongest peak (sweeping) or LISTEN and the live level
	sb_init(&b, buf, sizeof buf);
	sb_str(&b, span_names[span < SPECTRUM_SPAN_COUNT ? span : SPECTRUM_SPAN_1M]);
	if (sv.state == SPECTRUM_LISTEN) {
		sb_str(&b, "  ");
		sb_str(&b, TR(SPECTRUM_TITLE_LISTEN, "LISTEN"));
		if (sv.live_dbm != 0) {
			sb_str(&b, "  ");
			sb_dbm(&b, sv.live_dbm);
		}
	} else if (on() && sv.sweeps != 0) {
		sb_str(&b, TR(SPECTRUM_PART_PEAK, "  peak "));
		sb_dbm(&b, spectrum_byte_to_dbm(sv.bins[spectrum_peak_bin(sv.bins, sv.plan.bins)]));
	}
	line(y, buf, ui_col.fg);
	y += lh;
	if (on()) {
		draw_graph(y, bottom - 2);
		sb_init(&b, buf, sizeof buf);
		if (sv.state == SPECTRUM_LISTEN) {
			sb_freq(&b, sv.listen_hz);
			sb_str(&b, "  ");
			sb_heard(&b);
		} else {
			sb_freq(&b, cursor_hz());
			if (cursor < sv.plan.bins && sv.bins[cursor] != 0) {
				sb_str(&b, "  ");
				sb_dbm(&b, spectrum_byte_to_dbm(sv.bins[cursor]));
			}
		}
		line(bottom, buf, ui_col.fg);
	} else {
		wrapped(y + lh, refused_text(sv.state == SPECTRUM_REFUSED ? sv.refused : SPECTRUM_REFUSE_NONE),
		     sv.state == SPECTRUM_REFUSED && sv.refused != SPECTRUM_REFUSE_BUSY ? ui_col.warn : ui_col.dim);
	}
	ui_draw_bottom(&ui_st, sv.state == SPECTRUM_LISTEN ? TR(SPECTRUM_HINT_LISTEN, "OK resume  Hold OK options") :
			on() ? TR(SPECTRUM_HINT_SWEEP, "OK listen  Hold OK options") :
			TR(SPECTRUM_HINT_REFUSED, "Hold OK options  Back"));
	ui_draw_banner(&ui_st);
}

static bool spectrum_key(const input_event_t *ev)
{
	if (ev->action == ACT_ENC_STEP) {
		move(ev->value);
		return true;
	}
	bool press = ev->gesture == GESTURE_PRESS, repeat = ev->gesture == GESTURE_REPEAT;
	if (press || repeat) {
		int step = repeat ? FAST_BINS : 1;
		if (ev->action == ACT_NAV_UP || ev->action == ACT_NAV_RIGHT) {
			move(step);
			return true;
		}
		if (ev->action == ACT_NAV_DOWN || ev->action == ACT_NAV_LEFT) {
			move(-step);
			return true;
		}
	}
	if (ev->action == ACT_SELECT && ev->gesture == GESTURE_LONG) {
		ui_push(SCR_SPECTRUM_OPT, OPTS_MAIN);
		return true;
	}
	if (!press)
		return false;
	switch (ev->action) {
	case ACT_SELECT:
		if (sv.state == SPECTRUM_LISTEN)
			ui_svc_spectrum_resume();
		else
			listen();
		return true;
	case ACT_BACK:
		if (sv.state != SPECTRUM_LISTEN)
			return false;	// leaves: the leave hook gives the channel back
		ui_svc_spectrum_resume();
		return true;
	case ACT_DIGIT_0:
		cursor = spectrum_peak_bin(sv.bins, sv.plan.bins);
		ui_dirty();
		return true;
	default:
		break;
	}
	// The keypad's shortcuts: 1-6 pick a span, narrowest first
	if (ev->action >= ACT_DIGIT_1 && ev->action < ACT_DIGIT_1 + SPECTRUM_SPAN_COUNT) {
		span = (uint8_t)(ev->action - ACT_DIGIT_1);
		replan();
		return true;
	}
	return false;
}

const ui_scr_def_t ui_spectrum_screen = {
	.name = "spectrum", .flags = SF_FIELD, .key = spectrum_key, .draw = spectrum_draw, .enter = enter,
	.leave = leave,
};

// ---- The options (a long OK): the span, the peak, the center, how to listen ----

static uint16_t opt_count(void)
{
	switch (ui_frame()->arg) {
	case OPTS_SPAN: return SPECTRUM_SPAN_COUNT;
	case OPTS_MODE: return 3;
	default: return CONFIG_DMR ? OPT_COUNT : OPT_MODE;	// without DMR every listen is FM
	}
}

static const char *mode_name(uint8_t m)
{
	return m == SPECTRUM_LISTEN_FM ? "FM" : m == SPECTRUM_LISTEN_DMR ? "DMR" : TR(SPECTRUM_VALUE_AUTO, "Automatic");
}

static void opt_item(uint16_t i, ui_item_t *it)
{
	static const tr_id_t names[OPT_COUNT] = {
		TRN(SPECTRUM_OPT_SPAN, "Span"), TRN(SPECTRUM_OPT_PEAK, "Jump to peak"),
		TRN(SPECTRUM_OPT_CENTER, "Center here"), TRN(SPECTRUM_OPT_MODE, "Listen as"),
	};
	switch (ui_frame()->arg) {
	case OPTS_SPAN:
		str_copy(it->label, sizeof it->label, span_names[i]);
		break;
	case OPTS_MODE:
		str_copy(it->label, sizeof it->label, mode_name((uint8_t)i));
		break;
	default:
		if (i >= OPT_COUNT)
			return;
		str_copy(it->label, sizeof it->label, tr(names[i]));
		if (i == OPT_SPAN)
			str_copy(it->value, sizeof it->value, span_names[span]);
		else if (i == OPT_MODE)
			str_copy(it->value, sizeof it->value, mode_name(mode));
		break;
	}
}

// Back on the sweep: the options and the screen they were opened from
static void opt_done(void)
{
	while (ui_frame()->scr == SCR_SPECTRUM_OPT)
		ui_pop();
	ui_dirty();
}

static void opt_select(uint16_t i, bool hold)
{
	(void)hold;
	switch (ui_frame()->arg) {
	case OPTS_SPAN:
		span = (uint8_t)i;
		opt_done();
		replan();
		return;
	case OPTS_MODE:
		mode = (uint8_t)i;
		opt_done();
		if (sv.state == SPECTRUM_LISTEN)
			listen();	// the same frequency, in the new mode
		return;
	default:
		break;
	}
	switch (i) {
	case OPT_SPAN: ui_push(SCR_SPECTRUM_OPT, OPTS_SPAN); break;
	case OPT_MODE: ui_push(SCR_SPECTRUM_OPT, OPTS_MODE); break;
	case OPT_PEAK:
		cursor = spectrum_peak_bin(sv.bins, sv.plan.bins);
		opt_done();
		break;
	case OPT_CENTER:
		if (on())
			center_hz = cursor_hz();
		opt_done();
		replan();
		break;
	default:
		break;
	}
}

// The span and mode lists open on the one in use
static void opt_enter(void)
{
	ui_frame_t *f = ui_frame();
	f->focus = f->arg == OPTS_SPAN ? span : f->arg == OPTS_MODE ? mode : 0;
}

const ui_scr_def_t ui_spectrum_opt_screen = {
	.name = "spectrum-options", .flags = SF_LIST, .prefix = TRN(TITLE_SPECTRUM, "Spectrum"),
	.hint = TRN(HINT_OK_CHOOSE_BACK, "OK choose  Back"),
	.count = opt_count, .item = opt_item, .select = opt_select, .enter = opt_enter,
};
#endif
