/* Open-UV5R-Mini (fork): EMERGENCY, listen-only channels (repeaters and calling frequencies) with a scan, and a PIN that
 * allows transmit on them. Its channels and PIN come from a local file that is never committed (features.mk
 * EMERGENCY_CONF, tools/mkemerg.py); without one the app is left out of the build.
 *
 * Receive only until the PIN is entered: the channel is rx_only, so PTT is refused with a beep (ptt_stays: the app stays
 * open). The system grants TXG_ANY (radio/txlock.h) while this app is open, so the right PIN only has to clear
 * rx_only; leaving locks it again. Three wrong PINs lock the prompt for a minute,
 * kept in the app's data so leaving and coming back does not reset it.
 *
 * Scan: = turns it on or off. It hops the channels in the scan list every 250 ms (700 ms on a carrier, for its tone to
 * open the squelch), stops on a signal (squelch and tone open) and goes on 3 s after it ends. * held 2 s adds or removes the channel shown. The scan list, the channel and
 * whether it scans are kept in the app's own flash (app/appdata.h).
 *
 * Keys: UP / DOWN the next channel (stops the scan), = scan, * held 2 s scan list, 0 held 3 s PIN (# held is the key lock), EXIT back.
 * In the PIN prompt: 0-9 the digits, MENU checks, EXIT cancels. */
#include "app/apps.h"
#if APP_EMERG_ENABLE
#include <stddef.h>
#include "app/app.h"
#include "app/appdata.h"
#include "app/input.h"
#include "app/keys.h"
#include "driver/crypt.h"
#include "driver/st7735s.h"
#include "module/feature.h"
#include "radio/radio.h"
#include "radio/tones.h"
#include "store/calib.h"
#include "ui/helper.h"
#include "ui/screen_main.h"
#include "ui/status.h"
#include "ui/theme.h"

typedef struct { uint32_t rx, tx; uint16_t tone; const char *name; } EmCh_t;   /* 10 Hz; radio/tones.h encoding */
#include "emerg_conf.h"

#define DWELL_MS   250u
#define RESUME_MS  3000u
#define CARRIER_MS 700u                  /* a carrier whose tone has not opened the squelch yet */
#define SCAN_HOLD  2000u
#define PIN_HOLD   3000u
#define PIN_MAX    8u
#define LOCKOUT_MS 60000u

typedef struct { uint32_t mask, lock; uint8_t ch, scan, tries, pad; } Saved_t;   /* lock: gAppsUptimeMs it ends, 0 none */

static const InputFeature_t   *s_in;
static const StorageFeature_t *s_st;
static Vfo_t    s_keep;
static Saved_t  s_sv;
static uint32_t s_hold_at;
static uint16_t s_ms;
static uint8_t  s_hold_key, s_shown, s_pin_n;
static bool     s_hold_done, s_unlocked, s_pin, s_dirty, s_redraw, s_full, s_heard;
static char     s_digits[PIN_MAX];

static char *put(char *o, const char *t) { while (*t) *o++ = *t++; *o = 0; return o; }

static void save_soon(void) { s_dirty = true; }

static void save_tick(void)
{
	if (s_dirty && s_st && s_st->save(0, &s_sv, sizeof s_sv))   /* refused within APPDATA_GAP_MS: again next tick */
		s_dirty = false;
}

static void tune(int ch)
{
	const EmCh_t *c;

	s_sv.ch = (uint8_t)((ch + EMERG_N) % EMERG_N);
	c = &EMERG_CH[s_sv.ch];
	gVfo.freq = c->rx;
	gVfo.tx_freq = c->tx == c->rx ? 0 : c->tx;
	gVfo.rx_tone = gVfo.tx_tone = c->tone;
	gVfo.narrow = false;
	gVfo.power = POWER_HIGH;
	gVfo.mod = MOD_FM;
	gVfo.rx_only = !s_unlocked;
	gVfo.ptt_id = 0;
	RADIO_Apply();
	s_ms = 0;
	s_redraw = true;
}

static bool in_scan(uint8_t ch) { return (s_sv.mask >> ch & 1u) != 0; }

/* the next channel in the scan list after the one shown; the one shown if it is the only one */
static void scan_next(void)
{
	for (int i = 1; i <= EMERG_N; i++) {
		int ch = (s_sv.ch + i) % EMERG_N;
		if (in_scan((uint8_t)ch)) {
			tune(ch);
			return;
		}
	}
}

