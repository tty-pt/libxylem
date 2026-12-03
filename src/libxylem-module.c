#include "libxylem-internal.h"
#include <stdio.h>

static void _dbg(const char *msg) {
#ifdef XY_DEBUG_LOG
	FILE *f = fopen("/tmp/xy_bind.log", "a");
	if (!f) f = fopen("tmp/xy_bind.log", "a");
	if (f) { fputs(msg, f); fclose(f); }
#else
	(void)msg;
#endif
}

int _mod_run(void *sl, const char *symbol) {
	void (*cb)(void) = NULL;

	module_lookup_symbol_fn(sl, symbol, &cb, sizeof(cb));

	if (!cb) {
		WARN("couldn't find %s\n", symbol);
		return XY_ERR_NOTFOUND;
	}

	((mod_cb_t) cb)();
	return XY_OK;
}

void _xy_init(void *ptr, const char *fname,
               uint64_t region_id) {
	xy_t *ctx = ptr;
	ctx->call             = xy_call;
	ctx->areg             = xy_areg;
	ctx->load             = xy_load;
	ctx->last             = xy_last;
	ctx->shutdown         = xy_shutdown;
	ctx->module_path      = fname;
	ctx->region_id        = region_id;
	ctx->deny             = xy_deny;
	ctx->require_claim    = xy_require_claim;
	ctx->region_each      = xy_region_each;
	ctx->current_region_plen = xy_current_region_plen;
	ctx->region_exists    = xy_region_exists;
	ctx->claim_at         = xy_claim_at;
	ctx->region_at        = xy_region_at;
	ctx->call_self        = xy_call_self;
	ctx->with_region      = xy_with_region;
	ctx->current_region   = xy_current_region;
	ctx->unload           = xy_unload;
	ctx->reload           = xy_reload;
}

static const xy_mem_mod_t **xy_static_registry = NULL;
static size_t xy_static_registry_len = 0;
static size_t xy_static_registry_cap = 0;

static const char *
xy_logical_basename(const char *fname, char *buf, size_t cap)
{
	if (!fname || !fname[0])
		return "";
	const char *slash = strrchr(fname, '/');
	const char *base = (slash && slash[1]) ? (slash + 1) : fname;
	size_t len = strlen(base);
	if (len > 3 && strcmp(base + len - 3, ".so") == 0)
		len -= 3;
	else if (len > 6 && strcmp(base + len - 6, ".dylib") == 0)
		len -= 6;
	else if (len > 4 && strcmp(base + len - 4, ".dll") == 0)
		len -= 4;
	if (len >= cap)
		len = cap - 1;
	memcpy(buf, base, len);
	buf[len] = '\0';
	return buf;
}

static const xy_mem_mod_t *
xy_find_registered_mem_mod(const char *fname)
{
	if (!fname || !fname[0] || xy_static_registry_len == 0)
		return NULL;
	char base[256];
	xy_logical_basename(fname, base, sizeof(base));
	for (size_t i = 0; i < xy_static_registry_len; i++) {
		const xy_mem_mod_t *d = xy_static_registry[i];
		if (!d || !d->name)
			continue;
		if (strcmp(d->name, fname) == 0 || strcmp(d->name, base) == 0)
			return d;
	}
	return NULL;
}

int
xy_register_mem_mod(const xy_mem_mod_t *desc)
{
	if (!desc || !desc->name || !desc->name[0] || !desc->entry) {
		XY_SET_ERR(XY_ERR_INVALID);
		return XY_ERR_INVALID;
	}
	for (size_t i = 0; i < xy_static_registry_len; i++) {
		if (xy_static_registry[i] == desc ||
		    strcmp(xy_static_registry[i]->name, desc->name) == 0) {
			xy_static_registry[i] = desc;
			XY_SET_ERR(XY_OK);
			return XY_OK;
		}
	}
	if (xy_static_registry_len == xy_static_registry_cap) {
		size_t new_cap = xy_static_registry_cap ? xy_static_registry_cap * 2 : 16;
		const xy_mem_mod_t **tmp = realloc(xy_static_registry, new_cap * sizeof(*tmp));
		if (!tmp) {
			XY_SET_ERR(XY_ERR_INVALID);
			return XY_ERR_INVALID;
		}
		xy_static_registry = tmp;
		xy_static_registry_cap = new_cap;
	}
	xy_static_registry[xy_static_registry_len++] = desc;
	XY_SET_ERR(XY_OK);
	return XY_OK;
}

