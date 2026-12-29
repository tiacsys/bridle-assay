/*
 * SPDX-FileCopyrightText: 2026 TiaC Systems
 * SPDX-License-Identifier: Apache-2.0
 */

/* Only the names, so that the tests compile. */

#include <bridle/script/lua.h>

static int l_nothing(lua_State *L)
{
	ARG_UNUSED(L);

	return 0;
}

static const luaL_Reg measure_funcs[] = {
	{"finished", l_nothing}, {"fluid", l_nothing}, {"missed", l_nothing}, {"start", l_nothing},
	{"stop", l_nothing},     {"value", l_nothing}, {NULL, NULL},
};

SCRIPT_LUA_LIB_DEFINE(measure, measure_funcs);
