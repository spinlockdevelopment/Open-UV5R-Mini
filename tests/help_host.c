/* HELP (src/app/help.c) on the PC with a stand-in LCD: its keys, and every page drawn inside the screen.
 * Run by tests/help_host.py, which makes gen/help_text.h from assets/help.txt (no EMERGENCY_CONF) and the PNGs. */
#include <stdio.h>
#include <string.h>
#include "driver/st7735s.h"
#include "app/apps.h"
#include "app/keys.h"
#include "help_text.h"

static uint16_t fb[LCD_HEIGHT][LCD_WIDTH];
static uint8_t wx, wy, ww, wh;
static unsigned wpos, bad;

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
	if (wpos >= (unsigned)ww * wh || x >= LCD_WIDTH || y >= LCD_HEIGHT)
		bad++;
	else
		fb[y][x] = c;
	wpos++;
}

void ST7735S_End(void) {}

void ST7735S_FillRect(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t c)
{
	ST7735S_SetWindow(x, y, w, h);
	for (unsigned n = (unsigned)w * h; n; n--)
		ST7735S_PushPixel(c);
}

static void dump(const char *dir, const char *name)
{
	char path[512];
	snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
	FILE *f = fopen(path, "wb");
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

static const KEY_Code_t DIGIT[10] = { KEY_0, KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8, KEY_9 };

int main(int argc, char **argv)
{
	const char *dir = argc > 1 ? argv[1] : ".";
	char name[64];

	check("topics fit the list and the digit keys", HELP_TOPICS >= 1 && HELP_TOPICS <= 9);
	APP_HELP.enter();
	APP_HELP.tick(true);
	dump(dir, "help_list");
	APP_HELP.key(KEY_ACT_DOWN);
	APP_HELP.key(KEY_ACT_DOWN);
	dump(dir, "help_list_sel3");
	for (int t = 0; t < HELP_TOPICS; t++) {          /* every page of every topic, opened by its digit */
		unsigned lines = 1, pages;
		for (const char *p = HELP_TEXT[t]; *p; p++)
			lines += *p == '\n';
		pages = (lines + 10u) / 11u;
		check("pages under 10 (one digit in the title)", pages < 10);
		APP_HELP.key(DIGIT[t + 1]);
		for (unsigned pg = 0; pg < pages + 1u; pg++) {   /* one DOWN past the end: stays on the last */
			snprintf(name, sizeof name, "help_%d_%u", t + 1, pg + 1u);
			if (pg < pages)
				dump(dir, name);
			unsigned before = bad;
			APP_HELP.key(KEY_ACT_DOWN);
			if (bad != before)
				printf("  in topic %s page %u\n", HELP_NAME[t], pg + 1u);
		}
		if (APP_HELP.key(KEY_ACT_EXIT) != APPS_STAY) {
			check("EXIT in a topic goes to the list", 0);
		}
	}
	if (HELP_TOPICS < 9)
		check("a digit past the topics does nothing", APP_HELP.key(DIGIT[9]) == APPS_STAY);
	check("EXIT in the list leaves", APP_HELP.key(KEY_ACT_EXIT) == APPS_EXIT);
	APP_HELP.enter();
	check("MENU opens the picked topic", (APP_HELP.key(KEY_ACT_UP), APP_HELP.key(KEY_ACT_MENU)) == APPS_STAY);
	dump(dir, "help_last_by_menu");
	printf("%u failed\n", bad);
	return bad ? 1 : 0;
}