int _mod_load(char *fname) {
	xy_load_txn_t tx = {
		.inherited_region_id   = xy_current_region_id,
		.inherited_region_plen = region_current_plen(),
	};
	int ret = XY_OK;

	_dbg("_mod_load: called\n");
	{
		extern int xy_reloading;
		if (!xy_reloading) {
			const xy_mem_mod_t *mem_desc = xy_find_registered_mem_mod(fname);
			if (mem_desc) {
				xy_lookup_result_t lr = module_lookup_from_fname(
					mem_desc->name, tx.inherited_region_id, tx.inherited_region_plen);
				if (lr.err == XY_OK && lr.entry) {
					lr.entry->refcount++;
					module_lookup_result_free(&lr);
					return XY_OK;
				}
				module_lookup_result_free(&lr);
				return xy_load_mem(mem_desc);
			}
		}
	}

	ret = mod_load_open_handle(&tx, fname);
	if (ret != XY_OK) {
		XY_SET_ERR(ret);
		return ret;
	}
	if (mod_load_try_reuse_existing(&tx)) {
		_dbg("_mod_load: reuse_existing fired\n");
		return XY_OK;
	}

	ret = mod_load_alloc_entry(&tx, fname);
	if (ret != XY_OK)
		goto fail;

	ret = mod_load_publish_entry(&tx);
	if (ret != XY_OK)
		goto fail;

	ret = mod_load_bind_xy(&tx);
	if (ret != XY_OK)
		goto fail;

	ret = mod_load_enter_context(&tx);
	if (ret != XY_OK)
		goto fail;

	ret = mod_load_claim_if_needed(&tx);
	if (ret != XY_OK)
		goto fail;

	xy_mod_count++;
	{
		typedef size_t xy_region_state_size_t(void);
		xy_region_state_size_t *sz_fn = NULL;
		module_lookup_symbol_fn(tx.handle, "xy_region_state_size", &sz_fn, sizeof(sz_fn));
		if (sz_fn) {
			size_t sz = sz_fn();
			if (sz > 0)
				tx.mod_entry->region_state = calloc(1, sz);
		}
	}
	{
		xy_region_entry_t *re = region_lookup(tx.mod_entry->region_id,
		                                      tx.mod_entry->region_plen);
		if (re)
			module_region_append(re, tx.mod_entry);
	}
	(void)fn_cache_prewarm(tx.mod_entry);

	ret = mod_load_run_install(&tx);
	if (ret != XY_OK)
		goto fail;

	mod_load_restore_context(&tx);
	module_lookup_result_free(&tx.lookup);
	return XY_OK;

fail:
	return mod_load_abort(&tx, ret);
}

int xy_load(char *fname) {
	int enter_ret = xy_runtime_ensure();
	if (enter_ret != XY_OK) {
		XY_SET_ERR(enter_ret);
		return enter_ret;
	}
	int ret = _mod_load(fname);
	XY_SET_ERR(ret);
	return ret;
}

/* -------------------------------------------------------------------------
 * xy_unload / xy_reload
 * ------------------------------------------------------------------------- */

/*
 * Internal unload: looks up (fname, region_id) and performs the full teardown.
 * Unload always succeeds — no veto.  Children loaded by this module are
 * cascade-unloaded; if a child has other loaders (refcount > 1) it simply
 * has its refcount decremented and stays active.
 */
