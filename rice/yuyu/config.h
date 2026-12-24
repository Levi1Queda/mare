/* The menu doubles as the masthead. */
#ifdef HAVE_MENU_ICON
static const char *const masthead[] = {
	"      #             #           #    #          #            #             #",
	"   #  #   #         #        #  #   #####       #           #         ##########",
	"  #   #  #         # #        #######          # #       #########         #   #",
	"#  # ##   # #      # #          #    ####      # #       #       #   #############",
	"#   # #    ##  ####   ####      #     #    ####   ####   #       #         #   #",
	"#  #  #   # #   #       #   ### #### #      #       #    #       #    ##########",
	"# #  ##  #  #    #     #      # #  ######    #     #     #########         #",
	"# ###### ####     #   #       # #  #  #       #   #      #       #   #############",
	"#     #     #    #  #  #      # #  #  #      #  #  #     #       #",
	"#     #     #    # # # #      ##   #  #      # # # #     #       #     #########",
	"#     #     #   # #   # #     #   #  ##     # #   # #    #       #     #       #",
	"#############   ##     ##    # ##           ##     ##    #########     #########",
	"#           #               #    ########                #       #     #########",
	NULL
};
#endif

struct config cfg = {
#ifdef HAVE_MENU_ICON
	.menu_icon = masthead,
#endif
	.font = "CozetteVector:pixelsize=13",
	.title = " *  YU YU HAKUSHO  * ",
	.layout = {
		[Left] = "areas,colunas", [Center] = "menu", [Right] = "bateria,relogio",
	},
	.clock = { "%d.%m.%y   %H:%M", "%A   %H:%M" },
	.tick = 60, .interval = 30,
	.top = false, .reserve = true, .height = 21,
	.padding = 10, .space_padding = 8,
	.bg = 0x102c21, .fg = 0xf4edc6, .muted = 0xd0d3ac,
	.accent = 0xf4edc6, .selected = 0x102c21, .hover = 0x34523b,
	.menu = "fuzzel", .terminal = "foot",
};
