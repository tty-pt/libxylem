#include <assert.h>
#include <stdio.h>
#include <ttypt/xy.h>

extern const xy_mem_mod_t xy_mem_static_dep;
extern const xy_mem_mod_t xy_mem_static_app;

XY_DEF(int, static_app_eval, int, x);

int
main(void)
{
	/* Register in REVERSE dependency order to prove lazy resolution via xy_load(). */
	assert(xy_register_mem_mod(&xy_mem_static_app) == XY_OK);
	assert(xy_register_mem_mod(&xy_mem_static_dep) == XY_OK);
	/* Idempotent re-registration must succeed. */
	assert(xy_register_mem_mod(&xy_mem_static_dep) == XY_OK);

	/* Load only the top-level module via a path-qualified string; no .so exists. */
	assert(xy_load("./mods/static_app/static_app") == XY_OK);

	/* static_dep_compute(5) = 5*3 + 100 + 1 = 116; +7 = 123. */
	int r1 = static_app_eval(5);
	assert(r1 == 123);

	/* Calling xy_load again is idempotent (reuses loaded in-memory module). */
	assert(xy_load("static_app") == XY_OK);
	assert(xy_load("static_dep.so") == XY_OK);

	/* Clean shutdown and restart without re-registering static catalog. */
	xy_shutdown();
	assert(xy_load("static_app") == XY_OK);
	/* static_dep's g_install_count incremented to 2 -> 5*3 + 100 + 2 + 7 = 124. */
	int r2 = static_app_eval(5);
	assert(r2 == 124);

	xy_shutdown();
	printf("test_static_mod: ALL PASSED (r1=%d, r2=%d)\n", r1, r2);
	return 0;
}