int
_mod_unload(char *fname, uint64_t region_id, uint8_t plen)
{
	xy_lookup_result_t lookup = module_lookup_from_fname(fname, region_id, plen);
	if (lookup.err != XY_OK) {
		XY_SET_ERR(lookup.err);
		return lookup.err;
	}
	xy_mod_entry_t *entry = lookup.entry;
	if (!entry) {
		module_lookup_result_free(&lookup);
		XY_SET_ERR(XY_ERR_NOTFOUND);
		return XY_ERR_NOTFOUND;
	}
	module_lookup_result_free(&lookup);

	/* Decrement refcount — only actually unload when it hits zero */
	entry->refcount--;
	if (entry->refcount > 0)
		return XY_OK;

	/* Cascade-unload children that were loaded by this module.
	 * _mod_unload on a child with refcount > 1 simply decrements its
	 * refcount and leaves it active — so shared children are safe. */
	{
		unsigned c = corm_iter(mod_hd, NULL, 0);
		const void *key, *value;
		/* Collect children first to avoid iterator invalidation */
		xy_mod_entry_t **children = NULL;
		int nchildren = 0, children_cap = 0;
		while (corm_next(&key, &value, c)) {
			xy_mod_entry_t *m = corm_ptr(value);
			if (m && m != entry && m->parent_entry == entry) {
				if (nchildren >= children_cap) {
					children_cap = children_cap ? children_cap * 2 : 8;
					children = realloc(children,
					                   children_cap * sizeof(*children));
				}
				children[nchildren++] = m;
			}
		}
		for (int i = 0; i < nchildren; i++) {
			xy_mod_entry_t *child = children[i];
			/* _mod_unload still takes the original module name and appends
			 * the platform suffix internally. */
			const char *child_path = child && child->ctx
				? child->ctx->module_path : NULL;
			if (child_path)
				_mod_unload((char *)child_path, child->region_id,
				            child->region_plen);
		}
		free(children);
	}

	module_clear_fn_cache_for_handle(entry);

	if (entry->region_entry && entry->load_path)
		module_remove_path_owned_entries(entry->region_entry,
		                                 entry->load_path,
		                                 entry->handle);

	/* Remove from region's doubly-linked list (O(1)) */
	module_region_detach(entry);

	/* Remove from hash maps */
	{
		xy_region_key_t rk;
		region_key(&rk, entry->region_id, entry->region_plen);
		corm_del(mod_by_region_hd, &rk);
	}
	corm_del(mod_hd, entry->mod_key);

	xy_mod_count--;

	/* Release any hook dispatch trampolines owned by this object, then
	 * dlclose so the OS can unmap the module when its refcount reaches 0. */
	module_free_entry(entry, 1);
	return XY_OK;
}

int xy_unload(char *fname) {
	int enter_ret = xy_runtime_ensure();
	if (enter_ret != XY_OK) {
		XY_SET_ERR(enter_ret);
		return enter_ret;
	}
	uint64_t region_id = xy_current_region_id;
	int ret = _mod_unload(fname, region_id, region_current_plen());
	XY_SET_ERR(ret);
	return ret;
}

extern int xy_reloading;

int xy_reload(char *fname) {
	int enter_ret = xy_runtime_ensure();
	if (enter_ret != XY_OK) {
		XY_SET_ERR(enter_ret);
		return enter_ret;
	}
	uint64_t region_id = xy_current_region_id;
	uint8_t  region_plen = region_current_plen();

	/* Find the existing entry to record its position */
	xy_lookup_result_t lookup = module_lookup_from_fname(fname, region_id,
	                                                    region_plen);
	if (lookup.err != XY_OK) {
		XY_SET_ERR(lookup.err);
		return lookup.err;
	}
	xy_mod_entry_t *existing = lookup.entry;
	if (!existing) {
		module_lookup_result_free(&lookup);
		XY_SET_ERR(XY_ERR_NOTFOUND);
		return XY_ERR_NOTFOUND;
	}
	module_lookup_result_free(&lookup);

	/* Save position in dispatch list */
	xy_mod_entry_t *insert_after = existing->region_prev; /* may be NULL (was head) */
	xy_region_entry_t *re = existing->region_entry;

	/* Unload — this removes the entry from the list */
	int uret = _mod_unload(fname, region_id, region_plen);
	if (uret != XY_OK) {
		XY_SET_ERR(uret);
		return uret;
	}

	/* Load the module again — use unique inode to bypass glibc cache */
	extern int xy_reloading;
	xy_reloading = 1;
	int lret = _mod_load(fname);
	xy_reloading = 0;
	if (lret != XY_OK) {
		XY_SET_ERR(lret);
		return lret;
	}

	/* Re-find the newly loaded entry */
	lookup = module_lookup_from_fname(fname, region_id, region_plen);
	if (lookup.err != XY_OK) {
		XY_SET_ERR(lookup.err);
		return lookup.err;
	}
	xy_mod_entry_t *new_entry = lookup.entry;
	if (!new_entry || !re) {
		module_lookup_result_free(&lookup);
		XY_SET_ERR(XY_OK);
		return XY_OK;
	}
	module_lookup_result_free(&lookup);

	module_region_detach(new_entry);
	module_region_insert_after(re, new_entry, insert_after);

	XY_SET_ERR(XY_OK);
	return XY_OK;
}

