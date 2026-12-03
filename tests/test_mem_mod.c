#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include <ttypt/xy.h>

/* Host-defined hook that in-memory modules call back into via XY_DECL. */
XY_DEF(int, mem_host_add, int, a, int, b);

static int
host_add_impl(int a, int b)
{
	return a + b;
}

/* Host caller declarations for hooks implemented by in-memory modules. */
XY_DECL(int, mem_mod_eval, int, x);
XY_DECL(int, mem_mod_shared, int, x);

/* ---- Simulated in-memory module A (uses xy_mem_reg_t directly) ---- */
static struct xy_ctx g_mod_a_ctx;
static int g_mod_a_unloaded = 0;
static int g_mod_a_released = 0;

static int
mod_a_eval(int x)
{
	struct { int a; int b; } args = { x, 10 };
	static xy_adapter_t add_adp = {
		.name = "mem_host_add",
		.arg_size = sizeof(args),
		.ret_size = sizeof(int),
		.hook_id = -1,
	};
	int sum = 0;
	if (g_mod_a_ctx.call(&sum, &add_adp, &args) != XY_OK)
		return -999;
	return sum * 3;
}

static void
mod_a_eval_call(void *res, void *fn, void *arg)
{
	typedef int fn_t(int);
	fn_t *f = NULL;
	memcpy(&f, &fn, sizeof(f));
	int *a = (int *)arg;
	int r = f(*a);
	if (res) *(int *)res = r;
}

static xy_adapter_t g_mod_a_eval_adp = {
	.name = "mem_mod_eval",
	.arg_size = sizeof(int),
	.ret_size = sizeof(int),
	.call = mod_a_eval_call,
	.hook_id = -1,
};

static int
mod_a_shared(int x)
{
	return x + 100;
}

static void
mod_a_shared_call(void *res, void *fn, void *arg)
{
	typedef int fn_t(int);
	fn_t *f = NULL;
	memcpy(&f, &fn, sizeof(f));
	int *a = (int *)arg;
	int r = f(*a);
	if (res) *(int *)res = r;
}

static xy_adapter_t g_mod_a_shared_adp = {
	.name = "mem_mod_shared",
	.arg_size = sizeof(int),
	.ret_size = sizeof(int),
	.call = mod_a_shared_call,
	.hook_id = -1,
};

static int
mod_a_unload(void)
{
	/* Verify calling a hook from on_unload works during both xy_unload() and xy_shutdown(). */
	int sum = 0;
	struct { int a; int b; } args = { 2, 3 };
	xy_adapter_t ad = {
		.name = "mem_host_add",
		.arg_size = sizeof(args),
		.ret_size = sizeof(int),
		.hook_id = -1,
	};
	(void)g_mod_a_ctx.call(&sum, &ad, &args);
	g_mod_a_unloaded++;
	return 0;
}

static void
mod_a_release(void *ud)
{
	int *flag = (int *)ud;
	(*flag)++;
}

static int
mod_a_entry(const xy_mem_reg_t *reg)
{
	int rc = reg->bind_ctx(&g_mod_a_ctx, XY_CTX_ABI_DESC);
	if (rc != XY_OK)
		return rc;
	void *fn1 = NULL, *fn2 = NULL;
	int (*f1)(int) = mod_a_eval;
	int (*f2)(int) = mod_a_shared;
	memcpy(&fn1, &f1, sizeof(fn1));
	memcpy(&fn2, &f2, sizeof(fn2));
	rc = reg->bind_hook("mem_mod_eval", &g_mod_a_eval_adp, fn1);
	if (rc != XY_OK)
		return rc;
	rc = reg->bind_hook("mem_mod_shared", &g_mod_a_shared_adp, fn2);
	if (rc != XY_OK)
		return rc;
	reg->set_unload(mod_a_unload);
	return XY_OK;
}

/* ---- Simulated in-memory module B (shares mem_mod_shared for trampoline transfer) ---- */
static struct xy_ctx g_mod_b_ctx;

static int
mod_b_shared(int x)
{
	return x + 200;
}

static void
mod_b_shared_call(void *res, void *fn, void *arg)
{
	typedef int fn_t(int);
	fn_t *f = NULL;
	memcpy(&f, &fn, sizeof(f));
	int *a = (int *)arg;
	int r = f(*a);
	if (res) *(int *)res = r;
}

static xy_adapter_t g_mod_b_shared_adp = {
	.name = "mem_mod_shared",
	.arg_size = sizeof(int),
	.ret_size = sizeof(int),
	.call = mod_b_shared_call,
	.hook_id = -1,
};

static int
mod_b_entry(const xy_mem_reg_t *reg)
{
	int rc = reg->bind_ctx(&g_mod_b_ctx, XY_CTX_ABI_DESC);
	if (rc != XY_OK)
		return rc;
	void *fn = NULL;
	int (*f)(int) = mod_b_shared;
	memcpy(&fn, &f, sizeof(fn));
	return reg->bind_hook("mem_mod_shared", &g_mod_b_shared_adp, fn);
}

