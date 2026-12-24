/* Keep the crest and the diagonal break of the wave exposed. */
static const struct placement windows[] = {
	{ 106, 128, 626, 395 },
	{ 297, 581, 479, 214 },
};

static const struct appearance style = {
	.windows = windows,
	.count = LEN(windows),
	.gap = 12,
	.border = 4,
	.outer = 4,
	.frame = 0xff000000,
	.scroll_ms = 110,
	.active = 0xff7298b4,
	.inactive = 0xff84929a,
};

enum { SwipeThreshold = 55 };
static const int widths[] = { 3, 4, 6, 2 };
