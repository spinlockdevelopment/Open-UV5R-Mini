/* Open-UV5R-Mini (fork): RADIO, the 9 local channels of the Crouse channel list: MURS 1-3, GMRS 4-6, FRS 7-9, receive
 * and transmit. Opens on channel 1.
 *
 * Transmit: PTT keys on the channel shown (ptt_stays). The system grants TXG_LOCAL (radio/txlock.h) while it is open, so
 * these channels transmit whatever the TX lock mode, with their power and bandwidth rules (MURS and FRS narrow and low
 * power). This radio is not type approved for MURS, GMRS or FRS (part 95): the operator's own limited testing.
 *
 * gVfo is lent to the channel, and given back as it was when the app leaves; nothing is saved meanwhile.
 *
 * Keys: 1-9 a channel, UP / DOWN the next one, EXIT back. */
#include "app/apps.h"
#if APP_RADIO_ENABLE
#include "app/app.h"
#include "app/keys.h"
#include "driver/st7735s.h"
#include "radio/radio.h"
#include "store/calib.h"
#include "ui/helper.h"
#include "ui/screen_main.h"
#include "ui/status.h"
#include "ui/theme.h"

#define NCH 9
typedef struct { uint32_t f; const char *name; uint8_t wide; } Ch_t;   /* 10 Hz; wide: GMRS main, high power */
static const Ch_t CH[NCH] = {
	{ 15182000u, "MURS 1", 0 }, { 15188000u, "MURS 2", 0 }, { 15194000u, "MURS 3", 0 },
	{ 46263750u, "GMRS 4", 1 }, { 46266250u, "GMRS 5", 1 }, { 46268750u, "GMRS 6", 1 },
	{ 46271250u, "FRS 7", 0 },  { 46756250u, "FRS 8", 0 },  { 46758750u, "FRS 9", 0 },
};

static Vfo_t   s_keep;
static uint8_t s_ch, s_shown;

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

/* CHANNEL, the number (blue; green receiving, red transmitting) and the channel's name, centred */
static void draw(bool full)
{
	char b[2];
	uint8_t st = RADIO_State();

	if (full) {
		ST7735S_FillRect(0, 0, LCD_WIDTH, LCD_HEIGHT, COLOR_BG);
		UI_TitleBar("RADIO", "");
		center("CHANNEL", 20, COLOR_DIM, 2);
	}
	b[0] = (char)('1' + s_ch);
	b[1] = 0;
	center(b, 42, st == RADIO_TX ? COLOR_TX : st == RADIO_RX_OPEN ? COLOR_RX : COLOR_ACCENT, 6);
	center(CH[s_ch].name, 98, COLOR_TEXT, 2);
	s_shown = st;
}

static void tune(int ch)
{
	s_ch = (uint8_t)((ch + NCH) % NCH);
	gVfo.freq = CH[s_ch].f;
	gVfo.tx_freq = 0;
	gVfo.rx_tone = gVfo.tx_tone = 0;
	gVfo.narrow = !CH[s_ch].wide;
	gVfo.power = CH[s_ch].wide ? POWER_HIGH : POWER_LOW;
	gVfo.mod = MOD_FM;
	gVfo.rx_only = false;
	gVfo.ptt_id = 0;
	RADIO_Apply();
}

static void enter(void)
{
	s_keep = gVfo;
	APP_HoldSaves(true);
	tune(0);
}

static void leave(void)
{
	gVfo = s_keep;
	RADIO_Apply();
	APP_HoldSaves(false);
}

static AppsResult_t key(KEY_Code_t k)
{
	int d = KEY_Digit(k);

	if (k == KEY_ACT_EXIT)
		return APPS_EXIT;
	if (d >= 1 && d <= NCH)
		tune(d - 1);
	else if (k == KEY_ACT_UP)
		tune(s_ch + 1);
	else if (k == KEY_ACT_DOWN)
		tune(s_ch - 1);
	draw(false);
	return APPS_STAY;
}

static AppsResult_t tick(bool full)
{
	if (full || RADIO_State() != s_shown)
		draw(full);
	return APPS_STAY;
}

static bool own_rx(void) { return true; }   /* the receiver is on our channel: dual watch waits */

const AppDef_t APP_RADIO = { "RADIO", enter, key, tick, leave, false, true,
	"LOCAL CHANNELS\n1-9     CHANNEL\nUP/DN   NEXT ONE\nPTT     TRANSMIT\nEXIT    LEAVE", own_rx };
#endif
