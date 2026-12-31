/* Build against the patched engine. Only the device names and draw backend
 * are simulated. Bind resolution, split profiles and text layout are real. */
#include "src/client/cl_screen.c"
#include "src/client/menu/menu.c"
#include <assert.h>

client_static_t cls;
gamepad_labels_t joy_current_lbls = LBL_SDL;
static int builtin;
static char rendered[256];
static int limit;

const char *IN_GetDetectedGamepadName(int pad)
{
	return pad == builtin ? "GameBird Controls" : "External controller";
}

struct image_s *Draw_FindPic(const char *name) { return (struct image_s *)1; }
void Draw_CharScaled(int x, int y, int c, float scale) { assert(0); }

void Draw_Fill(int x, int y, int w, int h, int color)
{
	assert(x >= 0 && y >= 0 && x + w <= limit && y + h <= 240);
}

void Draw_StretchPic(int x, int y, int w, int h, const char *name)
{
	Draw_Fill(x, y, w, h, 0);
}

void DrawStringScaled(int x, int y, const char *str, float scale)
{
	Draw_Fill(x, y, strlen(str) * 8 * scale, 8 * scale, 0);
	if (*rendered)
		Q_strlcat(rendered, " ", sizeof(rendered));
	Q_strlcat(rendered, str, sizeof(rendered));
}

void Com_Printf(const char *fmt, ...) {}
void Com_Error(int code, const char *fmt, ...) { abort(); }

static void tip(pp_tip_t id, int player, const char *expected)
{
	cl_player_tips_t tips = {.count = 1, .queue = {id}};
	rendered[0] = '\0';
	limit = player < 0 ? 240 : 120;
	SCR_DrawPlayerTip(&tips, player, 0, 0, limit, 240, 24);
	printf("  %dx240 P%d  %s\n", limit, player + 1, rendered);
	assert(!strcmp(rendered, expected));
}

int main(int argc, char **argv)
{
	static cvar_t hud = {.value = 1};
	static char bindings[K_LAST][40];
	static const char *physical[] = {"East", "South", "North", "West"};
	static const char *logical[] = {"BTN_SOUTH", "BTN_EAST", "BTN_WEST", "BTN_NORTH"};
	static const char *actions[] = {"+attack", "+moveup", "+ads", "+gb_modifier"};
	char line[256], button[40], command[40];
	assert(argc == 2);
	FILE *cfg = fopen(argv[1], "r");
	assert(cfg);
	while (fgets(line, sizeof(line), cfg))
	{
		if (sscanf(line, "bind %39s \"%39[^\"]\"", button, command) != 2)
			continue;
		int key;
		for (key = K_JOY_FIRST_BTN; key < K_JOY_FIRST_BTN_ALT; ++key)
			if (!strcmp(button, Key_KeynumToString(key)))
				break;
		assert(key < K_JOY_FIRST_BTN_ALT);
		Q_strlcpy(bindings[key], command, sizeof(bindings[key]));
		keybindings[key] = bindings[key];
	}
	fclose(cfg);
	keybindings[K_TRIG_LEFT] = keybindings[K_MOUSE2] = "+ads";
	keybindings[K_TRIG_RIGHT] = "+attack";
	keybindings[K_STICK_RIGHT] = "cyclegrenade";
	cls.key_dest = key_game;
	scr_gamebird_hud = &hud;
	Key_SetInputGamepad(0);
	for (int i = 0; i < 4; ++i)
	{
		int key = K_BTN_SOUTH + i;
		assert(!strcmp(Key_KeynumToString(key), logical[i]));
		assert(!strcmp(keybindings[key], actions[i]));
		assert(!strcmp(Key_KeynumToString_Joy(key, 0), physical[i]));
		assert(!strcmp(Key_KeynumToString_Joy(K_BTN_SOUTH_ALT + i, 0), physical[i]));
		assert(!strcmp(Key_KeynumToString_Joy(key, 1), logical[i]));
		assert(!strcmp(SCR_TipKeyName(NULL, key), physical[i]));
		char compact[32] = "";
		M_CompactAppendBindingName(compact, sizeof(compact), key, true, 0);
		assert(!strcmp(compact, physical[i]));
	}
	assert(!strcmp(SCR_UseHint(NULL, true, false), "West"));
	assert(!strcmp(SCR_UseHint(NULL, true, true), "West + South"));
	tip(PP_TIP_AIM, -1, "Hold North to aim down sights.");
	tip(PP_TIP_QUICK_GRENADE, -1, "Press Select to quick-throw a grenade.");
	tip(PP_TIP_CYCLE_GRENADE, -1, "Hold West and press Select to switch grenade types.");
	hud.value = 0;
	tip(PP_TIP_AIM, -1, "Hold North to aim down sights.");
	Key_SetInputGamepad(-1);
	tip(PP_TIP_AIM, -1, "Hold Mouse 2 to aim down sights.");
	hud.value = 1;
	Key_SetInputGamepad(1);
	tip(PP_TIP_AIM, -1, "Hold West button to aim down sights.");
	joy_current_lbls = LBL_PLAYSTATION;
	tip(PP_TIP_AIM, -1, "Hold SQUARE to aim down sights.");
	ss_local_player_t *a = SS_GetSlot(0), *b = SS_GetSlot(1);
	a->device_index = 2;
	b->device_index = 3;
	tip(PP_TIP_AIM, 0, "Hold North to aim down sights.");
	tip(PP_TIP_AIM, 1, "Hold SQUARE to aim down sights.");
	a->profile.buttons[K_BTN_SOUTH - K_JOY_FIRST_BTN] = SS_PAD_AIM;
	tip(PP_TIP_AIM, 0, "Hold East to aim down sights.");
	tip(PP_TIP_AIM, 1, "Hold SQUARE to aim down sights.");
	builtin = 1;
	tip(PP_TIP_AIM, 0, "Hold CROSS to aim down sights.");
	tip(PP_TIP_AIM, 1, "Hold North to aim down sights.");
	b->profile.buttons[K_BTN_WEST - K_JOY_FIRST_BTN] = SS_PAD_UNBOUND;
	tip(PP_TIP_AIM, 1, "Bind Aim Down Sights in Controls.");
	b->profile.buttons[K_BTN_WEST - K_JOY_FIRST_BTN] = SS_PAD_USE;
	assert(!strcmp(SCR_UseHint(b, true, false), "North"));
	keybindings[K_BTN_WEST] = "+gb_modifier";
	keybindings[K_BTN_NORTH] = "+ads";
	tip(PP_TIP_AIM, -1, "Hold West to aim down sights.");
	tip(PP_TIP_CYCLE_GRENADE, -1, "Hold North and press Select to switch grenade types.");
	assert(!strcmp(SCR_UseHint(NULL, true, false), "North"));
	puts("Game Bird physical labels, external pads, split profiles, remaps and tip bounds passed.");
	return 0;
}
