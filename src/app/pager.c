/* Open-UV5R-Mini: PAGER, a two-tone sequential (Motorola Quik-Call II) pager on two frequencies at once.
 *
 * Ported from the UV-K1 pager (F4HWN fork, App/app/pager.c), where every rule below was measured on air. The FD6818
 * here is driven as a BK4819 with the same 26 MHz word (BK4819_SetCtcss: tenths * 206489 / 100000), so the CTC1 word,
 * the REG_68 scale and the SelCall coefficients carry over; they are still to be proven on this chip.
 *
 * - Tone A, and any tone B below ~1100 Hz, is read off CTC1's free-running frequency counter, REG_68 (bit 15 = no
 *   tone), polled. Above 290 Hz REG_51 bit 10 (the 1050 Hz NOAA mode) puts a divide-by-four in front of it. The
 *   CTCSS_FOUND interrupt is never used: it fires when the tone changes, not when it matches.
 * - Tone B above CTC1's reach (Ln FIRE's 1251.4 Hz) goes to the DTMF/SelCall block: REG_09 loaded with the whole
 *   16-bin table (the bins compete; one bin alone is +/-58 Hz wide), REG_24 armed in SelCall mode, REG_0B bit 12 the
 *   detect flag and bits 11:8 the bin. The bin is sticky, so only the flag counts, and the block must sit disabled for
 *   a while between reads: armed on one 500 ms slice, read and disabled on the next. It is armed only once CTC1
 *   has stopped reading tone A: armed while tone A plays, the FD6818 holds tone A's bin (a decoy, 1092.4 for Ln)
 *   for up to 4 s, through most of tone B (3 of 5 pages missed on MURS 1, 2026-12-06). After a retune the counter
 *   reads bit 15 for ~200 ms whatever is on air, so tone A's end is polled only from SETTLE_MS after it.
 * - CTC1 matches within +/-1.05%: under half a QC2 grid step (1.377%), five times the detector's own error.
 *
 * Three modes per page (FIRE: Ln FIRE and Ga FIRE; TEST: the same pairs on MURS 1 and MURS 2):
 * - WAITING (grey): the receiver held by the app (RADIO_Probe*), the speaker muted, hopping every 375 ms between the
 *   page's two frequencies and polling REG_68 from 200 ms into each dwell. A tone A match parks it there for tone B.
 * - OPEN (blue): a dual watch on the two frequencies, the radio's own squelch, gVfo lent, and still decoding: after
 *   each retune (RADIO_Apply turns CTC1 off) CTC1 is aimed at that side's tone A and REG_68 polled as in WAITING. A
 *   tone A match takes the receiver back (muted) for tone B exactly as WAITING does; no B returns to OPEN.
 * - ACTIVE (green): a page. The alert plays on the MCU's DAC as the app's own sound (FMRX_Pcm*: a full-scale square
 *   wave, ~11 dB over the key beeps; the volume knob is analog, before the amp, so nothing louder exists), then gVfo is
 *   lent the paged frequency and the radio given back to its normal squelch, so the voice is heard. From there it
 *   is OPEN's dual watch, still decoding: another page alerts again, another station's tone A (no B for us) comes back
 *   to ACTIVE. The alert repeats every REMIND_MS for REMIND_FOR_MS unless a carrier is up (never over dispatch), the
 *   flashlight strobing meanwhile; the screen says how long ago until MENU. 0 shows the last HIST_N pages (test pages
 *   are not kept). (Operator, 2026-12-16.)
 * = goes WAITING -> OPEN -> WAITING, and from ACTIVE back to WAITING (MENU too). Test mode, off at power-on: DOWN held
 * 3 s turns it on or off (read from the input feature's down(), since key() only reports a hold at 500 ms; UP+DOWN
 * together scan as no key: one keypad row). With it on, UP / DOWN pick FIRE / TEST and * held 3 s fires a test page;
 * off, only FIRE and no test page.
 * Every tone heard is logged on the cable with its frequency (SERIAL feature), and in OPEN and ACTIVE each carrier, on
 * and off with its length: a missed page then shows whether the watch was held on the other channel. */
#include "app/apps.h"
#if APP_PAGER_ENABLE
#include <stddef.h>
#include "app/app.h"
#include "app/keys.h"
#include "app/input.h"
#include "app/light.h"
#include "app/serial.h"
#include "driver/bk4819.h"
#include "driver/st7735s.h"
#include "module/feature.h"
#include "platform/jl_sdk/fmrx.h"
#include "radio/dualwatch.h"
#include "radio/radio.h"
#include "store/name.h"
#include "ui/helper.h"
#include "ui/screen_main.h"
#include "ui/status.h"
#include "ui/theme.h"

/* REG_51: CxCSS on, CTCSS mode, auto bandwidths, TX gain 0x40; bit 10 the divide-by-four */
#define R51_CTC1         0x9340u
#define R51_DIV4         0x0400u
#define DIRECT_MAX_DHZ   2900u         /* above this CTC1 gets a quarter of the tone */
#define TOL_HUNDREDTHS   105u          /* +/- 1.05 % */

#define SEL_THRESHOLD    130u          /* REG_24 <14:7>, as the DTMF decoder; not tuned */
#define SEL_DETECT       (1u << 12)

/* Quik-Call II reed group 3 A tones (decoys) and the group 3/6 B tones; coefficients round(128 cos(2 pi f / ~8434)).
 * Every tone is load-bearing: the decoys are what make the wanted bin selective. Do not trim. */
static const uint16_t SEL_DHZ[] = { 10069, 10347, 10924, 11225, 11534, 11852, 12178, 12514, 12858, 13212, 13576, 13950,
                                    14334 };
static const uint8_t SEL_COEF[] = { 94, 92, 88, 86, 84, 81, 79, 76, 74, 71, 68, 65, 62 };
#define SEL_N ((uint8_t)sizeof SEL_COEF)

