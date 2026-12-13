/* Open-UV5R-Mini (fork): HELP, every app's keys and frequencies on the radio (features.mk ENABLE_APP_HELP).
 * The pages come from assets/help.txt through tools/mkhelp.py (gen/help_text.h), the same source as the printed
 * card, so the two never disagree; with EMERGENCY_CONF the EMERGENCY page lists its channels (never the PIN).
 *
 * List: UP / DOWN pick, MENU opens, 1-9 open that topic, EXIT leaves.
 * Topic: 11 lines a page, the page in the title bar; UP / DOWN turn the page, 1-9 another topic, EXIT the list. */
#include "app/apps.h"
#if APP_HELP_ENABLE
#include "app/keys.h"
#include "driver/st7735s.h"
#include "ui/helper.h"
#include "ui/status.h"
#include "ui/theme.h"
#include "help_text.h"

#define LIST_ROWS 9                       /* 12 px apart, from y 16 */
#define PAGE_LINES 11                     /* 9 px apart, from y 16 */
#define LIST 0xFFu

static uint8_t s_topic, s_sel, s_page;    /* the shared RAM: cleared on open, so LIST is set in enter() */

/* line `n` of `t` into b (21 characters at most); false past the end */
static bool line_of(const char *t, unsigned n, char b[22])
{
	unsigned c = 0;

	for (; n && *t; t++)
		if (*t == '\n')
			n--;
	if (n)
		return false;
	while (*t && *t != '\n' && c < 21u)
		b[c++] = *t++;
	b[c] = 0;
	return true;
}

static uint8_t pages(uint8_t i)
{
	unsigned n = 1;

	for (const char *t = HELP_TEXT[i]; *t; t++)
		n += *t == '\n';
	return (uint8_t)((n + PAGE_LINES - 1u) / PAGE_LINES);
}

static void draw(bool full)
{
	char b[22];

	if (s_topic == LIST) {
		if (full) {
			ST7735S_FillRect(0, 0, LCD_WIDTH, LCD_HEIGHT, COLOR_BG);
			UI_TitleBar("HELP", "");
		}
		for (uint8_t k = 0; k < HELP_TOPICS && k < LIST_ROWS; k++) {
			unsigned c = 0;
			b[c++] = (char)('1' + k);
			b[c++] = ' ';
			for (const char *p = HELP_NAME[k]; *p && c < 21u; p++)
				b[c++] = *p;
			b[c] = 0;
			UI_PrintPadded(b, 2, (uint8_t)(16 + 12 * k), k == s_sel ? COLOR_WARN : COLOR_TEXT, COLOR_BG, 21);
		}
		return;
	}
	b[0] = (char)('1' + s_page);
	b[1] = '/';
	b[2] = (char)('0' + pages(s_topic));
	b[3] = 0;
	ST7735S_FillRect(0, 0, LCD_WIDTH, LCD_HEIGHT, COLOR_BG);
	UI_TitleBar(HELP_NAME[s_topic], b);
	for (unsigned k = 0; k < PAGE_LINES; k++)
		if (line_of(HELP_TEXT[s_topic], s_page * PAGE_LINES + k, b))
			UI_PrintString(b, 2, (uint8_t)(16 + 9 * k), COLOR_TEXT, COLOR_BG, 1);
	UI_PrintString("UP/DN PAGE  EXIT LIST", 2, 118, COLOR_DIM, COLOR_BG, 1);
}

static void open_topic(uint8_t i)
{
	s_topic = i;
	s_sel = i;
	s_page = 0;
	draw(true);
}

static void enter(void)
{
	s_topic = LIST;
	s_sel = s_page = 0;
}

static void leave(void) {}

static AppsResult_t key(KEY_Code_t k)
{
	int d = KEY_Digit(k);
	bool up = k == KEY_ACT_UP, down = k == KEY_ACT_DOWN;

	if (d >= 1 && d <= HELP_TOPICS) {
		open_topic((uint8_t)(d - 1));
		return APPS_STAY;
	}
	if (s_topic == LIST) {
		if (k == KEY_ACT_EXIT)
			return APPS_EXIT;
		if (k == KEY_ACT_MENU) {
			open_topic(s_sel);
			return APPS_STAY;
		}
		if (up || down)
			s_sel = (uint8_t)((s_sel + HELP_TOPICS + (up ? -1 : 1)) % HELP_TOPICS);
		draw(false);
		return APPS_STAY;
	}
	if (k == KEY_ACT_EXIT) {
		s_topic = LIST;
		draw(true);
	} else if ((up && s_page) || (down && s_page + 1u < pages(s_topic))) {
		s_page = (uint8_t)(s_page + (up ? -1 : 1));
		draw(true);
	}
	return APPS_STAY;
}

static AppsResult_t tick(bool full)
{
	if (full)
		draw(true);
	return APPS_STAY;
}

const AppDef_t APP_HELP = { "HELP", enter, key, tick, leave, false, false,
	"HELP\nUP/DN   PICK / PAGE\nMENU    OPEN\n1-9     OPEN TOPIC\nEXIT    BACK", 0 };
#endif
