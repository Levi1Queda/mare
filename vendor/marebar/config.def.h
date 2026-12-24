/* Edit config.h and rebuild with make. Colors are RGB, dimensions are in pixels. */
struct config cfg = {
	.font = "monospace:pixelsize=13",
	.title = "[]=",
	.layout = {
		[Left]   = "workspaces,menu,columns",
		[Center] = "",
		[Right]  = "status,clock",
	},
	.stdin_status = false,
	.clock = { "%H:%M", "%d.%m  %H:%M" },
	.tick = 60,

	.top = true,
	.capsule = false,
	.reserve = true,
	.height = 20,
	.margin = 0,
	.gap = 0,
	.padding = 6,
	.space_padding = 6,
	.interval = 15,

	.bg = 0x222222,
	.fg = 0xbbbbbb,
	.muted = 0xbbbbbb,
	.accent = 0x005577,
	.selected = 0xeeeeee,
	.hover = 0x444444,

	/* Click commands. Set a command to NULL to disable it. */
	.menu = "fuzzel",
	.terminal = "foot",
	.network = "nm-connection-editor",
	.custom = NULL,
};