/* -------------------------------------------------------------------------
 * Generic in-memory module loader (xy_load_mem)
 * ------------------------------------------------------------------------- */

static int
mem_ensure_adapter_calls_cap(xy_mod_entry_t *me, int needed)
{
	if (!me || needed <= me->adapter_calls_cap)
		return 0;
	void (**tmp)(void *, void *, void *) = realloc(
		me->adapter_calls, (size_t)needed * sizeof(*tmp));
	if (unlikely(!tmp))
		return -1;
	for (int i = me->adapter_calls_cap; i < needed; i++)
		tmp[i] = NULL;
	me->adapter_calls = tmp;
	me->adapter_calls_cap = needed;
	return 0;
}

static int
xy_mem_bind_ctx_cb(struct xy_ctx *mod_ctx, uint64_t mod_abi)
{
	xy_mod_entry_t *me = xy_loading_mod;
	if (!me || !me->is_mem_mod || !mod_ctx)
		return XY_ERR_INVALID;
	if (mod_abi != XY_CTX_ABI_DESC) {
		XY_SET_ERR(XY_ERR_ABI);
		return XY_ERR_ABI;
	}
	_xy_init(mod_ctx, me->mem_name ? me->mem_name : me->load_path, me->region_id);
	me->ctx = (xy_t *)mod_ctx;
	return XY_OK;
}

static int
xy_mem_bind_hook_cb(const char *name, xy_adapter_t *adapter, void *fn)
{
	xy_mod_entry_t *me = xy_loading_mod;
	if (!me || !me->is_mem_mod || !name || !adapter || !fn)
		return XY_ERR_INVALID;

	if (xy_areg((char *)name, adapter) == XY_INVALID)
		return XY_GET_ERR();

	int hook_id = adapter->hook_id;
	if (hook_id < 0)
		return XY_ERR_INVALID;

	if (module_ensure_fn_cache_cap(me, hook_id + 16) < 0 ||
	    mem_ensure_adapter_calls_cap(me, hook_id + 16) < 0)
		return XY_ERR_INVALID;

	me->fn_cache[hook_id] = fn;
	me->adapter_calls[hook_id] = adapter->call;
	module_mark_hook_implemented(me, hook_id);

	if (me->region_entry)
		region_dispatch_gen_bump(me->region_entry);
	return XY_OK;
}

static void
xy_mem_set_unload_cb(xy_mem_unload_fn_t *fn)
{
	xy_mod_entry_t *me = xy_loading_mod;
	if (me && me->is_mem_mod)
		me->mem_uninstall = fn;
}

static void
xy_mem_set_rstate_cb(size_t size, void (*cleanup)(void *))
{
	xy_mod_entry_t *me = xy_loading_mod;
	if (!me || !me->is_mem_mod || size == 0)
		return;
	if (me->region_state) {
		free(me->region_state);
		me->region_state = NULL;
	}
	me->region_state = calloc(1, size);
	me->mem_region_cleanup = cleanup;
	if (me->ctx)
		me->ctx->region_state = me->region_state;
}

