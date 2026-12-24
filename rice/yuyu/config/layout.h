/* Keep the Spirit Gun clear. The third client restores scrolling columns. */
static const struct placement windows[] = {
	{ 70, 82, 704, 413 },
	{ 304, 530, 558, 420 },
};

static const struct appearance style = {
	.windows = windows,
	.count = LEN(windows),
	.gap = 8, .border = 2, .outer = 1,
	.active = 0xff102c21,
	.inactive = 0xfff4edc6,
	.frame = 0xff102c21,
	.scroll_ms = 0,
};

enum { SwipeThreshold = 55 };
static const int widths[] = { 3, 4, 6, 2 };