/* The radio's own REG_09 table (BK4819_Init, stock order), put back on the way out so DTMF decoding works again. */
static const uint16_t REG09_STOCK[16] = { 0x006F, 0x106B, 0x2067, 0x3062, 0x4050, 0x5047, 0x603A, 0x702C,
                                          0x8041, 0x9037, 0xA025, 0xB017, 0xC0E4, 0xD0CB, 0xE0B5, 0xF09F };

/* Two pages of two frequencies each; the receiver hops between a page's two while it waits for a tone A, and parks on
 * the one that matched. FIRE is the fire channels on A and B, TEST the same two tone pairs on MURS 1 and MURS 2, which
 * the bench may transmit on (Ln FIRE's tone B goes to SelCall, Ga FIRE's both to CTC1). Receive only on all four. */
/* The wake-up, one pattern per pair so the ear tells them apart: each step a beep of BEEP_ON_MS (REST a silent step),
 * BEEP_GAP_MS apart. LN: low-high four times. GA: high-high-low three times. */
#define BEEP_LO     800u
#define BEEP_HI     1400u
#define REST        0u
#define END         0xFFFFu
static const uint16_t BEEP_LN[] = { BEEP_LO, BEEP_HI, BEEP_LO, BEEP_HI, BEEP_LO, BEEP_HI, BEEP_LO, BEEP_HI, END };
static const uint16_t BEEP_GA[] = { BEEP_HI, BEEP_HI, BEEP_LO, REST, BEEP_HI, BEEP_HI, BEEP_LO, REST,
                                    BEEP_HI, BEEP_HI, BEEP_LO, END };

typedef struct { uint32_t freq; uint16_t a, b; const char *name; const uint16_t *beep; } Pair_t;
static const Pair_t PAGES[2][2] = {
	{ { 15916500u, 10924u, 12514u, "LINCOLN FIRE", BEEP_LN },   /* 1092.4 (QC2 189) + 1251.4 (194, SelCall) */
	  { 15140000u, 10632u,  7268u, "GASTON FIRE", BEEP_GA } },  /* 1063.2 (162) + 726.8 (155), inferred from the grid */
	{ { 15182000u, 10924u, 12514u, "MURS1 LINCOLN", BEEP_LN },  /* FIRE's pairs in FIRE's order, on frequencies we */
	  { 15188000u, 10632u,  7268u, "MURS2 GASTON", BEEP_GA } }, /* may transmit on: a TEST page is a FIRE page */
};
static const char *const PAGE_NAME[2] = { "FIRE", "TEST" };
static const char *const PAGE_SUB[2]  = { "LN / GA FIRE", "MURS1 / MURS2" };

#define POLL_MS     250u            /* parked on one frequency (tone B) */
#define DWELL_MS    375u            /* hopping: this long on each; tests/pager_hop_host.py picked it (1 s tone A) */
#define SETTLE_MS   200u            /* then polled every HOP_POLL_MS from here to the hop: REG_68 settles in ~200 ms */
#define HOP_POLL_MS 50u 
#define SEL_MS      500u
#define B_WINDOW_MS 4500u              /* tone A is caught part way through 1 s, tone B runs 3 s */
#define B_AFTER_A_MS 3500u             /* SelCall's window, from the end of tone A: tone B runs 3 s */
#define A_GONE_POLLS 2u                /* REG_68 off tone A this many polls in a row (HOP_POLL_MS apart) = A ended */
#define CAR_GONE_MS  1000u             /* a carrier logged off once gone this long (the squelch flickers) */
#define BEEP_ON_MS  70u
#define BEEP_GAP_MS 30u
#define PCM_HZ      8000u              /* FMRX_PcmPut's rate */
#define PCM_ROOM    512u               /* FMRX_PcmPut's queue */
#define TONE_AMP    30000              /* full scale, square: the loudest the DAC gives */
#define REMIND_MS     15000u           /* the alert again this often ... */
#define REMIND_FOR_MS 600000u          /* ... for 10 min after the page, while not acknowledged */
#define STROBE_MS     500u             /* the flashlight: on STROBE_ON_MS each STROBE_MS while the reminders run */
#define STROBE_ON_MS  100u
#define HIST_N        4u               /* pages remembered (RAM: kept while the radio is on) */
#define HIST_MAGIC    0x50414745u      /* the app's RAM is not cleared at power-on */

enum { S_OPEN, S_LISTEN_A, S_LISTEN_B, S_BEEPING, S_ALERT };   /* OPEN; WAITING = LISTEN_A/B; ACTIVE = BEEPING/ALERT */

static const Pair_t          *s_pair;  /* the frequency tuned */
static const Pair_t          *s_paged; /* the pair of the last page: its beeps and name while ACTIVE */
static const SerialFeature_t *s_se;
static const InputFeature_t  *s_in;   /* held keys, for the 3 s holds; 0: no holds (nor test mode) */
static const LightFeature_t  *s_li;   /* the flashlight, for the strobe; 0: no strobe */
static uint8_t  s_state, s_bin, s_beeps, s_tag, s_page, s_side, s_a_gone;
static bool     s_sel_armed, s_redraw, s_probing, s_vfo_lent, s_keep_rx_only, s_from_open, s_test, s_hold_done;
static bool     s_from_alert, s_car;  /* tone B heard for from ACTIVE (back there on no B); a carrier logged on */
static bool     s_ring, s_pcm, s_lamp, s_view, s_full; /* the alert pattern playing; on the app's PCM; flashlight on; 0's list */
static uint16_t s_tone_left, s_tone_step, s_tone_ph;   /* samples of this beep still to queue, phase step and phase */
static uint32_t s_paged_at, s_remind_at;
static uint8_t  s_age_shown;           /* the age on screen (age()'s code), redrawn when it changes */
/* the last pages, newest first: when (uptime ms) and which (PAGES index, page * 2 + side) */
static uint32_t s_hist_magic, s_hist_at[HIST_N];
static uint8_t  s_hist_n, s_hist_pair[HIST_N];

