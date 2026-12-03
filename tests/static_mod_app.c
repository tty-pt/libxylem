/* Normal XY module (unmodified style) compiled with -DXY_STATIC_MOD=static_app.
 * Lazily loads static_dep via path-qualified xy_load("./mods/static_dep/static_dep"). */
#include <ttypt/xy-mod.h>

XY_DECL(int, static_dep_compute, int, x);

static int g_dep_loaded = 0;

/* Same colliding symbol name as in static_mod_dep.c */
int common_helper_value(void)
{
	return 7;
}

XY_IMPL(int, static_app_eval, int, x)
{
	if (!g_dep_loaded)
		return -1;
	return static_dep_compute(x) + common_helper_value();
}

void xy_install(void)
{
	if (xy_load("./mods/static_dep/static_dep") == XY_OK)
		g_dep_loaded = 1;
}
