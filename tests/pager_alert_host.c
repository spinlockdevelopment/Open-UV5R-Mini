/* PAGER (src/app/pager.c, included whole so its state can be read) on the PC: a Ga FIRE page from stand-in CTC1
 * readings, then the alert's rules (operator, 2026-12-16): the pattern again every 15 s for 10 min, none over a
 * carrier, the flashlight strobing meanwhile, MENU ending it; the last pages kept newest first, a test page not; the
 * ages on screen; the key beeps (RADIO_Beep); MENU or = to OPEN; no redraw storm. Screens as PPMs. Run by tests/pager_alert_host.py. */
#include <stdio.h>
#include <string.h>
#include "driver/st7735s.h"
#include "driver/bk4819.h"
#include "app/apps.h"
#include "app/app.h"
#include "app/light.h"
#include "app/serial.h"
#include "module/feature.h"
#include "radio/radio.h"

/* ---- the stand-in radio ---- */
static uint32_t now_ms, tuned, tx_freq, tx_a_until, tx_b_until, notify_n, lamp_on_n, beep_n, beep_bad, fills;
static uint32_t carrier_from, carrier_to;
static uint16_t tx_a, tx_b;
static bool     lamp_is;
static unsigned bad;

uint32_t gAppsUptimeMs;
uint16_t gAppTickMs = 10;
Vfo_t    gVfo;
char     gRadioName[16] = "BAOFENG02";

static uint16_t tone_now(void)
{
	if (tuned != tx_freq)
		return 0;
	return now_ms < tx_a_until ? tx_a : now_ms < tx_b_until ? tx_b : 0;
}

static uint16_t reg51;                     /* bit 10: CTC1 counts a quarter of the tone (pager.c's R51_DIV4) */
static uint32_t ctc_restart;               /* REG_07 written (a retune or an aim): the counter starts again */
#define CTC_SETTLE_MS 150u                 /* it reads bit 15 (no tone) this long, whatever is on air */

/* SelCall as the FD6818 did on air (agents-bk4819.md, 2026-12-06): armed while tone A plays, the block latches tone
 * A's decoy bin and holds it for 4 s, through a disable; armed once tone A has ended, it reads tone B. */
static bool     sel_armed;
static uint8_t  sel_latched = 0xFFu;
static uint32_t sel_decoy_until;
static unsigned sel_decoy_n;               /* times the block was armed while tone A played */

static uint8_t bin_of(uint16_t dhz);

static uint16_t tone_now(void);
static uint16_t reg68(void)
{
	uint32_t t;

	if (now_ms - ctc_restart < CTC_SETTLE_MS || !(t = tone_now()))
		return 0x8000u;
	if (reg51 & 0x0400u)
		t = (t + 2u) / 4u;
	return (uint16_t)((t * 206489u + 50000u) / 100000u & 0x1FFFu);
}

static uint16_t reg0b(void)
{
	uint8_t b;

	if (!sel_armed)
		return 0;
	if (now_ms < sel_decoy_until)
		return (uint16_t)(1u << 12 | (uint16_t)sel_latched << 8);
	if (sel_latched == 0xFFu && (b = bin_of(tone_now())) != 0xFFu)
		sel_latched = b;
	return sel_latched == 0xFFu ? 0 : (uint16_t)(1u << 12 | (uint16_t)sel_latched << 8);
}