static void ring_start(void);
static void ring_stop(void);
static void lamp(bool on);
static void hist_add(void);
static uint8_t  s_hold_key = KEY_INVALID;
static uint32_t s_hold_at;
#define HOLD_MS 3000u                  /* DOWN: test mode on / off; * (test mode only): a test page */
static uint16_t s_meas;                /* last reading, 0.1 Hz (logged) */
static uint16_t s_keep_tone;           /* gVfo as it was before the alert lent it the paged frequency */
static uint32_t s_keep_freq;
static uint32_t s_next, s_hop_at, s_sel_next, s_b_until, s_beep_at, s_tuned_at, s_car_at, s_car_seen;

static void log_line(const char *t)
{
	uint16_t n = 0;

	if (!s_se)
		return;
	while (t[n])
		n++;
	(void)s_se->write((const uint8_t *)t, n);
}

/* "PAGER armed FIRE" and the like: the page's name from PAGE_NAME, not four whole strings (bytes, for the 2 units) */
static void log_mode(const char *what)
{
	log_line(what);
	log_line(PAGE_NAME[s_page]);
	log_line("\n");
}

static char *put_u(char *o, uint32_t v)
{
	return APPS_PutInt(o, (int)v);
}

static char *put_s(char *o, const char *s)
{
	while (*s)
		*o++ = *s++;
	return o;
}

static char *put_hex(char *o, uint16_t v)
{
	for (int i = 12; i >= 0; i -= 4)
		*o++ = "0123456789ABCDEF"[(v >> i) & 15u];
	return o;
}

static char *put_dhz(char *o, uint16_t d)
{
	o = put_u(o, d / 10u);
	*o++ = '.';
	*o++ = (char)('0' + d % 10u);
	return o;
}

static bool matches(uint16_t meas, uint16_t want)
{
	uint32_t off;

	if (!meas || !want)
		return false;
	off = meas > want ? (uint32_t)(meas - want) : (uint32_t)(want - meas);
	return off * 10000u <= (uint32_t)want * TOL_HUNDREDTHS;
}

static uint8_t sel_bin(uint16_t dhz)
{
	for (uint8_t i = 0; i < SEL_N; i++)
		if (SEL_DHZ[i] == dhz)
			return i;
	return 0xFFu;
}

/* Aim CTC1 at a tone; the counter reads whatever is there, the aim only picks the divider. */
static void aim(uint16_t dhz)
{
	bool div4 = dhz > DIRECT_MAX_DHZ;
	uint32_t ctc = div4 ? (dhz + 2u) / 4u : dhz;

	BK4819_WriteRegister(BK4819_REG_51, (uint16_t)(R51_CTC1 | (div4 ? R51_DIV4 : 0u)));
	BK4819_WriteRegister(BK4819_REG_07, (uint16_t)((ctc * 206489u + 50000u) / 100000u));   /* mode CTC1 = 0 */
}

/* REG_68 to 0.1 Hz, from one read (two reads may disagree: the flag from one, a zero from the other) */
static uint16_t to_dhz(uint16_t raw)
{
	uint32_t d;

	if (raw & 0x8000u)
		return 0;
	d = ((uint32_t)(raw & 0x1FFFu) * 100000u + 103244u) / 206489u;
	if (BK4819_ReadRegister(BK4819_REG_51) & R51_DIV4)
		d *= 4u;
	return d > 0xFFFFu ? 0xFFFFu : (uint16_t)d;
}

static void sel_arm(void)
{
	BK4819_WriteRegister(BK4819_REG_24, (uint16_t)(0x8000u | SEL_THRESHOLD << 7 | 0x40u | 0x20u | (SEL_N - 1u)));
	s_sel_armed = true;
}

static void sel_load(void)
{
	BK4819_WriteRegister(BK4819_REG_21, 0x06D8);
	for (uint8_t i = 0; i < SEL_N; i++)
		BK4819_WriteRegister(BK4819_REG_09, (uint16_t)((uint16_t)i << 12 | SEL_COEF[i]));
	BK4819_WriteRegister(BK4819_REG_24, 0);
	s_sel_armed = false;
}

/* gVfo back as it was, after an alert lent it the paged frequency for the voice */
static void vfo_back(void)
{
	if (!s_vfo_lent)
		return;
	gVfo.freq = s_keep_freq;
	gVfo.rx_tone = s_keep_tone;
	gVfo.rx_only = s_keep_rx_only;
	s_vfo_lent = false;
}

/* gVfo lent a page frequency for the radio's own squelch; RADIO_Apply'd by the caller (or by RADIO_ProbeEnd) */
static void vfo_lend(uint32_t f)
{
	if (!s_vfo_lent) {
		s_keep_freq = gVfo.freq;
		s_keep_tone = gVfo.rx_tone;
		s_keep_rx_only = gVfo.rx_only;
		s_vfo_lent = true;
	}
	gVfo.freq = f;
	gVfo.rx_tone = 0;                  /* carrier squelch: a page's voice has no tone of ours */
	gVfo.rx_only = true;               /* a fire frequency: never a transmitter here, whatever the build */
}

/* The chip's detectors back to the radio's: the stock coefficient table, SelCall off. */
static void detectors_off(void)
{
	BK4819_WriteRegister(BK4819_REG_24, 0);
	s_sel_armed = false;
	for (unsigned i = 0; i < 16; i++)
		BK4819_WriteRegister(BK4819_REG_09, REG09_STOCK[i]);
}

static void log_freq(const char *what, uint32_t f)
{
	char b[40], *o = b;

	o = put_s(o, "PAGER ");
	o = put_s(o, what);
	*o++ = ' ';
	o = put_u(o, f);
	*o++ = '\n';
	*o = 0;
	log_line(b);
}

