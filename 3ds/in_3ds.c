/*
 * 3DS buttons, circle pad and c-stick input driver for libpicofe
 *
 * This work is licensed under the terms of any of these licenses
 * (at your option):
 *  - GNU GPL, version 2 or later.
 *  - GNU LGPL, version 2.1 or later.
 *  - MAME license.
 * See the COPYING file in the top-level directory.
 */

#include <stdio.h>
#include <string.h>
#include <3ds/types.h>
#include <3ds/services/hid.h>
#include <3ds/services/irrst.h>

#include "../input.h"
#include "in_3ds.h"

#define IN_3DS_PREFIX "3ds:"
#define IN_3DS_NBUTTONS 32

int (*in_3ds_poll_cb)(void);

static int in_3ds_combo_keys, in_3ds_combo_acts;
static u32 old_keys;
static int have_cstick;

static const char * const in_3ds_keys[IN_3DS_NBUTTONS] = {
	[0 ... IN_3DS_NBUTTONS-1] = NULL,
	[0]  = "A",          [1]  = "B",
	[2]  = "Select",     [3]  = "Start",
	[4]  = "Right",      [5]  = "Left",
	[6]  = "Up",         [7]  = "Down",
	[8]  = "R",          [9]  = "L",
	[10] = "X",          [11] = "Y",
	[14] = "ZL",         [15] = "ZR",
	[20] = "Touch",
	[24] = "C-Stick Right", [25] = "C-Stick Left",
	[26] = "C-Stick Up",    [27] = "C-Stick Down",
	[28] = "Circle Right",  [29] = "Circle Left",
	[30] = "Circle Up",     [31] = "Circle Down",
};

static u32 in_3ds_scan(void)
{
	if (in_3ds_poll_cb && !in_3ds_poll_cb())
		return 0;
	hidScanInput();
	return hidKeysHeld();
}

static void in_3ds_probe(const in_drv_t *drv)
{
	in_register(IN_3DS_PREFIX "3DS", -1, NULL, IN_3DS_NBUTTONS, in_3ds_keys, 1);
}

static const char * const *
in_3ds_get_key_names(const in_drv_t *drv, int *count)
{
	*count = IN_3DS_NBUTTONS;
	return in_3ds_keys;
}

static int in_3ds_get_config(void *drv_data, enum in_cfg_opt what, int *val)
{
	switch (what) {
	case IN_CFG_ABS_AXIS_COUNT:
		*val = 4;
		break;
	default:
		return -1;
	}
	return 0;
}

static int in_3ds_set_config(void *drv_data, enum in_cfg_opt what, int val)
{
	return 0;
}

static int in_3ds_update(void *drv_data, const int *binds, int *result)
{
	int type_start = 0;
	int i, t;
	u32 keys;

	keys = in_3ds_scan();
	if (!binds)
		return 0;

	if (keys & in_3ds_combo_keys) {
		result[IN_BINDTYPE_EMU] = in_combos_do(keys, binds, IN_3DS_NBUTTONS - 1,
						in_3ds_combo_keys, in_3ds_combo_acts);
		type_start = IN_BINDTYPE_PLAYER12;
	}

	for (i = 0; keys; i++, keys >>= 1) {
		if (!(keys & 1))
			continue;
		for (t = type_start; t < IN_BINDTYPE_COUNT; t++)
			result[t] |= binds[IN_BIND_OFFS(i, t)];
	}

	return 0;
}

// axes: 0, 1 circle pad x, y; 2, 3 c-stick x, y
static int in_3ds_update_analog(void *drv_data, int axis_id, int *result)
{
	circlePosition pos = { 0, 0 };
	int v;

	if (axis_id < 2)
		hidCircleRead(&pos);
	else if (have_cstick)
		irrstCstickRead(&pos);

	v = (axis_id & 1) ? -pos.dy : pos.dx;
	// circle pad goes to about +-156, the c-stick to about +-146
	v = v * IN_ABS_RANGE / 146;
	if (v > IN_ABS_RANGE)
		v = IN_ABS_RANGE;
	if (v < -IN_ABS_RANGE)
		v = -IN_ABS_RANGE;
	*result = v;
	return 0;
}

static int in_3ds_update_keycode(void *drv_data, int *is_down)
{
	u32 keys, diff;
	int i;

	keys = in_3ds_scan();
	diff = keys ^ old_keys;
	if (diff == 0)
		return -1;

	for (i = 0; i < 32; i++)
		if (diff & (1u << i))
			break;

	old_keys ^= 1u << i;
	if (is_down)
		*is_down = !!(keys & (1u << i));
	return i;
}

static const struct {
	short key;
	short pbtn;
} key_pbtn_map[] =
{
	{ 6,  PBTN_UP },
	{ 7,  PBTN_DOWN },
	{ 5,  PBTN_LEFT },
	{ 4,  PBTN_RIGHT },
	{ 30, PBTN_UP },
	{ 31, PBTN_DOWN },
	{ 29, PBTN_LEFT },
	{ 28, PBTN_RIGHT },
	{ 0,  PBTN_MOK },
	{ 1,  PBTN_MBACK },
	{ 11, PBTN_MA2 },
	{ 10, PBTN_MA3 },
	{ 9,  PBTN_L },
	{ 8,  PBTN_R },
	{ 20, PBTN_MENU },
};

#define KEY_PBTN_MAP_SIZE (sizeof(key_pbtn_map) / sizeof(key_pbtn_map[0]))

static int in_3ds_menu_translate(void *drv_data, int keycode, char *charcode)
{
	size_t i;
	if (keycode < 0) {
		/* menu -> kc */
		keycode = -keycode;
		for (i = 0; i < KEY_PBTN_MAP_SIZE; i++)
			if (key_pbtn_map[i].pbtn == keycode)
				return key_pbtn_map[i].key;
	}
	else {
		for (i = 0; i < KEY_PBTN_MAP_SIZE; i++)
			if (key_pbtn_map[i].key == keycode)
				return key_pbtn_map[i].pbtn;
	}
	return 0;
}

static int in_3ds_clean_binds(void *drv_data, int *binds, int *def_binds)
{
	int i, t, offs, count = 0;

	for (i = 0; i < IN_3DS_NBUTTONS; i++) {
		for (t = 0; t < IN_BINDTYPE_COUNT; t++) {
			offs = IN_BIND_OFFS(i, t);
			if (in_3ds_keys[i] == NULL)
				binds[offs] = def_binds[offs] = 0;
			if (binds[offs])
				count++;
		}
	}

	in_combos_find(binds, IN_3DS_NBUTTONS - 1, &in_3ds_combo_keys, &in_3ds_combo_acts);
	return count;
}

static const in_drv_t in_3ds_drv = {
	.prefix         = IN_3DS_PREFIX,
	.probe          = in_3ds_probe,
	.get_key_names  = in_3ds_get_key_names,
	.clean_binds    = in_3ds_clean_binds,
	.get_config     = in_3ds_get_config,
	.set_config     = in_3ds_set_config,
	.update         = in_3ds_update,
	.update_analog  = in_3ds_update_analog,
	.update_keycode = in_3ds_update_keycode,
	.menu_translate = in_3ds_menu_translate,
};

void in_3ds_init(const struct in_default_bind *defbinds)
{
	// ZL, ZR and the c-stick of the New 3DS
	have_cstick = irrstInit() == 0;
	in_register_driver(&in_3ds_drv, defbinds, NULL, NULL);
}