/* s centred across the screen at y, 6 x 8 px a character times scale; only the margins are cleared, so no flicker */
static void center(const char *s, uint8_t y, uint16_t fg, uint8_t scale)
{
	uint8_t n = 0, w, x, h = (uint8_t)(8u * scale);

	while (s[n])
		n++;
	w = (uint8_t)(6u * scale * n);
	x = (uint8_t)((LCD_WIDTH - w + scale) / 2u);
	if (x)
		ST7735S_FillRect(0, y, x, h, COLOR_BG);
	UI_PrintString(s, x, y, fg, COLOR_BG, scale);
	if (x + w < LCD_WIDTH)
		ST7735S_FillRect((uint8_t)(x + w), y, (uint8_t)(LCD_WIDTH - x - w), h, COLOR_BG);
}

static void draw(bool full)
{
	const EmCh_t *c = &EMERG_CH[s_sv.ch];
	uint8_t st = RADIO_State();
	char b[22], *o;

	if (full) {
		ST7735S_FillRect(0, 0, LCD_WIDTH, LCD_HEIGHT, COLOR_BG);
		UI_TitleBar("EMERGENCY", "");
	}
	if (s_pin) {
		UI_PrintPadded("ENTER PIN", 2, 30, COLOR_WARN, COLOR_BG, 21);
		for (o = b; o < b + s_pin_n; o++)
			*o = '*';
		*o = 0;
		UI_PrintString("        ", 2, 50, COLOR_TEXT, COLOR_BG, 2);
		UI_PrintString(b, 2, 50, COLOR_TEXT, COLOR_BG, 2);
		UI_PrintPadded("MENU OK   EXIT CANCEL", 0, 116, COLOR_DIM, COLOR_BG, 21);
		return;
	}
	/* CHANNEL n, the name (green receiving, red transmitting), LISTEN ONLY or TX UNLOCKED, centred; SCANNING or the
	 * PIN lockout at the bottom only while they last */
	o = APPS_PutInt(put(b, "CHANNEL "), s_sv.ch + 1);
	*o = 0;
	center(b, 20, COLOR_DIM, 2);
	{
		const char *nm = c->name;
		uint16_t col = st == RADIO_RX_OPEN ? COLOR_RX : st == RADIO_TX ? COLOR_TX : COLOR_TEXT;
		uint8_t n = 0;
		while (nm[n])
			n++;
		if (n <= 10)
			center(nm, 50, col, 2);
		else {                           /* 11-12 characters: small, in the same 16 px band */
			ST7735S_FillRect(0, 50, LCD_WIDTH, 4, COLOR_BG);
			center(nm, 54, col, 1);
			ST7735S_FillRect(0, 62, LCD_WIDTH, 4, COLOR_BG);
		}
	}
	center(s_unlocked ? "TX UNLOCKED" : "LISTEN ONLY", 82, s_unlocked ? COLOR_TX : COLOR_DIM, 1);
	center(s_sv.lock ? "PIN LOCKED 1 MIN" : s_sv.scan ? "SCANNING" : "", 108, s_sv.lock ? COLOR_WARN : COLOR_ACCENT, 1);
	s_shown = st;
}

static void pin_check(void)
{
	uint8_t h[32], d = 0;

	CRYPT_Sha256(h, (const uint8_t *)"UV5RM-EMERG:", 12u, (const uint8_t *)s_digits, s_pin_n);
	for (unsigned i = 0; i < 32u; i++)
		d |= (uint8_t)(h[i] ^ EMERG_PIN_HASH[i]);
	if (d == 0 && s_pin_n) {
		s_unlocked = true;
		s_sv.tries = 0;
		save_soon();
		tune(s_sv.ch);                   /* not rx_only any more */
		RADIO_Beep(1200, 150);
	} else {
		RADIO_Beep(400, 300);
		if (++s_sv.tries >= 3u) {
			s_sv.tries = 0;
			s_sv.lock = gAppsUptimeMs + LOCKOUT_MS;
			if (!s_sv.lock)
				s_sv.lock = 1;
		}
		save_soon();                     /* tries and the lock outlast leaving the app */
	}
	for (unsigned i = 0; i < PIN_MAX; i++)
		s_digits[i] = 0;
	s_pin_n = 0;
	s_pin = false;
	s_full = true;
}

static void hold_act(uint8_t k)
{
	if (k == KEY_STAR && !s_pin) {
		s_sv.mask ^= 1u << s_sv.ch;
		save_soon();
		RADIO_Beep(in_scan(s_sv.ch) ? 1000 : 600, 100);
	} else if (k == KEY_0 && !s_pin && !s_unlocked && !s_sv.lock) {
		s_sv.scan = 0;                   /* the channel stays while the PIN is typed */
		s_pin = true;
		s_pin_n = 0;
		s_full = true;
		RADIO_Beep(800, 100);
	}
	s_redraw = true;
}

