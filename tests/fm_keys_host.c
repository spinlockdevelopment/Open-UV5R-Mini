/* FM RADIO's keys on the PC (src/app/fmradio.c included whole): UP/DOWN tapped tunes 200 kHz when let go, UP/DOWN
 * held steps the volume on the system's repeats and does not tune; without the input feature UP/DOWN tune at once.
 * And WEATHER's (src/app/weather.c): key n is WXn. Run: python tests/fm_keys_host.py */
#include <stdio.h>
#include <string.h>
#include "app/apps.h"
#include "driver/st7735s.h"
#include "app/app.h"
#include "app/bcast.h"
#include "app/fmdiag.h"
#include "app/input.h"
#include "app/keys.h"
#include "driver/system.h"
#include "module/feature.h"
#include "platform/jl_sdk/fmrx.h"
#include "radio/radio.h"
#include "radio/rds.h"
#include "ui/screen_apps.h"

uint32_t gAppsUptimeMs;
uint16_t gAppTickMs = 10;
void (*gSystemIdle)(void);

static uint32_t tuned, down_mask;
static uint8_t  volume = 0xFF;
static unsigned bad;

uint32_t APP_FmKhz(void) { return 100700u; }
uint8_t  APP_FmVolume(void) { return 10; }
void     APP_SetFm(uint32_t khz, uint8_t vol) { (void)khz; (void)vol; }
char    *APPS_PutInt(char *o, int v) { return o + sprintf(o, "%d", v); }
void     BCAST_ClockCheck(void) {}
void     FMDIAG_Live(char d[3][22]) { (void)d; }
void     FMDIAG_Last(char d[3][22]) { (void)d; }
bool     FMDIAG_Open(uint32_t khz, uint32_t mode) { (void)mode; tuned = khz; return true; }
bool     FMRX_BeepPrepare(void) { return true; }
void     FMRX_Close(void) {}
int      FMRX_Rssi(void) { return 30; }
void     FMRX_SetVolume(uint8_t v) { volume = v; }
bool     FMRX_Stereo(void) { return false; }
void     FMRX_ToneFill(void) {}
bool     FMRX_TooFast(void) { return false; }
bool     FMRX_Tune(uint32_t khz) { tuned = khz; return false; }
void     RADIO_ProbeBegin(void) {}
void     RADIO_ProbeEnd(void) {}
bool     RDS_Poll(void) { return false; }
const RdsInfo_t *RDS_Info(void) { static RdsInfo_t i; return &i; }
const char *RDS_PtyName(uint8_t p) { (void)p; return ""; }
void     RDS_CallSign(uint16_t pi, char out[5]) { (void)pi; out[0] = 0; }
void     SYSTEM_SetTicksPerSec(uint32_t t) { (void)t; }
void     UI_FmDraw(const UiFm_t *f, bool full) { (void)f; (void)full; }
void     UI_RdsDraw(const UiRds_t *r, bool full) { (void)r; (void)full; }

void ST7735S_SetWindow(uint8_t x, uint8_t y, uint8_t w, uint8_t h) { (void)x; (void)y; (void)w; (void)h; }
void ST7735S_PushPixel(uint16_t c) { (void)c; }
void ST7735S_End(void) {}
void ST7735S_FillRect(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t c) { (void)x; (void)y; (void)w; (void)h; (void)c; }

static uint32_t in_down(void) { return down_mask; }
static const InputFeature_t INPUT = { sizeof(InputFeature_t), INPUT_FEATURE_REV, in_down, 0, 0, 0 };
static bool input_on = true;
const void *SYS_Feature(uint16_t id, uint16_t rev)
{
	(void)rev;
	return id == SYS_FEATURE_INPUT && input_on ? (const void *)&INPUT : 0;
}

#include "../src/app/fmradio.c"

/* weather.c's radio calls, then weather.c itself (its statics do not clash with fmradio.c's: renamed below) */
static uint32_t wx_freq;
void     RADIO_ProbeListen(uint32_t f) { if (f) wx_freq = f; }
uint16_t RADIO_ProbeLevel(void) { return 0; }
uint16_t RADIO_ProbeRssi(uint32_t f, uint16_t m) { (void)m; return f == 16240000u ? 200 : 100; }
void     SYSTEM_WatchdogClear(void) {}
char    *UI_FormatFreq(char *o, uint32_t f) { sprintf(o, "%u", (unsigned)f); return o; }
#define draw   wx_draw
#define tune   wx_tune
#define enter  wx_enter
#define leave  wx_leave
#define key    wx_key
#define tick   wx_tick
#define s_ms   wx_ms
#include "../src/app/weather.c"
#undef draw
#undef tune
#undef enter
#undef leave
#undef key
#undef tick
#undef s_ms