/* Tune one side of the page and aim CTC1 at its tone A. The receiver stays on and muted (RADIO_ProbeRssi leaves
 * REG_51/REG_07 alone; aim() sets them again anyway, since the two sides have different tone A). */
static void tune(uint8_t side)
{
	s_side = side;
	s_pair = &PAGES[s_page][side];
	s_bin = sel_bin(s_pair->b);
	(void)RADIO_ProbeRssi(s_pair->freq, 0);
	aim(s_pair->a);
	s_next = gAppsUptimeMs + SETTLE_MS;
	s_hop_at = gAppsUptimeMs + DWELL_MS;
}

/* Hold the receiver, muted, hopping between the page's two frequencies, the detectors set up for tone A. */
static void arm(void)
{
	if (!s_test)
		s_page = 0;                    /* TEST only in test mode */
	ring_stop();                       /* acknowledged (MENU, =): no more alert, no strobe */
	lamp(false);
	vfo_back();
	if (!s_probing) {
		RADIO_ProbeBegin();
		s_probing = true;
	}
	RADIO_ProbeListen(PAGES[s_page][0].freq);   /* the filter and the receiver on ... */
	RADIO_ProbeListen(0);                       /* ... and the speaker off again, the receiver left running */
	sel_load();
	s_state = S_LISTEN_A;
	s_from_open = s_from_alert = false;
	s_meas = 0;
	s_tag = 0;
	tune(0);
	s_redraw = true;
	log_mode("PAGER armed ");
}

/* Give the chip back to the radio: RADIO_Apply (via ProbeEnd) on gVfo. */
static void release(void)
{
	detectors_off();
	if (s_probing)
		RADIO_ProbeEnd();
	s_probing = false;
}

/* OPEN side: the radio's own receive on it, the squelch deciding; DW_SETTLE_MS before its carrier counts */
static void car_end(void);

static void open_tune(uint8_t side)
{
	car_end();
	s_side = side;
	s_pair = &PAGES[s_page][side];
	vfo_lend(s_pair->freq);
	RADIO_Apply();                     /* REG_51 = 0 (no receive tone): CTC1 aimed again below */
	aim(s_pair->a);
	s_tuned_at = gAppsUptimeMs;
	s_next = gAppsUptimeMs + SETTLE_MS;
	s_hop_at = gAppsUptimeMs + DWELL_MS;   /* WAITING's dwell: a 1 s tone A spans one whole dwell per side */
}

/* = from WAITING: no decoding, a plain dual watch on the page's two frequencies with the speaker on */
static void open_mode(void)
{
	if (!s_test)
		s_page = 0;
	vfo_lend(PAGES[s_page][0].freq);   /* first, so RADIO_ProbeEnd's RADIO_Apply lands on the page */
	release();
	s_state = S_OPEN;
	s_from_open = s_from_alert = false;
	open_tune(0);
	log_mode("PAGER open ");
	s_redraw = true;
}

static void wait_b(void);
static void log_poll(const char *what, uint16_t raw, uint16_t meas, uint16_t want);

/* "PAGER car on f=15916500 rssi=190", "PAGER car off f=15916500 ms=4012": which side was held, and for how long */
static void log_car(bool on)
{
	char b[48], *o = b;

	o = put_s(o, on ? "PAGER car on f=" : "PAGER car off f=");
	o = put_u(o, s_pair->freq);
	o = put_s(o, on ? " rssi=" : " ms=");
	o = put_u(o, on ? BK4819_GetRSSI() : s_car_seen - s_car_at);
	*o++ = '\n';
	*o = 0;
	log_line(b);
}

static void car_end(void)
{
	if (!s_car)
		return;
	s_car = false;
	log_car(false);
}

/* OPEN, and ACTIVE once the wake-up has played: a dual watch on the page's two frequencies, still decoding. A carrier
 * holds the side until it has been gone DW_HANG_MS, as the radio's dual watch; tone A polled meanwhile. */
static void open_tick(void)
{
	uint32_t now = gAppsUptimeMs;

	if (now - s_tuned_at >= DW_SETTLE_MS && RADIO_Carrier()) {
		s_hop_at = now + DW_HANG_MS;
		s_car_seen = now;
		if (!s_car) {
			s_car = true;
			s_car_at = now;
			log_car(true);
		}
	} else if (s_car && now - s_car_seen >= CAR_GONE_MS)
		car_end();
	if ((int32_t)(now - s_next) >= 0) {
		uint16_t raw = BK4819_ReadRegister(BK4819_REG_68);
		uint16_t meas = to_dhz(raw);

		s_next = now + HOP_POLL_MS;
		if (matches(meas, s_pair->a)) {    /* tone A: the receiver back, muted, parked here for tone B */
			s_meas = meas;
			log_poll("openA", raw, meas, s_pair->a);
			car_end();
			if (s_ring)                /* a reminder playing: the probe mutes it anyway */
				ring_stop();
			s_from_alert = s_state == S_ALERT;   /* no B: back to ACTIVE, its reminders kept */
			RADIO_ProbeBegin();
			s_probing = true;
			RADIO_ProbeListen(s_pair->freq);
			RADIO_ProbeListen(0);
			sel_load();
			tune(s_side);
			s_from_open = true;
			wait_b();
			return;
		}
		if (meas)                      /* any other tone: logged too, for the deviation and mis-decode count */
			log_poll("ctcO", raw, meas, s_pair->a);
	}
	if (!s_ring && (int32_t)(now - s_hop_at) >= 0)   /* the alert plays out on the side it started on */
		open_tune(s_side ^ 1u);
}

/* ACTIVE, or tone B listened for from it: the alert is still up (the strobe, the green screen, MENU to end it) */
static bool alerting(void)
{
	return s_state >= S_BEEPING || (s_state == S_LISTEN_B && s_from_alert);
}