static void hold_tick(void)
{
	uint32_t d = s_in ? s_in->down() : 0;
	uint8_t k = d & INPUT_BIT(KEY_STAR) ? KEY_STAR : d & INPUT_BIT(KEY_0) ? KEY_0 : KEY_INVALID;

	if (k != s_hold_key) {
		s_hold_key = k;
		s_hold_at = gAppsUptimeMs;
		s_hold_done = false;
	} else if (k != KEY_INVALID && !s_hold_done && gAppsUptimeMs - s_hold_at >= (k == KEY_STAR ? SCAN_HOLD : PIN_HOLD)) {
		s_hold_done = true;
		hold_act(k);
	}
}

static void enter(void)
{
	const InputFeature_t *in = (const InputFeature_t *)SYS_Feature(SYS_FEATURE_INPUT, INPUT_FEATURE_REV);

	s_in = in && in->size >= (uint16_t)(offsetof(InputFeature_t, down) + sizeof(in->down)) ? in : 0;
	s_st = (const StorageFeature_t *)SYS_Feature(SYS_FEATURE_STORE, APPDATA_FEATURE_REV);
	if (!s_st || s_st->load(0, &s_sv, sizeof s_sv) != sizeof s_sv || s_sv.ch >= EMERG_N) {
		s_sv.mask = EMERG_SCAN0;
		s_sv.ch = 0;
		s_sv.scan = 0;
		s_sv.tries = 0;
		s_sv.lock = 0;
	}
	if (s_sv.lock && (int32_t)(s_sv.lock - gAppsUptimeMs) > (int32_t)LOCKOUT_MS)
		s_sv.lock = 0;                   /* from before a power-on (the uptime started again): over */
	s_unlocked = s_pin = s_dirty = s_hold_done = s_heard = false;
	s_full = true;
	s_pin_n = 0;
	s_hold_key = KEY_INVALID;
	s_keep = gVfo;
	APP_HoldSaves(true);
	tune(s_sv.ch);
}

static void leave(void)
{
	if (s_dirty && s_st)
		s_st->save(0, &s_sv, sizeof s_sv);
	s_unlocked = false;
	gVfo = s_keep;
	RADIO_Apply();
	APP_HoldSaves(false);
}

static AppsResult_t key(KEY_Code_t k)
{
	int d = KEY_Digit(k);

	if (s_pin) {
		if (k == KEY_ACT_EXIT) {
			s_pin = false;
			s_pin_n = 0;
			s_full = true;
		} else if (k == KEY_ACT_MENU)
			pin_check();
		else if (d >= 0 && d <= 9 && s_pin_n < PIN_MAX)
			s_digits[s_pin_n++] = (char)('0' + d);
		s_redraw = true;
		return APPS_STAY;
	}
	if (k == KEY_ACT_EXIT)
		return APPS_EXIT;
	if (k == KEY_EQUALS) {
		s_sv.scan = !s_sv.scan;
		save_soon();
		if (s_sv.scan && !in_scan(s_sv.ch))
			scan_next();
	} else if (k == KEY_ACT_UP || k == KEY_ACT_DOWN) {
		if (s_sv.scan) {
			s_sv.scan = 0;
			save_soon();
		}
		tune(s_sv.ch + (k == KEY_ACT_UP ? 1 : -1));
		save_soon();
	}
	s_redraw = true;
	return APPS_STAY;
}

static AppsResult_t tick(bool full)
{
	uint8_t st = RADIO_State();

	hold_tick();
	save_tick();
	if (s_sv.lock && (int32_t)(gAppsUptimeMs - s_sv.lock) >= 0) {
		s_sv.lock = 0;
		save_soon();
		s_redraw = true;
	}
	if (s_sv.scan && !s_pin) {
		if (st != RADIO_RX) {            /* a signal, or our own transmission: stay, and wait RESUME_MS after it */
			s_ms = 0;
			s_heard = true;
		} else if ((s_ms = (uint16_t)(s_ms + APP_TICK_MS)) >= (s_heard ? RESUME_MS : RADIO_Carrier() ? CARRIER_MS : DWELL_MS)
		           && s_sv.mask) {
			s_heard = false;
			scan_next();
		}
	}
	if (s_shown != st && !s_pin)
		s_redraw = true;
	if (full || s_full || s_redraw) {
		draw(full || s_full);
		s_redraw = s_full = false;
	}
	return APPS_STAY;
}

static bool own_rx(void) { return true; }   /* the receiver is ours: dual watch waits */

const AppDef_t APP_EMERG = { "EMERGENCY", enter, key, tick, leave, false, true,
	"EMERGENCY CHANNELS\nUP/DN   CHANNEL\n=       SCAN ON/OFF\n* 2S    SCAN LIST\n0 3S    PIN: TX\nEXIT    LEAVE", own_rx };
#endif