uint16_t BK4819_ReadRegister(uint8_t r)
{
	return r == BK4819_REG_51 ? reg51 : r == BK4819_REG_68 ? reg68() : r == BK4819_REG_0B ? reg0b() : 0;
}
void BK4819_WriteRegister(uint8_t r, uint16_t v)
{
	if (r == BK4819_REG_51)
		reg51 = v;
	if (r == BK4819_REG_07)
		ctc_restart = now_ms;
	if (r == BK4819_REG_24) {
		bool arm = (v & 0x8000u) != 0;
		uint16_t t = tone_now();

		if (arm && !sel_armed && now_ms >= sel_decoy_until) {
			sel_latched = 0xFFu;
			if (t && now_ms < tx_a_until && bin_of(t) != 0xFFu) {   /* armed under tone A: the decoy */
				sel_latched = bin_of(t);
				sel_decoy_until = now_ms + 4000u;
				sel_decoy_n++;
			}
		}
		sel_armed = arm;
	}
}
uint16_t BK4819_GetRSSI(void) { return 100; }
uint16_t RADIO_ProbeRssi(uint32_t f, uint16_t m) { (void)m; tuned = f; return 0; }
void     RADIO_ProbeBegin(void) {}
void     RADIO_ProbeEnd(void) { tuned = gVfo.freq; }
void     RADIO_ProbeListen(uint32_t f) { if (f) tuned = f; }
void     RADIO_Apply(void) { tuned = gVfo.freq; }
bool     RADIO_Carrier(void)                    /* dispatch's window, or a page on the frequency tuned */
{
	return (now_ms >= carrier_from && now_ms < carrier_to) || (tuned == tx_freq && now_ms < tx_b_until);
}
void     RADIO_Beep(uint16_t hz, uint16_t ms) { beep_n++; beep_bad += (hz != 800u && hz != 1400u) || ms != 70u; }
void     APP_Notify(void) { notify_n++; }
char    *APPS_PutInt(char *o, int v)
{
	char t[12];
	int n = 0;
	do t[n++] = (char)('0' + v % 10); while (v /= 10);
	while (n) *o++ = t[--n];
	return o;
}

static void flashlight(bool on) { lamp_on_n += on && !lamp_is; lamp_is = on; }
static void nolight(bool on) { (void)on; }
static void noled(bool r, bool g) { (void)r; (void)g; }
static const LightFeature_t LIGHT = { sizeof(LightFeature_t), LIGHT_FEATURE_REV, flashlight, nolight, noled };

/* the cable log, kept as text: the tests look for lines in it */
static char     logbuf[1 << 20];
static size_t   logn;
static bool     se_claim(void) { return true; }
static uint16_t se_read(uint8_t *o, uint16_t m) { (void)o; (void)m; return 0; }
static uint16_t se_write(const uint8_t *d, uint16_t n)
{
	if (logn + n < sizeof logbuf - 1u) {
		memcpy(logbuf + logn, d, n);
		logn += n;
		logbuf[logn] = 0;
	}
	return n;
}
static void se_release(void) {}
static const SerialFeature_t SERIAL = { sizeof(SerialFeature_t), SERIAL_FEATURE_REV, se_claim, se_read, se_write,
                                        se_release };
const void *SYS_Feature(uint16_t id, uint16_t rev)
{
	(void)rev;
	return id == SYS_FEATURE_LIGHT ? (const void *)&LIGHT : id == SYS_FEATURE_SERIAL ? (const void *)&SERIAL : 0;
}

/* lines of the log from `from` on that start with `what` */
static unsigned log_count(size_t from, const char *what)
{
	unsigned n = 0;
	size_t k = strlen(what);

	for (const char *p = logbuf + from; p && *p; p = strchr(p, '\n'), p = p ? p + 1 : 0)
		n += !strncmp(p, what, k);
	return n;
}

/* ---- the stand-in LCD ---- */
static uint16_t fb[LCD_HEIGHT][LCD_WIDTH];
static uint8_t wx, wy, ww, wh;
static unsigned wpos;

void ST7735S_SetWindow(uint8_t x, uint8_t y, uint8_t w, uint8_t h)
{
	if (!w || !h || x + w > LCD_WIDTH || y + h > LCD_HEIGHT) {
		bad++;
		printf("off screen: window %u,%u %ux%u\n", x, y, w, h);
	}
	wx = x; wy = y; ww = w; wh = h; wpos = 0;
}
void ST7735S_PushPixel(uint16_t c)
{
	unsigned x = wx + wpos % ww, y = wy + wpos / ww;
	if (x < LCD_WIDTH && y < LCD_HEIGHT)
		fb[y][x] = c;
	wpos++;
}
void ST7735S_End(void) {}
void ST7735S_FillRect(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t c)
{
	fills++;                               /* draw() clears before it prints: one or more fills a redraw */
	ST7735S_SetWindow(x, y, w, h);
	for (unsigned n = (unsigned)w * h; n; n--)
		ST7735S_PushPixel(c);
}