/* ACTIVE's receive: the radio's own squelch on `side` of the page, the dual watch from there (open_tick) */
static void alert_watch(uint8_t side)
{
	vfo_lend(PAGES[s_page][side].freq);   /* first, so RADIO_ProbeEnd's RADIO_Apply lands on it */
	release();
	s_state = S_ALERT;
	s_from_open = s_from_alert = false;
	open_tune(side);
	s_redraw = true;
}

static void page(char tag)
{
	char b[48], *o = b;

	s_tag = (uint8_t)tag;
	s_state = S_BEEPING;
	s_paged = s_pair;
	s_from_alert = false;
	s_view = false;
	s_full = true;                     /* off the list, if it was up */
	s_paged_at = gAppsUptimeMs;
	if (tag != 'T')
		hist_add();                    /* a test page is not a page */
	ring_start();
	o = put_s(o, "PAGER ALERT ");
	*o++ = tag;
	*o++ = ' ';
	o = put_dhz(o, s_meas);
	*o++ = ' ';
	o = put_u(o, s_pair->freq);
	*o++ = '\n';
	*o = 0;
	log_line(b);
	APP_Notify();                      /* the screen on, the green LED */
	s_redraw = true;
}

static void log_poll(const char *what, uint16_t raw, uint16_t meas, uint16_t want)
{
	char b[96], *o = b;

	o = put_s(o, "PAGER ");
	o = put_s(o, what);
	o = put_s(o, " f=");
	o = put_u(o, s_pair->freq);
	o = put_s(o, " reg=");
	o = put_hex(o, raw);
	o = put_s(o, " meas=");
	o = put_dhz(o, meas);
	o = put_s(o, " want=");
	o = put_dhz(o, want);
	o = put_s(o, " rssi=");
	o = put_u(o, BK4819_GetRSSI());
	o = put_s(o, " r51=");          /* both read back: shows whether anything walked over our setup */
	o = put_hex(o, BK4819_ReadRegister(BK4819_REG_51));
	o = put_s(o, " r24=");
	o = put_hex(o, BK4819_ReadRegister(BK4819_REG_24));
	*o++ = '\n';
	*o = 0;
	log_line(b);
}

static void poll_sel(void)
{
	uint16_t r;
	uint8_t bin;

	if (!s_sel_armed) {
		sel_arm();
		return;                        /* nothing to read yet */
	}
	r = BK4819_ReadRegister(BK4819_REG_0B);
	BK4819_WriteRegister(BK4819_REG_24, 0);   /* disabled until the next slice: only that clears the latch */
	s_sel_armed = false;
	bin = (uint8_t)(r >> 8 & 15u);
	if (!(r & SEL_DETECT) || bin >= SEL_N) {
		log_poll("selB", r, 0, s_pair->b);
		return;
	}
	s_meas = SEL_DHZ[bin];
	s_tag = bin == s_bin ? 'B' : '?';
	log_poll("selB", r, s_meas, s_pair->b);
	if (bin == s_bin)
		page('B');
}

/* tone A matched on s_pair (tuned, probing): park here for tone B */
static void wait_b(void)
{
	s_tag = 'A';
	s_state = S_LISTEN_B;              /* parked here from now: no more hops until the B window ends */
	s_redraw = true;
	s_b_until = gAppsUptimeMs + B_WINDOW_MS;
	if (s_bin != 0xFFu) {              /* tone B is the SelCall block's: armed once tone A has ended */
		s_a_gone = 0;
		/* not before tune()'s SETTLE_MS: a retune restarts the counter, which reads bit 15 meanwhile, and two such
		 * polls 50 ms apart "ended" tone A while it played; SelCall armed under it held the decoy (11 of 15 OPEN pages
		 * on 1092.4 lost, 2026-12-16/17) */
		if ((int32_t)(s_next - gAppsUptimeMs) < (int32_t)HOP_POLL_MS)
			s_next = gAppsUptimeMs + HOP_POLL_MS;
		s_sel_armed = false;
	} else
		aim(s_pair->b);
}

static void poll_ctc(void)
{
	uint16_t raw = BK4819_ReadRegister(BK4819_REG_68);
	uint16_t meas = to_dhz(raw);
	uint16_t want = s_state == S_LISTEN_B ? s_pair->b : s_pair->a;

	/* hopping, only a tone is worth a line (twenty polls a second); parked, every poll */
	if (meas || s_state == S_LISTEN_B)
		log_poll(s_state == S_LISTEN_B ? "ctcB" : "ctcA", raw, meas, want);
	if (!meas)
		return;
	s_meas = meas;
	if (!matches(meas, want)) {
		s_tag = '?';
		return;
	}
	if (s_state == S_LISTEN_A && s_pair->b) {
		wait_b();
		return;
	}
	page(s_state == S_LISTEN_A ? 'A' : 'B');
}

/* Parked for a SelCall tone B: CTC1 stays aimed at tone A until it stops reading it, then SelCall gets the B window. */
static void poll_a_gone(void)
{
	uint16_t raw = BK4819_ReadRegister(BK4819_REG_68);
	uint16_t meas = to_dhz(raw);

	if (matches(meas, s_pair->a)) {
		s_a_gone = 0;
		return;
	}
	if (++s_a_gone < A_GONE_POLLS)
		return;
	log_poll("endA", raw, meas, s_pair->a);
	s_sel_next = gAppsUptimeMs;
	s_b_until = gAppsUptimeMs + B_AFTER_A_MS;
}