int
xy_load_mem(const xy_mem_mod_t *desc)
{
	int enter_ret = xy_runtime_ensure();
	if (enter_ret != XY_OK) {
		XY_SET_ERR(enter_ret);
		return enter_ret;
	}
	if (!desc || !desc->name || !desc->name[0] || !desc->entry) {
		XY_SET_ERR(XY_ERR_INVALID);
		return XY_ERR_INVALID;
	}

	uint64_t region_id = xy_current_region_id;
	uint8_t  region_plen = region_current_plen();

	xy_lookup_result_t lookup = module_lookup_from_fname(desc->name,
	                                                    region_id, region_plen);
	if (lookup.err != XY_OK || !lookup.load_path || !lookup.key) {
		int err = lookup.err != XY_OK ? lookup.err : XY_ERR_INVALID;
		module_lookup_result_free(&lookup);
		XY_SET_ERR(err);
		return err;
	}
	if (lookup.entry) {
		/* Already loaded in this region — refuse duplicate ownership. */
		module_lookup_result_free(&lookup);
		XY_SET_ERR(XY_ERR_EPERM);
		return XY_ERR_EPERM;
	}

	xy_region_entry_t *re = region_lookup(region_id, region_plen);
	if (!re) {
		module_lookup_result_free(&lookup);
		XY_SET_ERR(XY_ERR_NOTFOUND);
		return XY_ERR_NOTFOUND;
	}

	/* Respect ancestor XY_DENY_MODULE policies at load time too. */
	const char *interned = module_path_intern(lookup.load_path);
	lookup.load_path = NULL;
	if (!interned) {
		module_lookup_result_free(&lookup);
		XY_SET_ERR(XY_ERR_INVALID);
		return XY_ERR_INVALID;
	}

	char *mem_name = strdup(desc->name);
	xy_mod_entry_t *me = calloc(1, sizeof(*me));
	if (!mem_name || !me) {
		free(mem_name);
		free(me);
		module_lookup_result_free(&lookup);
		XY_SET_ERR(XY_ERR_INVALID);
		return XY_ERR_INVALID;
	}

	me->is_mem_mod    = 1;
	me->mem_lo        = (uintptr_t)desc->addr_lo;
	me->mem_hi        = (uintptr_t)desc->addr_hi;
	me->mem_name      = mem_name;
	me->mem_release   = desc->release;
	me->mem_ud        = desc->ud;
	me->region_id     = region_id;
	me->region_plen   = region_plen;
	me->refcount      = 1;
	me->parent_entry  = xy_loading_mod;
	me->mod_key       = lookup.key;
	me->load_path     = interned;
	lookup.key        = NULL;
	module_lookup_result_free(&lookup);

	corm_put(mod_hd, me->mod_key, &me);
	{
		xy_region_key_t rk;
		region_key(&rk, me->region_id, me->region_plen);
		corm_put(mod_by_region_hd, &rk, &me);
	}
	module_region_append(re, me);
	xy_mod_count++;

	xy_mem_reg_t reg = {
		.bind_ctx         = xy_mem_bind_ctx_cb,
		.bind_hook        = xy_mem_bind_hook_cb,
		.set_unload       = xy_mem_set_unload_cb,
		.set_region_state = xy_mem_set_rstate_cb,
	};

	uint64_t prev_rid = xy_current_region_id;
	xy_region_entry_t *prev_re = xy_current_region_entry;
	xy_mod_entry_t *prev_loading = xy_loading_mod;

	set_current_region(region_id, re);
	xy_loading_mod = me;
	int ret = desc->entry(&reg);
	xy_loading_mod = prev_loading;
	set_current_region(prev_rid, prev_re);

	if (ret == XY_OK && !me->ctx)
		ret = XY_ERR_INVALID;

	if (ret != XY_OK) {
		/* Roll back cleanly without invoking desc->release (caller retains ownership). */
		me->mem_release   = NULL;
		me->mem_uninstall = NULL;
		xy_hooks_release_module(me);
		module_region_detach(me);
		{
			xy_region_key_t rk;
			region_key(&rk, me->region_id, me->region_plen);
			corm_del(mod_by_region_hd, &rk);
		}
		corm_del(mod_hd, me->mod_key);
		xy_mod_count--;
		module_free_entry(me, 0);
		XY_SET_ERR(ret);
		return ret;
	}

	XY_SET_ERR(XY_OK);
	return XY_OK;
}