/* ---- Host provider module for mem_host_add ---- */
static struct xy_ctx g_host_prov_ctx;

static int
host_prov_entry(const xy_mem_reg_t *reg)
{
	int rc = reg->bind_ctx(&g_host_prov_ctx, XY_CTX_ABI_DESC);
	if (rc != XY_OK)
		return rc;
	void *fn = NULL;
	int (*f)(int, int) = host_add_impl;
	memcpy(&fn, &f, sizeof(fn));
	return reg->bind_hook("mem_host_add", &mem_host_add_adapter, fn);
}

/* ---- Bad ABI module ---- */
static struct xy_ctx g_bad_ctx;
static int g_bad_released = 0;

static int
bad_abi_entry(const xy_mem_reg_t *reg)
{
	return reg->bind_ctx(&g_bad_ctx, XY_CTX_ABI_DESC ^ 1ull);
}

static int
in_child_region_cb(void *ud)
{
	int *out = (int *)ud;
	*out = mem_mod_eval(5);
	return XY_OK;
}

int
main(void)
{
	/* Register host provider in root region. */
	xy_mem_mod_t host_desc = {
		.name  = "mem_host_provider",
		.entry = host_prov_entry,
	};
	assert(xy_load_mem(&host_desc) == XY_OK);
	assert(mem_host_add(3, 4) == 7);

	/* Bad ABI must fail with XY_ERR_ABI and MUST NOT invoke release. */
	xy_mem_mod_t bad_desc = {
		.name    = "mem_bad_abi",
		.entry   = bad_abi_entry,
		.release = mod_a_release,
		.ud      = &g_bad_released,
	};
	assert(xy_load_mem(&bad_desc) == XY_ERR_ABI);
	assert(g_bad_released == 0);

	/* Load mod A + mod B in root region. */
	xy_mem_mod_t desc_a = {
		.name    = "mem_mod_a",
		.addr_lo = (const void *)(uintptr_t)mod_a_shared_call,
		.addr_hi = (const void *)((uintptr_t)mod_a_shared_call + 4096u),
		.entry   = mod_a_entry,
		.release = mod_a_release,
		.ud      = &g_mod_a_released,
	};
	xy_mem_mod_t desc_b = {
		.name  = "mem_mod_b",
		.entry = mod_b_entry,
	};
	assert(xy_load_mem(&desc_a) == XY_OK);
	assert(xy_load_mem(&desc_b) == XY_OK);

	/* Duplicate xy_load_mem in same region must fail closed. */
	assert(xy_load_mem(&desc_a) == XY_ERR_EPERM);

	/* Dependent modules calling xy_load() — both bare and path-qualified —
	 * must reuse the in-memory module without touching dlopen() and increment
	 * its refcount. */
	assert(xy_load("mem_mod_a") == XY_OK);
	assert(xy_load("./mods/mem_mod_a/mem_mod_a") == XY_OK);

	assert(mem_mod_eval(5) == 45);     /* (5 + 10) * 3 */
	assert(mem_mod_shared(7) == 207);  /* mod_b ran last */

	/* Unloads drop refcount 3 -> 2 -> 1 (module stays live). */
	assert(xy_unload("mem_mod_a") == XY_OK);
	assert(xy_unload("mem_mod_a") == XY_OK);
	assert(g_mod_a_unloaded == 0);
	assert(g_mod_a_released == 0);
	assert(mem_mod_eval(5) == 45);

	/* Final unload drops refcount to 0: uninstall + trampoline transfer + release. */
	assert(xy_unload("mem_mod_a") == XY_OK);
	assert(g_mod_a_unloaded == 1);
	assert(g_mod_a_released == 1);
	assert(mem_mod_shared(7) == 207);  /* mod_b still dispatches cleanly */

	/* Test xy_deny(XY_DENY_HOOK) blocking an in-memory module in a child region. */
	assert(xy_deny("mem_host_add", XY_DENY_HOOK) == XY_OK);
	uint64_t child_id = (uint64_t)1 << 48;
	assert(xy_claim_at(child_id, 16, NULL, NULL) == XY_OK);
	assert(xy_load_mem(&desc_a) == XY_OK);

	int denied_res = 0;
	assert(xy_with_region(child_id, 16, in_child_region_cb, &denied_res) == XY_OK);
	assert(denied_res == -999); /* mem_host_add blocked by ancestor xy_deny */

	assert(xy_unload("mem_mod_a") == XY_OK);
	assert(g_mod_a_unloaded == 2);
	assert(g_mod_a_released == 2);

	/* Verify xy_shutdown() safely runs on_unload (even when it calls a hook) and release. */
	assert(xy_load_mem(&desc_a) == XY_OK);
	xy_shutdown();
	assert(g_mod_a_unloaded == 3);
	assert(g_mod_a_released == 3);
	printf("test_mem_mod: ALL PASSED\n");
	return 0;
}
