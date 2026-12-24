struct config cfg = {
	.font = "Cozette,monospace:pixelsize=13",
	.layout = {
		[Left] = "areas",
		[Center] = "colunas",
		[Right] = "rede,bateria,relogio",
	},
	.clock = { "%H:%M", "%d.%m  %H:%M" },
	.tick = 60,
	.interval = 15,

	.top = true,
	.capsule = true,
	.reserve = true,
	.height = 20,
	.gap = 7,
	.padding = 7,
	.space_padding = 4,

	.bg = 0x000000,
	.fg = 0xebe8da,
	.muted = 0xa6b2b9,
	.accent = 0x7298b4,
	.selected = 0x0b1015,
	.hover = 0x293942,

	.menu = "fuzzel",
	.terminal = "foot",
};
