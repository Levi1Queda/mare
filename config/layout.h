/* Default appearance. Rebuild with make after editing.
 * A scroll duration of zero moves the viewport immediately. */
static const struct appearance style = {
	.gap = 0,
	.border = 1,
	.outer = 0,
	.frame = 0xff000000,
	.scroll_ms = 0,
	.active = 0xff005577,
	.inactive = 0xff444444,
};

enum { SwipeThreshold = 55 }; /* Three-finger swipe distance on the neuSWC fork. */
static const int widths[] = { 3, 4, 6, 2 }; /* Super+R presets in sixths of usable width. */
