/* Open-UV5R-Mini (fork): LAUNCH, the app list of a 3 s MENU hold (features.mk ENABLE_LAUNCHER, app.c launch_tick).
 * PAGER, RADIO, EMERGENCY and WEATHER first, numbered 1-4, then every other app in the radio (the external flash's too).
 *
 * Keys: UP / DOWN pick, MENU opens, 1-9 open that row at once, EXIT back. The app opens as TASK MANAGER's do: TASKS_Go,
 * then this one leaves. */
#include "app/apps.h"
#if APP_LAUNCH_ENABLE
#include "app/app.h"
#include "app/keys.h"
#include "app/taskman.h"
#include "driver/st7735s.h"
#include "module/loader.h"
#include "ui/helper.h"
#include "ui/status.h"
#include "ui/theme.h"

#define ROWS 9                            /* on the screen at once, 12 px apart */
static const uint8_t FIRST[] = { MOD_PAGER, MOD_RADIO, MOD_EMERG, MOD_WEATHER };

static uint8_t s_ord[MODULES_MAX];        /* MODULES_Row indexes, in list order */
static uint8_t s_n, s_sel, s_top;

static void add(int i)
{
	for (uint8_t k = 0; k < s_n; k++)
		if (s_ord[k] == i)
			return;
	s_ord[s_n++] = (uint8_t)i;
}

static void draw(bool full)
{
	ModRow_t r;
	char b[22];

	if (full) {
		ST7735S_FillRect(0, 0, LCD_WIDTH, LCD_HEIGHT, COLOR_BG);
		UI_TitleBar("APPS", "");
	}
	if (s_sel < s_top)
		s_top = s_sel;
	else if (s_sel >= s_top + ROWS)
		s_top = (uint8_t)(s_sel - ROWS + 1);
	for (uint8_t k = 0; k < ROWS; k++) {
		uint8_t i = (uint8_t)(s_top + k), c = 0;
		b[0] = 0;
		if (i < s_n && MODULES_Row(s_ord[i], &r)) {
			b[c++] = i < 9 ? (char)('1' + i) : ' ';
			b[c++] = ' ';
			for (const char *p = r.name; *p && c < 21; p++)
				b[c++] = *p;
			b[c] = 0;
		}
		UI_PrintPadded(b, 2, (uint8_t)(16 + 12 * k), i == s_sel ? COLOR_WARN : COLOR_TEXT, COLOR_BG, 21);
	}
}

static void enter(void)
{
	ModRow_t r;

	s_n = s_sel = s_top = 0;
	for (unsigned f = 0; f < sizeof FIRST; f++)
		for (int i = 0; MODULES_Row(i, &r); i++)
			if (r.id == FIRST[f] && !r.shelf)
				add(i);
	for (int i = 0; MODULES_Row(i, &r) && s_n < MODULES_MAX; i++)
		if (r.shelf || r.id != MOD_LAUNCH)
			add(i);
}

static void leave(void) {}

static AppsResult_t pick(uint8_t i)
{
	ModRow_t r;

	if (i >= s_n || !MODULES_Row(s_ord[i], &r))
		return APPS_STAY;
	TASKS_Go(r.def);
	return APPS_EXIT;
}

static AppsResult_t key(KEY_Code_t k)
{
	int d = KEY_Digit(k);

	if (k == KEY_ACT_EXIT)
		return APPS_EXIT;
	if (d >= 1 && d <= 9)
		return pick((uint8_t)(d - 1));
	if (k == KEY_ACT_MENU)
		return pick(s_sel);
	if (s_n && (k == KEY_ACT_UP || k == KEY_ACT_DOWN))
		s_sel = (uint8_t)((s_sel + s_n + (k == KEY_ACT_UP ? -1 : 1)) % s_n);
	draw(false);
	return APPS_STAY;
}

static AppsResult_t tick(bool full)
{
	if (full)
		draw(true);
	return APPS_STAY;
}

const AppDef_t APP_LAUNCH = { "APPS", enter, key, tick, leave, false, false,
	"APP LIST\nUP/DN   PICK\nMENU    OPEN\n1-9     OPEN THAT ONE\nEXIT    BACK", 0 };
#endif
