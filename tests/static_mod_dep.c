/* Normal XY module (unmodified style) compiled with -DXY_STATIC_MOD=static_dep. */
#include <ttypt/xy-mod.h>

static int g_install_count = 0;

/* Intentionally non-static helper with a colliding name across modules
 * to prove per-module symbol localization prevents linker conflicts. */
int common_helper_value(void)
{
	return 100;
}

XY_IMPL(int, static_dep_compute, int, x)
{
	return x * 3 + common_helper_value() + g_install_count;
}

XY_MODULE_API void xy_install(void)
{
	g_install_count++;
}
