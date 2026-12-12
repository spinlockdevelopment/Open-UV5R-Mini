/* Open-UV5R-Mini: the picture on the LCD, for the remote control. See app/monpic.h. */
#include "app/monpic.h"

#ifndef REMOTE_PIC
#define REMOTE_PIC 1
#endif

#if !REMOTE_PIC
/* features.mk ENABLE_REMOTE_PIC=0: no picture for the remote control and none of its RAM (~5.6 KB). The remote's text,
 * state and keys stay. Nobody ever watches (gPicOn stays false), so the LCD driver keeps no copy and "!pic" answers
 * "@more" with nothing to send. */
bool gPicOn;

void PIC_Start(void) {}
void PIC_Stop(void) {}
void PIC_Window(uint8_t x, uint8_t y, uint8_t w, uint8_t h) { (void)x; (void)y; (void)w; (void)h; }
void PIC_Push(uint16_t color) { (void)color; }
void PIC_Fill(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t color) { (void)x; (void)y; (void)w; (void)h; (void)color; }
void PIC_All(void) {}
bool PIC_Dirty(void) { return false; }
bool PIC_NewColors(void) { return false; }
void PIC_PaletteLine(char *out) { out[0] = 'p'; out[1] = 0; }
bool PIC_TileLine(char *out, unsigned max, unsigned *tiles, bool small) { (void)out; (void)max; (void)tiles; (void)small; return false; }
#else

#define TILES 256u
#define COLORS 16u

bool gPicOn;

static uint8_t  s_bits[TILES][16];
static uint16_t s_pal[TILES];            /* four bits for each of the pixel values 0-3 */
static uint8_t  s_dirty[TILES / 8u];
static uint32_t s_sent[TILES];           /* checksum of each tile as sent; 0 = send it whatever it is */
static uint8_t  s_next;                  /* the tile to look at next, so a busy top doesn't keep the bottom waiting */
static uint16_t s_color[COLORS];         /* RGB565 */
static uint8_t  s_n, s_n_sent;           /* colours in use */
static uint16_t s_last;                  /* the last colour looked up, and its number */
static uint8_t  s_last_i;
static uint8_t  s_wx, s_wy, s_ww, s_wh, s_cx, s_cy;

static uint32_t apart(uint16_t a, uint16_t b)
{
	int r = (a >> 11) - (b >> 11), g = ((a >> 5) & 63) - ((b >> 5) & 63), l = (a & 31) - (b & 31);
	return (uint32_t)(4 * r * r + g * g + 4 * l * l);
}

static uint8_t color_no(uint16_t c)
{
	uint8_t best = 0;

	if (c == s_last)
		return s_last_i;
	for (uint8_t i = 0; i < s_n; i++)
		if (s_color[i] == c) {
			best = i;
			goto found;
		}
	if (s_n < COLORS) {
		s_color[s_n] = c;
		best = s_n++;
	} else {
		uint32_t d = apart(s_color[0], c), e;
		for (uint8_t i = 1; i < s_n; i++)
			if ((e = apart(s_color[i], c)) < d) {
				d = e;
				best = i;
			}
	}
found:
	s_last = c;
	s_last_i = best;
	return best;
}

static uint8_t pal(uint8_t t, uint8_t v) { return (uint8_t)(s_pal[t] >> (4u * v) & 15u); }

/* is pixel value v in the tile at all, leaving byte skip's bits mask out? */
static bool has(const uint8_t *b, uint8_t v, unsigned skip, uint8_t mask)
{
	for (unsigned i = 0; i < 16u; i++) {
		uint8_t x = (uint8_t)(b[i] ^ (v * 0x55u));    /* 00 where it is v */
		if (i == skip)
			x |= mask;
		if (~(x | x >> 1) & 0x55u)
			return true;
	}
	return false;
}

static void pixel(uint8_t x, uint8_t y, uint8_t c)
{
	uint8_t t, *b, sh, v;

	if (x > 127u || y > 127u)
		return;
	t = (uint8_t)((y >> 3) * 16u + (x >> 3));
	b = &s_bits[t][(y & 7u) * 2u + ((x >> 2) & 1u)];
	sh = (uint8_t)((x & 3u) * 2u);
	if (pal(t, *b >> sh & 3u) == c)
		return;
	for (v = 0; v < 4u && pal(t, v) != c; v++)
		;
	if (v == 4u) {                       /* a value none of the tile's pixels has now becomes this colour */
		for (v = 0; v < 4u && has(s_bits[t], v, (unsigned)(b - s_bits[t]), (uint8_t)(3u << sh)); v++)
			;
		if (v < 4u)
			s_pal[t] = (uint16_t)((s_pal[t] & ~(15u << (4u * v))) | (unsigned)c << (4u * v));
		else {                           /* a fifth colour: the nearest */
			v = 0;
			for (uint8_t i = 1; i < 4u; i++)
				if (apart(s_color[pal(t, i)], s_color[c]) < apart(s_color[pal(t, v)], s_color[c]))
					v = i;
		}
	}
	*b = (uint8_t)((*b & ~(3u << sh)) | (unsigned)v << sh);
	s_dirty[t >> 3] |= (uint8_t)(1u << (t & 7u));
}

void PIC_All(void)
{
	for (unsigned i = 0; i < sizeof s_dirty; i++)
		s_dirty[i] = 0xFF;
	for (unsigned t = 0; t < TILES; t++)
		s_sent[t] = 0;
	s_n_sent = 0;
	s_next = 0;
}

void PIC_Start(void)
{
	for (unsigned t = 0; t < TILES; t++) {
		s_pal[t] = 0;
		for (unsigned i = 0; i < 16u; i++)
			s_bits[t][i] = 0;
	}
	s_color[0] = s_last = 0;
	s_last_i = 0;
	s_n = 1;
	s_ww = s_wh = 0;
	PIC_All();
	gPicOn = true;
}