static void listen_tick(void)
{
	if (s_state == S_LISTEN_B && (int32_t)(gAppsUptimeMs - s_b_until) >= 0) {
		log_line("PAGER no B\n");
		BK4819_WriteRegister(BK4819_REG_24, 0);
		s_sel_armed = false;
		if (s_from_alert) {            /* another station's page heard in ACTIVE: ACTIVE again, on that side */
			alert_watch(s_side);
			return;
		}
		if (s_from_open) {             /* caught in OPEN: back to listening there */
			open_mode();
			return;
		}
		s_state = S_LISTEN_A;
		s_redraw = true;
		tune(s_side ^ 1u);             /* hopping again, the other side first: this one just had 4.5 s */
		return;
	}
	if (s_state == S_LISTEN_B && s_bin != 0xFFu && s_a_gone < A_GONE_POLLS) {
		if ((int32_t)(gAppsUptimeMs - s_next) >= 0) {
			s_next = gAppsUptimeMs + HOP_POLL_MS;
			poll_a_gone();
		}
		return;
	}
	if (s_state == S_LISTEN_B && s_bin != 0xFFu) {
		if ((int32_t)(gAppsUptimeMs - s_sel_next) >= 0) {
			s_sel_next = gAppsUptimeMs + SEL_MS;
			poll_sel();
		}
		return;
	}
	if ((int32_t)(gAppsUptimeMs - s_next) >= 0) {   /* polled first: the last poll of a dwell is at the hop */
		s_next = gAppsUptimeMs + (s_state == S_LISTEN_A ? HOP_POLL_MS : POLL_MS);
		poll_ctc();
	}
	if (s_state == S_LISTEN_A && (int32_t)(gAppsUptimeMs - s_hop_at) >= 0)
		tune(s_side ^ 1u);
}

/* The flashlight on or off (only on a change: the light feature writes a pin) */
static void lamp(bool on)
{
	if (s_li && on != s_lamp)
		s_li->flashlight(on);
	s_lamp = on;
}

/* Queue the beep's square wave as the PCM queue makes room: 70 ms is 560 samples, the queue 512. */
static void tone_fill(void)
{
	int16_t b[32];

	while (s_tone_left) {
		uint32_t room = PCM_ROOM - FMRX_PcmQueued(), n = s_tone_left < 32u ? s_tone_left : 32u;

		if (room < n)
			return;
		for (uint32_t i = 0; i < n; i++) {
			b[i] = (int16_t)(s_tone_ph & 0x8000u ? -TONE_AMP : TONE_AMP);
			s_tone_ph = (uint16_t)(s_tone_ph + s_tone_step);
		}
		(void)FMRX_PcmPut(b, n);
		s_tone_left = (uint16_t)(s_tone_left - n);
	}
}

static void ring_start(void)
{
	s_ring = true;
	s_beeps = 0;
	s_beep_at = gAppsUptimeMs;
	s_tone_left = 0;
	s_pcm = FMRX_PcmStart();           /* false: no DAC for the app now; RADIO_Beep's quieter beeps instead */
}

static void ring_stop(void)
{
	if (s_pcm)
		FMRX_PcmStop();
	s_pcm = s_ring = false;
	s_tone_left = 0;
}

/* The alert pattern, from the tick with timestamps (no waits). True once it has played out. */
static bool ring_tick(void)
{
	uint16_t hz;

	if (s_pcm)
		tone_fill();
	if ((int32_t)(gAppsUptimeMs - s_beep_at) < 0)
		return false;
	hz = s_paged->beep[s_beeps];
	if (hz == END) {
		if (s_pcm && FMRX_PcmQueued())
			return false;              /* the last beep still playing */
		ring_stop();
		return true;
	}
	if (hz != REST) {
		if (s_pcm) {
			s_tone_step = (uint16_t)((uint32_t)hz * 65536u / PCM_HZ);
			s_tone_left = (uint16_t)(BEEP_ON_MS * PCM_HZ / 1000u);
			tone_fill();
		} else
			RADIO_Beep(hz, BEEP_ON_MS);
	}
	s_beeps++;
	s_beep_at = gAppsUptimeMs + BEEP_ON_MS + BEEP_GAP_MS;
	return false;
}

/* The wake-up, then the radio's own squelch for the voice, on the frequency that was paged first: gVfo is lent the
 * page's frequencies until MENU re-arms. ACTIVE keeps decoding both (another page alerts again): deaf until MENU, it
 * lost 4 pages in 3 h after one alert (2026-12-18). */
static void beep_tick(void)
{
	if (!ring_tick())
		return;
	alert_watch((uint8_t)(s_paged - PAGES[s_page]));
	s_remind_at = gAppsUptimeMs + REMIND_MS;
	log_freq("audio open", s_paged->freq);
}

/* ACTIVE: the alert again every REMIND_MS for REMIND_FOR_MS, never over a carrier (that one is skipped), and the
 * flashlight strobing until then. */
static void alert_tick(void)
{
	uint32_t now = gAppsUptimeMs;
	bool reminding = now - s_paged_at < REMIND_FOR_MS;

	if (s_ring) {
		(void)ring_tick();
		return;
	}
	if (!reminding || (int32_t)(now - s_remind_at) < 0)
		return;
	s_remind_at = now + REMIND_MS;
	if (RADIO_Carrier()) {             /* dispatch talking: not over the voice */
		log_line("PAGER remind skip\n");
		return;
	}
	log_line("PAGER remind\n");
	APP_Notify();                      /* the screen on again */
	ring_start();
}

/* The page history in RAM that survives an app's close, not a power-off: cleared when it does not look like ours. */
static void hist_check(void)
{
	if (s_hist_magic != HIST_MAGIC || s_hist_n > HIST_N) {
		s_hist_magic = HIST_MAGIC;
		s_hist_n = 0;
	}
}

static void hist_add(void)
{
	hist_check();
	for (uint8_t i = HIST_N - 1u; i; i--) {
		s_hist_at[i] = s_hist_at[i - 1u];
		s_hist_pair[i] = s_hist_pair[i - 1u];
	}
	s_hist_at[0] = gAppsUptimeMs;
	s_hist_pair[0] = (uint8_t)(s_pair - &PAGES[0][0]);
	if (s_hist_n < HIST_N)
		s_hist_n++;
}