#include "../src/app/pager.c"

static uint8_t bin_of(uint16_t dhz)
{
	return dhz ? sel_bin(dhz) : 0xFFu;
}

static void dump(const char *dir, const char *name)
{
	char path[512];
	FILE *f;

	snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
	f = fopen(path, "wb");
	fprintf(f, "P6\n%d %d\n255\n", LCD_WIDTH, LCD_HEIGHT);
	for (int y = 0; y < LCD_HEIGHT; y++)
		for (int x = 0; x < LCD_WIDTH; x++) {
			uint16_t c = fb[y][x];
			unsigned char px[3] = { (unsigned char)((c >> 11) << 3), (unsigned char)(((c >> 5) & 63) << 2),
			                        (unsigned char)((c & 31) << 3) };
			fwrite(px, 1, 3, f);
		}
	fclose(f);
}

static void check(const char *what, int ok)
{
	printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	bad += !ok;
}

/* run the app for ms, 10 ms ticks */
static void run(uint32_t ms)
{
	for (uint32_t end = now_ms + ms; now_ms < end;) {
		now_ms += 10;
		gAppsUptimeMs = now_ms;
		APP_PAGER.tick(false);
	}
}

/* Ga FIRE's page on air from now: tone A 1 s, tone B 3 s */
static void ga_page(void)
{
	tx_freq = PAGES[0][1].freq;
	tx_a = PAGES[0][1].a;
	tx_b = PAGES[0][1].b;
	tx_a_until = now_ms + 1000u;
	tx_b_until = now_ms + 4000u;
}

/* a Lincoln page on Ln FIRE from now: tone A 1092.4 for 1 s, then tone B (SelCall) for 3 s */
static void ln_page(uint16_t b)
{
	tx_freq = PAGES[0][0].freq;
	tx_a = PAGES[0][0].a;
	tx_b = b;
	tx_a_until = now_ms + 1000u;
	tx_b_until = now_ms + 4000u;
}

static void until_paged(uint32_t ms)
{
	for (uint32_t end = now_ms + ms; now_ms < end && s_state != S_BEEPING;)
		run(10);
}

static int age_is(uint32_t ms, const char *want)
{
	char a[8];
	(void)age(a, ms);
	if (strcmp(a, want))
		printf("  age(%u) = %s, want %s\n", (unsigned)ms, a, want);
	return !strcmp(a, want);
}