void PIC_Stop(void) { gPicOn = false; }

void PIC_Window(uint8_t x, uint8_t y, uint8_t w, uint8_t h)
{
	s_wx = x;
	s_wy = y;
	s_ww = w;
	s_wh = h;
	s_cx = s_cy = 0;
}

void PIC_Push(uint16_t color)
{
	if (s_cy >= s_wh)
		return;
	pixel((uint8_t)(s_wx + s_cx), (uint8_t)(s_wy + s_cy), color_no(color));
	if (++s_cx >= s_ww) {
		s_cx = 0;
		s_cy++;
	}
}

void PIC_Fill(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t color)
{
	uint8_t c = color_no(color);
	unsigned x1 = (unsigned)x + w < 128u ? (unsigned)x + w : 128u, y1 = (unsigned)y + h < 128u ? (unsigned)y + h : 128u;

	for (unsigned ty = y & ~7u; ty < y1; ty += 8u)
		for (unsigned tx = x & ~7u; tx < x1; tx += 8u) {
			unsigned ax = tx > x ? tx : x, bx = tx + 8u < x1 ? tx + 8u : x1;
			unsigned ay = ty > y ? ty : y, by = ty + 8u < y1 ? ty + 8u : y1;
			unsigned t = ty * 2u + (tx >> 3);

			if (bx - ax == 8u && by - ay == 8u) {    /* a whole tile */
				for (unsigned i = 0; i < 16u; i++)
					s_bits[t][i] = 0;
				s_pal[t] = (uint16_t)(c * 0x1111u);
				s_dirty[t >> 3] |= (uint8_t)(1u << (t & 7u));
				continue;
			}
			for (unsigned j = ay; j < by; j++)
				for (unsigned i = ax; i < bx; i++)
					pixel((uint8_t)i, (uint8_t)j, c);
		}
}

bool PIC_Dirty(void)
{
	for (unsigned i = 0; i < sizeof s_dirty; i++)
		if (s_dirty[i])
			return true;
	return false;
}

static char *hexd(char *o, unsigned v, unsigned n)
{
	while (n--)
		*o++ = "0123456789ABCDEF"[v >> (4u * n) & 15u];
	return o;
}

bool PIC_NewColors(void) { return s_n != s_n_sent; }

void PIC_PaletteLine(char *o)
{
	s_n_sent = s_n;
	*o++ = 'p';
	for (unsigned i = 0; i < s_n; i++)
		o = hexd(o, s_color[i], 4);
	*o = 0;
}

static char *b64(char *o, const uint8_t *b, unsigned n)
{
	static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

	for (unsigned i = 0; i < n; i += 3u) {
		uint32_t v = (uint32_t)b[i] << 16 | (i + 1u < n ? (uint32_t)b[i + 1u] << 8 : 0u) | (i + 2u < n ? b[i + 2u] : 0u);
		*o++ = B64[v >> 18 & 63u];
		*o++ = B64[v >> 12 & 63u];
		if (i + 1u < n)
			*o++ = B64[v >> 6 & 63u];
		if (i + 2u < n)
			*o++ = B64[v & 63u];
	}
	return o;
}

/* the tile as one bit a pixel when it has two colours; false: more */
static bool two(unsigned t, uint8_t *c0, uint8_t *c1, uint8_t out[8])
{
	uint8_t a = pal((uint8_t)t, s_bits[t][0] & 3u), z = a;

	for (unsigned i = 0; i < 64u; i++) {
		uint8_t c = pal((uint8_t)t, s_bits[t][i / 4u] >> (i % 4u * 2u) & 3u);
		if (!(i & 7u))
			out[i >> 3] = 0;
		if (c == a)
			continue;
		if (z == a)
			z = c;
		else if (c != z)
			return false;
		out[i >> 3] |= (uint8_t)(1u << (i & 7u));
	}
	*c0 = a;
	*c1 = z;
	return true;
}

static uint32_t tile_sum(unsigned t)
{
	uint32_t h = 2166136261u ^ s_pal[t];

	for (unsigned i = 0; i < 16u; i++)
		h = (h ^ s_bits[t][i]) * 16777619u;
	return h ? h : 1u;
}

bool PIC_TileLine(char *o, unsigned max, unsigned *tiles, bool small)
{
	char *start = o;

	*o++ = 't';
	for (unsigned k = 0; k < TILES && *tiles && (unsigned)(o - start) + 30u <= max; k++) {
		unsigned t = s_next;
		const uint8_t *b = s_bits[t];
		uint8_t first, second, one[8];
		uint32_t sum;

		s_next++;                            /* 0 after 255 */
		if (!(s_dirty[t >> 3] >> (t & 7u) & 1u))
			continue;
		s_dirty[t >> 3] = (uint8_t)(s_dirty[t >> 3] & ~(1u << (t & 7u)));
		sum = tile_sum(t);
		if (s_sent[t] == sum)
			continue;
		s_sent[t] = sum;
		*o++ = ' ';
		o = hexd(o, t, 2);
		if (two(t, &first, &second, one)) {
			if (first == second) {
				o = hexd(o, first, 1);
				continue;
			}
			if (small) {
				(*tiles)--;
				o = hexd(hexd(o, second, 1), first, 1);
				o = b64(o, one, 8);
				continue;
			}
		}
		(*tiles)--;
		o = hexd(o, s_pal[t], 4);
		o = b64(o, b, 16);
	}
	*o = 0;
	return o - start > 1;
}
#endif /* REMOTE_PIC */