/* "NOW", "14M", "3H", "2D" (three characters at most) for an age in ms; returns a code that changes with the text */
static uint8_t age(char *o, uint32_t ms)
{
	uint32_t m = ms / 60000u;
	char u = 'M';

	if (!m) {
		put_s(o, "NOW")[0] = 0;
		return 0;
	}
	if (m >= 60u) {
		m /= 60u;
		u = 'H';
		if (m >= 48u) {
			m /= 24u;
			u = 'D';
		}
	}
	o = put_u(o, m);
	*o++ = u;
	*o = 0;
	return (uint8_t)(m * 3u + (u == 'H') + (u == 'D') * 2u);
}

/* x for `n` characters at `scale`, centred */
static uint8_t centre(const char *t, uint8_t scale)
{
	uint8_t n = 0;

	while (t[n])
		n++;
	return (uint8_t)((LCD_WIDTH - n * 6u * scale) / 2u);
}

/* The radio's number, bottom right: the digits that end its name ("BAOFENG01" -> #01, hosttools/uv5rm_id.py sets
 * it), so a radio on the bench matches its backup folder. Nothing when the name ends in a letter. */
static void draw_id(void)
{
	const char *p = gRadioName, *d = p;

	for (; *p; p++)
		if (*p < '0' || *p > '9')
			d = p + 1;
	if (*d) {
		uint8_t x = (uint8_t)(LCD_WIDTH - 6u * (unsigned)(p - d));
		UI_PrintString(d, x, 116, COLOR_DIM, COLOR_BG, 1);
		UI_PrintString("#", (uint8_t)(x - 6u), 116, COLOR_DIM, COLOR_BG, 1);
	}
}

/* FIRE or TEST large, the two channels under it (ACTIVE: the paged one alone), the mode in its colour, = at the bottom.
 * WAITING grey, OPEN blue, ACTIVE green; UP / DOWN switch the page. */
static void draw(bool full)
{
	bool active = alerting();
	bool open = s_state == S_OPEN || (s_state == S_LISTEN_B && s_from_open);
	uint16_t col = active ? COLOR_RX : open ? COLOR_ACCENT : COLOR_DIM;
	const char *sub = active ? s_paged->name : PAGE_SUB[s_page];
	const char *mode = active ? "ACTIVE" : open ? "OPEN" : "WAITING";
	bool tm = s_test && !(s_tag == 'T' && active) && s_state != S_LISTEN_B;   /* the note is TEST MODE, in yellow */
	const char *note = s_tag == 'T' && active ? "* TEST PAGE" : s_state == S_LISTEN_B ? "TONE A HEARD"
	                   : tm ? "TEST MODE" : "";
	char t[24], a[8], *o = t;

	if (s_view) {                      /* 0: the last pages, newest first */
		if (full) {
			ST7735S_FillRect(0, 0, LCD_WIDTH, LCD_HEIGHT, COLOR_BG);
			UI_TitleBar("LAST PAGES", "");
			UI_PrintString("0 BACK", centre("0 BACK", 1), 116, COLOR_DIM, COLOR_BG, 1);
		}
		hist_check();
		if (!s_hist_n)
			UI_PrintString("NO PAGES YET", centre("NO PAGES YET", 1), 40, COLOR_DIM, COLOR_BG, 1);
		for (uint8_t i = 0; i < s_hist_n; i++) {
			uint8_t y = (uint8_t)(24u + i * 20u), n = age(a, gAppsUptimeMs - s_hist_at[i]);

			if (!i)
				s_age_shown = n;
			UI_PrintString((&PAGES[0][0])[s_hist_pair[i] & 3u].name, 2, y, COLOR_TEXT, COLOR_BG, 1);
			ST7735S_FillRect(LCD_WIDTH - 6u * 7u, y, 6u * 7u, 8, COLOR_BG);
			o = put_s(t, a);
			if (n)
				o = put_s(o, " AGO");
			*o = 0;
			UI_PrintString(t, (uint8_t)(LCD_WIDTH - 2u - 6u * (unsigned)(o - t)), y, COLOR_DIM, COLOR_BG, 1);
		}
		return;
	}
	/* no other note: ACTIVE says how long ago the page was, WAITING and OPEN the last page and its age */
	hist_check();
	if (!*note && (active || s_hist_n)) {
		uint8_t n = age(a, gAppsUptimeMs - (active ? s_paged_at : s_hist_at[0]));

		s_age_shown = n;
		o = put_s(t, active ? "PAGED" : (&PAGES[0][0])[s_hist_pair[0] & 3u].name);
		*o++ = ' ';
		o = put_s(o, a);
		if (n)
			o = put_s(o, " AGO");
		*o = 0;
		note = t;
	}

	if (full) {
		ST7735S_FillRect(0, 0, LCD_WIDTH, LCD_HEIGHT, COLOR_BG);
		UI_TitleBar("PAGER", "RX ONLY");
		UI_PrintString("= WAITING/OPEN", centre("= WAITING/OPEN", 1), 116, COLOR_DIM, COLOR_BG, 1);
		draw_id();
	}
	UI_PrintString(PAGE_NAME[s_page], centre(PAGE_NAME[s_page], 4), 24, col, COLOR_BG, 4);
	ST7735S_FillRect(0, 62, LCD_WIDTH, 8, COLOR_BG);
	UI_PrintString(sub, centre(sub, 1), 62, COLOR_TEXT, COLOR_BG, 1);
	ST7735S_FillRect(0, 78, LCD_WIDTH, 16, COLOR_BG);
	UI_PrintString(mode, centre(mode, 2), 78, col, COLOR_BG, 2);
	ST7735S_FillRect(0, 100, LCD_WIDTH, 8, COLOR_BG);
	UI_PrintString(note, centre(note, 1), 100, tm ? COLOR_WARN : COLOR_DIM, COLOR_BG, 1);
}