int main(int argc, char **argv)
{
	const char *dir = argc > 1 ? argv[1] : ".";
	uint32_t starts, paged;

	check("age: under a minute is NOW", age_is(0, "NOW") && age_is(59999, "NOW"));
	check("age: minutes to 59", age_is(60000, "1M") && age_is(59u * 60000u + 59999u, "59M"));
	check("age: hours to 47", age_is(3600000u, "1H") && age_is(47u * 3600000u + 3599999u, "47H"));
	check("age: days from 48 h", age_is(48u * 3600000u, "2D") && age_is(49u * 86400000u, "49D"));

	memset(&s_hist_magic, 0xA5, sizeof s_hist_magic);   /* the app's RAM at power-on is not cleared */
	s_hist_n = 200;
	now_ms = gAppsUptimeMs = 1000;
	APP_PAGER.enter();
	APP_PAGER.tick(true);
	check("power-on: no pages remembered", (hist_check(), s_hist_n == 0));
	run(2000);
	check("WAITING before the page", s_state == S_LISTEN_A);
	dump(dir, "pager_waiting");

	ga_page();
	for (int i = 0; i < 600 && s_state < S_BEEPING; i++)
		run(10);
	check("Ga FIRE page heard", s_state == S_BEEPING && s_pair == &PAGES[0][1]);
	paged = now_ms;
	check("the page is remembered", s_hist_n == 1 && s_hist_pair[0] == 1);
	run(2000);
	check("ACTIVE after the wake-up: radio on the paged frequency", s_state == S_ALERT && gVfo.freq == PAGES[0][1].freq);
	check("the wake-up: Ga's 9 key beeps (RADIO_Beep), 70 ms each", beep_n == 9u && !beep_bad);
	dump(dir, "pager_active");

	/* dispatch talks 60-100 s after the page: the reminders in that window are skipped */
	carrier_from = paged + 60000u;
	carrier_to = paged + 100000u;
	starts = beep_n;
	fills = 0;
	run(600000u - (now_ms - paged) - 10u);
	{
		uint32_t n = (beep_n - starts) / 9u; /* due at ~16, 31, ... 586 s: 39, less the 3 under the carrier */
		printf("  reminders in 10 min: %u\n", (unsigned)n);
		check("a reminder every 15 s for 10 min, none over the carrier", n == 36u);
	}
	check("the flashlight strobed 2 a second", lamp_on_n >= 1190u && lamp_on_n <= 1200u);
	printf("  screen fills in 10 min ACTIVE: %u\n", (unsigned)fills);
	check("ACTIVE: redrawn only when the age changes (no flicker)", fills < 10u * 8u);
	starts = beep_n;
	run(180000u);
	check("no reminder after 10 min", beep_n == starts);
	check("no strobe after 10 min", !lamp_is);
	check("still ACTIVE: held until MENU", s_state == S_ALERT);
	dump(dir, "pager_active_13m");

	APP_PAGER.key(KEY_MENU);
	run(1000);
	check("MENU: acknowledged, OPEN on the page's channels", s_state == S_OPEN && !alerting() && !lamp_is);
	dump(dir, "pager_open_ack");
	APP_PAGER.key(KEY_MENU);
	run(1000);
	check("MENU again: WAITING, radio given back", s_state == S_LISTEN_A && !s_vfo_lent);
	dump(dir, "pager_waiting_last");

	/* a test page: the whole alert, but not remembered */
	s_test = true;
	hold_act(KEY_STAR);
	check("test page", s_state == S_BEEPING && s_tag == 'T');
	check("a test page is not remembered", s_hist_n == 1);
	run(500);
	check("the strobe runs on a test page", lamp_on_n > 1200u);
	fills = 0;
	run(60000);
	printf("  screen fills in 1 min of a test page: %u\n", (unsigned)fills);
	check("test page: no redraw every tick (2.6 flickered here)", fills < 30u);
	hold_act(KEY_STAR);
	run(300);
	APP_PAGER.key(KEY_EQUALS);
	check("= in the wake-up: lamp off, no more beeps, OPEN", !lamp_is && !s_ring && s_state == S_OPEN);
	APP_PAGER.key(KEY_EQUALS);
	check("= again: WAITING", s_state == S_LISTEN_A);
	/* a FIRE page with test mode on (every bench page on MURS): the note is TEST MODE, no age shown */
	ga_page();
	until_paged(6000u);
	fills = 0;
	run(60000);
	printf("  screen fills in 1 min ACTIVE, test mode on: %u\n", (unsigned)fills);
	check("ACTIVE in test mode: no redraw every tick (2.6 flickered here)", fills < 30u);
	APP_PAGER.key(KEY_MENU);
	APP_PAGER.key(KEY_MENU);
	s_test = false;
	APP_PAGER.key(KEY_EXIT);
	run(1000);

	for (int p = 0; p < 4; p++) {          /* four more pages: four kept, newest first */
		ga_page();
		for (int i = 0; i < 600 && s_state < S_BEEPING; i++)
			run(10);
		run(120000u);
		APP_PAGER.key(KEY_MENU);
		APP_PAGER.key(KEY_EQUALS);     /* OPEN -> WAITING */
		run(1000);
	}
	check("four pages kept", s_hist_n == HIST_N);
	check("newest first", s_hist_at[0] > s_hist_at[1] && s_hist_at[1] > s_hist_at[2] && s_hist_at[2] > s_hist_at[3]);
	APP_PAGER.key(KEY_0);
	APP_PAGER.tick(false);
	check("0: the list", s_view);
	dump(dir, "pager_last_pages");
	APP_PAGER.key(KEY_EXIT);
	APP_PAGER.tick(false);
	check("EXIT: off the list, still in PAGER", !s_view);
	APP_PAGER.key(KEY_0);
	ga_page();
	for (int i = 0; i < 600 && s_state < S_BEEPING; i++)
		run(10);
	check("a page takes the screen off the list", !s_view && s_state == S_BEEPING);
	APP_PAGER.key(KEY_MENU);
	APP_PAGER.key(KEY_EQUALS);
	run(5000);

	/* OPEN: tone A takes the receiver back for tone B. The retune restarts CTC1 (bit 15 for 150 ms); tone A must not
	 * "end" on that, or SelCall is armed under it and holds the decoy (2026-12-16/17: 11 of 15 pages lost). Every
	 * phase of the page against the dual watch's hops. */
	{
		unsigned alerts = 0, n = 16;
		size_t from = logn;

		for (unsigned k = 0; k < n; k++) {
			APP_PAGER.key(KEY_EQUALS);          /* WAITING -> OPEN */
			run(1000u + k * 47u);
			ln_page(12514u);                    /* Crouse: 1092.4 / 1251.4 */
			until_paged(6000u);
			alerts += s_state == S_BEEPING && s_paged == &PAGES[0][0];
			APP_PAGER.key(KEY_MENU);           /* -> OPEN */
			APP_PAGER.key(KEY_EQUALS);         /* -> WAITING */
			run(5000);
		}
		printf("  OPEN, Crouse: %u of %u alerted, SelCall armed under tone A %u times\n", alerts, n, sel_decoy_n);
		check("OPEN: every Crouse page alerts", alerts == n);
		check("OPEN: SelCall never armed while tone A plays", sel_decoy_n == 0);
		check("OPEN: tone A's end logged once a page", log_count(from, "PAGER endA") == n);
		check("OPEN: the page's carrier logged on and off",
		      log_count(from, "PAGER car on f=15916500") >= n && log_count(from, "PAGER car off f=15916500") >= n);
	}

	/* ACTIVE keeps listening on both channels: another station's 1092.4 page (no B for us) leaves the alert up, a page
	 * for us 7 min later alerts again, and one 3 h later too (2026-12-18: 4 pages lost while ACTIVE). */
	{
		uint32_t starts;
		uint8_t before;

		APP_PAGER.key(KEY_EQUALS);              /* OPEN */
		run(1000);
		ga_page();
		until_paged(6000u);
		check("OPEN: Ga FIRE page heard", s_state == S_BEEPING && s_paged == &PAGES[0][1]);
		paged = s_paged_at;
		run(30000);
		check("ACTIVE after the wake-up", s_state == S_ALERT);
		ln_page(13950u);                        /* East Lincoln: 1092.4 / 1395.0, not ours */
		run(1500);
		check("ACTIVE: another station's tone A heard", s_state == S_LISTEN_B && s_from_alert && alerting());
		dump(dir, "pager_active_tone_a");
		run(6000);
		check("ACTIVE: no B for us, the alert still up for Ga", s_state == S_ALERT && s_paged == &PAGES[0][1]
		      && s_paged_at == paged);
		starts = beep_n;
		run(20000);
		check("ACTIVE: the reminders go on", beep_n > starts);
		before = s_hist_n;
		run(7u * 60000u);
		ln_page(12514u);
		until_paged(6000u);
		check("ACTIVE 7 min on: Crouse's page alerts again", s_state == S_BEEPING && s_paged == &PAGES[0][0]
		      && s_hist_pair[0] == 0 && s_hist_n >= before);
		run(3u * 3600000u);
		check("3 h on, unacknowledged: still ACTIVE, reminders over", s_state == S_ALERT && !s_ring);
		paged = s_paged_at;
		ga_page();
		until_paged(6000u);
		check("ACTIVE 3 h on: Ga FIRE's page alerts again", s_state == S_BEEPING && s_paged == &PAGES[0][1]
		      && s_paged_at != paged);
		APP_PAGER.key(KEY_MENU);
		run(1000);
		check("MENU: OPEN", s_state == S_OPEN && !alerting());
	}
	APP_PAGER.leave();
	check("leave: lamp off, radio given back", !lamp_is && !s_vfo_lent);
	printf("%u failed\n", bad);
	return bad ? 1 : 0;
}
