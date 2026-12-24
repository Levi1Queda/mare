/* Set XKB_DEFAULT_LAYOUT and XKB_DEFAULT_VARIANT to override the defaults at launch.
 * Rebuild with make after changing the programs or key bindings below. */
#define MOD SWC_MOD_LOGO
#define SHIFT SWC_MOD_SHIFT
#define LAYOUT "br"
#define VARIANT "thinkpad"

static char *terminal[] = { "foot", NULL };
static char *menu[] = { "fuzzel", "--no-icons", "-T", "foot -e", NULL };

#define WORKSPACE(n) \
	{ MOD,         XKB_KEY_##n, Workspace,       n }, \
	{ MOD | SHIFT, XKB_KEY_##n, MoveToWorkspace, n }, \
	{ MOD | SWC_MOD_CTRL, XKB_KEY_##n, Send,     n }

static const struct key keys[] = {
	/* modifiers      key             action             argument */
	{ MOD,           XKB_KEY_Return, Terminal,           0 },
	{ MOD,           XKB_KEY_d,      Menu,               0 },
	{ MOD,           XKB_KEY_b,      Bar,                0 },
	{ MOD,           XKB_KEY_Left,   Focus,             -1 },
	{ MOD,           XKB_KEY_Right,  Focus,             +1 },
	{ MOD,           XKB_KEY_h,      Focus,             -1 },
	{ MOD,           XKB_KEY_l,      Focus,             +1 },
	{ MOD | SHIFT,   XKB_KEY_Left,   Move,              -1 },
	{ MOD | SHIFT,   XKB_KEY_Right,  Move,              +1 },
	{ MOD | SHIFT,   XKB_KEY_h,      Move,              -1 },
	{ MOD | SHIFT,   XKB_KEY_l,      Move,              +1 },
	{ MOD,           XKB_KEY_Home,   Focus,             -2 },
	{ MOD,           XKB_KEY_End,    Focus,             +2 },
	{ MOD | SHIFT,   XKB_KEY_Home,   Move,              -2 },
	{ MOD | SHIFT,   XKB_KEY_End,    Move,              +2 },
	{ MOD,           XKB_KEY_Tab,    Previous,           0 },
	{ MOD,           XKB_KEY_c,      Center,             0 },
	{ MOD,           XKB_KEY_Page_Up, FocusMonitor,     -1 },
	{ MOD,           XKB_KEY_Page_Down, FocusMonitor,   +1 },
	{ MOD | SHIFT,   XKB_KEY_Page_Up, MoveMonitor,      -1 },
	{ MOD | SHIFT,   XKB_KEY_Page_Down, MoveMonitor,    +1 },
	{ MOD,           XKB_KEY_Up,     AdjacentWorkspace, -1 },
	{ MOD,           XKB_KEY_Down,   AdjacentWorkspace, +1 },
	{ MOD | SHIFT,   XKB_KEY_Up,     MoveToAdjacent,    -1 },
	{ MOD | SHIFT,   XKB_KEY_Down,   MoveToAdjacent,    +1 },
	WORKSPACE(1), WORKSPACE(2), WORKSPACE(3),
	WORKSPACE(4), WORKSPACE(5), WORKSPACE(6),
	WORKSPACE(7), WORKSPACE(8), WORKSPACE(9),
	{ MOD,           XKB_KEY_r,      Resize,             0 },
	{ MOD,           XKB_KEY_f,      Fullscreen,         0 },
	{ MOD,           XKB_KEY_m,      Maximize,            0 },
	{ MOD,           XKB_KEY_space,  Float,               0 },
	{ MOD | SWC_MOD_CTRL, XKB_KEY_Left,  AdjustWidth,    -24 },
	{ MOD | SWC_MOD_CTRL, XKB_KEY_Right, AdjustWidth,    +24 },
	{ MOD | SWC_MOD_CTRL, XKB_KEY_Up,    AdjustHeight,   -24 },
	{ MOD | SWC_MOD_CTRL, XKB_KEY_Down,  AdjustHeight,   +24 },
	{ MOD,           XKB_KEY_q,      Close,              0 },
	{ MOD | SHIFT,   XKB_KEY_e,      Quit,               0 },
};