static void enter(void)
{
	const SerialFeature_t *f = (const SerialFeature_t *)SYS_Feature(SYS_FEATURE_SERIAL, SERIAL_FEATURE_REV);
	const uint16_t need = (uint16_t)(offsetof(SerialFeature_t, release) + sizeof(f->release));

	const InputFeature_t *in = (const InputFeature_t *)SYS_Feature(SYS_FEATURE_INPUT, INPUT_FEATURE_REV);

	s_se = f && f->size >= need && f->claim() ? f : 0;
	s_in = in && in->size >= (uint16_t)(offsetof(InputFeature_t, down) + sizeof(in->down)) ? in : 0;
	s_li = (const LightFeature_t *)SYS_Feature(SYS_FEATURE_LIGHT, LIGHT_FEATURE_REV);
	if (s_li && s_li->size < (uint16_t)(offsetof(LightFeature_t, flashlight) + sizeof(s_li->flashlight)))
		s_li = 0;
	s_lamp = s_ring = s_pcm = s_view = false;
	s_test = false;                    /* field use: FIRE only until DOWN is held */
	s_hold_key = KEY_INVALID;
	s_probing = false;
	s_vfo_lent = false;
	if (s_page > 1)
		s_page = 0;                    /* FIRE at power-on; kept while the app's RAM is */
	arm();
	s_redraw = true;
}

static void leave(void)
{
	ring_stop();
	lamp(false);
	release();
	if (s_vfo_lent) {                  /* left OPEN or ACTIVE: the radio back on its own frequency */
		vfo_back();
		RADIO_Apply();
	}
	s_state = S_OPEN;
	if (s_se)
		s_se->release();
	s_se = 0;
}

static AppsResult_t key(KEY_Code_t k)
{
	if (k == KEY_0 || (k == KEY_ACT_EXIT && s_view)) {   /* the last pages on and off */
		s_view = k == KEY_0 && !s_view;
		s_full = true;
		return APPS_STAY;
	}
	if (k == KEY_ACT_EXIT)
		return PAGER_ONLY || LAUNCHER ? APPS_STAY : APPS_EXIT;   /* left only through the app list (MENU 3 s) */
	if (k == KEY_EQUALS) {             /* WAITING -> OPEN -> WAITING; ACTIVE -> WAITING, as MENU */
		if ((s_state == S_LISTEN_A || s_state == S_LISTEN_B) && !alerting())
			open_mode();
		else {
			if (s_state == S_BEEPING)
				detectors_off();
			arm();
		}
		return APPS_STAY;
	}
	if (s_test && (k == KEY_ACT_UP || k == KEY_ACT_DOWN) && !alerting()) {
		uint8_t want = k == KEY_ACT_DOWN;   /* UP FIRE, DOWN TEST */
		if (want != s_page) {
			s_page = want;
			if (s_state == S_OPEN)
				open_mode();
			else
				arm();
		}
		return APPS_STAY;
	}
	if (k == KEY_MENU && alerting()) {
		if (s_state == S_BEEPING)
			detectors_off();
		log_line("PAGER ack\n");
		arm();
	}
	return APPS_STAY;
}

/* A 3 s hold of DOWN (test mode on / off) or * (a test page, test mode only), once per hold. */
static void hold_act(uint8_t k)
{
	if (k == KEY_DOWN) {
		s_test = !s_test;
		log_line(s_test ? "PAGER test on\n" : "PAGER test off\n");
		RADIO_Beep(s_test ? BEEP_HI : BEEP_LO, 150u);
		if (!s_test && s_page && !alerting()) {
			if (s_state == S_OPEN)
				open_mode();           /* back to FIRE (s_page = 0 there) */
			else
				arm();
		}
		s_redraw = true;
	} else if (s_test && (s_state == S_LISTEN_A || s_state == S_LISTEN_B || s_state == S_OPEN)) {
		s_meas = 0;                    /* a test page: the beeps and the audio handover, no RF needed */
		page('T');
	}
}

static void hold_tick(void)
{
	uint32_t d = s_in ? s_in->down() : 0;
	uint8_t k = d & INPUT_BIT(KEY_DOWN) ? KEY_DOWN : d & INPUT_BIT(KEY_STAR) ? KEY_STAR : KEY_INVALID;

	if (k != s_hold_key) {
		s_hold_key = k;
		s_hold_at = gAppsUptimeMs;
		s_hold_done = false;
	} else if (k != KEY_INVALID && !s_hold_done && gAppsUptimeMs - s_hold_at >= HOLD_MS) {
		s_hold_done = true;
		hold_act(k);
	}
}

static AppsResult_t tick(bool full)
{
	hold_tick();
	if (s_state == S_LISTEN_A || s_state == S_LISTEN_B)
		listen_tick();
	else if (s_state == S_OPEN)
		open_tick();
	else if (s_state == S_BEEPING)
		beep_tick();
	else {
		alert_tick();
		open_tick();
	}
	if (alerting()) {                  /* the flashlight strobes while the alert repeats */
		uint32_t d = gAppsUptimeMs - s_paged_at;
		lamp(d < REMIND_FOR_MS && d % STROBE_MS < STROBE_ON_MS);
	}
	hist_check();
	if (alerting() || s_hist_n) {      /* an age on screen: redrawn when its text changes */
		char a[8];
		if (age(a, gAppsUptimeMs - (alerting() && !s_view ? s_paged_at : s_hist_at[0])) != s_age_shown)
			s_redraw = true;
	}
	if (full || s_full || s_redraw) {
		draw(full || s_full);
		s_redraw = s_full = false;
	}
	return APPS_STAY;
}

static bool own_rx(void) { return true; }   /* the receiver is ours: dual watch and calls wait */

/* Pager only and app list builds: PTT stays here (ptt_stays) and is refused with a beep (no transmitter, or no grant). */
const AppDef_t APP_PAGER = { "PAGER", enter, key, tick, leave, false, PAGER_ONLY || LAUNCHER,
	"TWO-TONE PAGER\n=  WAITING/OPEN\n0  LAST PAGES\nDOWN 3S TEST MODE\n* 3S    TEST PAGE", own_rx };
#endif