static void check(const char *what, int ok)
{
	printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	bad += !ok;
}

static void run(uint32_t ms)
{
	for (uint32_t end = gAppsUptimeMs + ms; gAppsUptimeMs < end;) {
		gAppsUptimeMs += 10;
		APP_FM.tick(false);
	}
}

/* the key as the system sends it: the press, then held: repeats every 100 ms from 0.5 s, then let go */
static void press(KEY_Code_t k, uint32_t ms)
{
	uint32_t t0 = gAppsUptimeMs;

	down_mask = INPUT_BIT(k);
	APP_FM.key(k);
	while (gAppsUptimeMs - t0 < ms) {
		run(10);
		uint32_t h = gAppsUptimeMs - t0;
		if (h >= 500u && h % 100u == 0u && h < ms)
			APP_FM.key(k);
	}
	down_mask = 0;
	run(20);
}

int main(void)
{
	gAppsUptimeMs = 1000;
	APP_FM.enter();
	run(20);                               /* the first tick starts the receiver */
	check("starts on the saved station at the saved volume", tuned == 100700u && volume == 10);

	press(KEY_ACT_UP, 150);
	check("UP tapped: 200 kHz up, volume kept", s_khz == 100900u && tuned == 100900u && volume == 10);
	press(KEY_ACT_DOWN, 150);
	check("DOWN tapped: 200 kHz down", s_khz == 100700u && tuned == 100700u);

	press(KEY_ACT_UP, 1000);               /* 5 repeats (500 .. 900 ms), one step: at 0.5 s */
	check("UP held 1 s: volume +1, no retune", volume == 11 && s_khz == 100700u && tuned == 100700u);
	press(KEY_ACT_UP, 3000);               /* steps at 0.5, 1.5, 2.5 s */
	check("UP held 3 s: one step a second (+3)", volume == 14 && s_khz == 100700u);
	press(KEY_ACT_UP, 3000);
	check("volume stops at 15", volume == 15);
	press(KEY_ACT_DOWN, 6000);             /* 0.5 .. 5.5 s: 6 steps */
	check("DOWN held 6 s: volume -6, no retune", volume == 9 && s_khz == 100700u);
	press(KEY_ACT_DOWN, 12000);
	check("volume stops at 0", volume == 0);
	check("the screen's volume follows", s_f.vol == 0);

	APP_FM.key(KEY_STAR);
	APP_FM.key(KEY_HASH);
	check("* and # no longer change the volume", volume == 0);

	APP_FM.leave();
	input_on = false;
	APP_FM.enter();
	run(20);
	down_mask = INPUT_BIT(KEY_ACT_UP);
	APP_FM.key(KEY_ACT_UP);
	check("no input feature: UP tunes on the press", s_khz == 100900u);
	down_mask = 0;
	run(20);
	check("... once", s_khz == 100900u);
	APP_FM.leave();

	/* WEATHER: key n is WXn */
	{
		static const uint32_t want[8] = { 0, 16255000u, 16240000u, 16247500u, 16242500u, 16245000u, 16250000u,
		                                   16252500u };
		static const KEY_Code_t digit[8] = { KEY_0, KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7 };
		int ok = 1;

		APP_WEATHER.enter();
		for (int n = 1; n <= 7; n++) {
			APP_WEATHER.key(digit[n]);
			ok &= wx_freq == want[n];
			if (wx_freq != want[n])
				printf("  key %d: %u, want WX%d %u\n", n, (unsigned)wx_freq, n, (unsigned)want[n]);
		}
		check("WEATHER: keys 1-7 are WX1-WX7", ok);
		APP_WEATHER.key(KEY_STAR);
		check("WEATHER: * picks the strongest (162.400, WX2)", wx_freq == 16240000u && s_ch == 1);
		APP_WEATHER.key(KEY_ACT_UP);
		check("WEATHER: UP from WX2 is WX3", wx_freq == 16247500u);
	}
	printf("%u failed\n", bad);
	return bad ? 1 : 0;
}
