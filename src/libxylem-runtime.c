#include "libxylem-internal.h"

static int
xy_runtime_bootstrap(void)
{
#ifdef _WIN32
	if (xy_err_tls == TLS_OUT_OF_INDEXES) {
		xy_err_tls = TlsAlloc();
		if (xy_err_tls == TLS_OUT_OF_INDEXES)
			return XY_ERR_INIT;
	}
#endif

	if (!xy_ptr_type)
		xy_ptr_type = corm_reg(sizeof(void *));

	if (!xy_mod_entry_type)
		xy_mod_entry_type = corm_reg(sizeof(xy_mod_entry_t *));

	if (!xy_region_entry_type)
		xy_region_entry_type = corm_reg(sizeof(xy_region_entry_t *));

	if (mod_key_type == CM_MISS)
		mod_key_type = corm_mreg(mod_key_measure);

	/* Region tables are keyed by the full (id, plen) identity — a packed
	 * 9-byte record, not a bare uint64_t id.  Several regions share an id
	 * (the root and any left-half child are both id 0), so the width must
	 * be part of the key or they would collide. */
	if (!region_key_type)
		region_key_type = corm_reg(sizeof(xy_region_key_t));

	if (!xy_int_type)
		xy_int_type = corm_reg(sizeof(int));

	if (!hook_id_hd)
		hook_id_hd = corm_open(NULL, NULL, CM_STR, xy_int_type, SICA_MASK, 0);
	if (!path_intern_hd)
		path_intern_hd = corm_open(NULL, NULL, CM_STR, xy_ptr_type, MOD_MASK, 0);
	mod_hd           = corm_open(NULL, NULL, mod_key_type, xy_ptr_type, MOD_MASK, 0);
	mod_by_region_hd = corm_open(NULL, NULL, region_key_type, xy_ptr_type,
	                             MOD_MASK, CM_SORTED | CM_MULTIVALUE);
	region_hd = corm_open(NULL, NULL, region_key_type, xy_ptr_type, REGION_MASK, 0);

	xy.areg             = xy_areg;
	xy.call             = xy_call;
	xy.load             = xy_load;
	xy.err              = xy_errno;
	xy.strerror         = xy_strerror;
	xy.deny             = xy_deny;
	xy.require_claim    = xy_require_claim;
	xy.region_each      = xy_region_each;
	xy.current_region_plen = xy_current_region_plen;
	xy.region_exists    = xy_region_exists;
	xy.claim_at         = xy_claim_at;
	xy.region_at        = xy_region_at;
	xy.call_self        = xy_call_self;
	xy.with_region      = xy_with_region;
	xy.current_region   = xy_current_region;
	xy.unload           = xy_unload;
	xy.reload           = xy_reload;
	region_ensure_root();
	xy_inited = 1;
	return XY_OK;
}

static void
xy_runtime_teardown(void)
{
	/* Run in-memory module unload callbacks while xy_inited == 1 and all
	 * modules/regions are still live, so on_unload hooks can safely dispatch
	 * into host/sibling hooks without re-entering xy_runtime_bootstrap(). */
	if (mod_hd) {
		typedef struct {
			xy_mem_unload_fn_t *fn;
			xy_mod_entry_t     *entry;
		} xy_un_item_t;
		xy_un_item_t *items = NULL;
		size_t nitems = 0, cap = 0;

		unsigned c = corm_iter(mod_hd, NULL, 0);
		const void *key, *value;
		while (corm_next(&key, &value, c)) {
			xy_mod_entry_t *entry = corm_ptr(value);
			if (!entry || !entry->is_mem_mod || !entry->mem_uninstall)
				continue;
			if (nitems == cap) {
				size_t ncap = cap ? cap * 2 : 8;
				xy_un_item_t *tmp = realloc(items, ncap * sizeof(*tmp));
				if (!tmp)
					break;
				items = tmp;
				cap = ncap;
			}
			items[nitems].fn = entry->mem_uninstall;
			items[nitems].entry = entry;
			entry->mem_uninstall = NULL;
			nitems++;
		}

		uint64_t saved_rid = xy_current_region_id;
		xy_region_entry_t *saved_re = xy_current_region_entry;
		for (size_t i = 0; i < nitems; i++) {
			xy_mod_entry_t *entry = items[i].entry;
			if (entry->region_entry)
				set_current_region(entry->region_id, entry->region_entry);
			if (entry->ctx)
				entry->ctx->region_state = entry->region_state;
			(void)items[i].fn();
		}
		set_current_region(saved_rid, saved_re);
		free(items);
	}

	xy_inited = 0;
	if (mod_hd) {
		unsigned c = corm_iter(mod_hd, NULL, 0);
		const void *key, *value;
		while (corm_next(&key, &value, c)) {
			xy_mod_entry_t *entry = corm_ptr(value);
			module_free_entry(entry, 1);
		}
		corm_close(mod_hd);
		mod_hd = 0;
	}
	if (mod_by_region_hd) {
		corm_close(mod_by_region_hd);
		mod_by_region_hd = 0;
	}
	if (region_hd) {
		unsigned c = corm_iter(region_hd, NULL, 0);
		const void *key, *value;
		while (corm_next(&key, &value, c)) {
			xy_region_entry_t *e = corm_ptr(value);
			region_entry_free(e);
		}
		corm_close(region_hd);
		region_hd = 0;
	}
	path_intern_free_all();
	xy_mod_count = 0;
	xy_current_region_entry = NULL;
	xy_current_region_id = XY_REGION_ROOT;
	xy_last_ran = 0;
	xy_last_retp = NULL;
	memset(&xy, 0, sizeof(xy));
#ifdef _WIN32
	if (xy_err_tls != TLS_OUT_OF_INDEXES) {
		TlsFree(xy_err_tls);
		xy_err_tls = TLS_OUT_OF_INDEXES;
	}
#endif
}

int
xy_runtime_ensure(void)
{
	if (xy_inited)
		return XY_OK;
	return xy_runtime_bootstrap();
}

void
xy_shutdown(void)
{
	if (!xy_inited) {
		XY_SET_ERR(XY_OK);
		return;
	}
	xy_runtime_teardown();
	XY_SET_ERR(XY_OK);
}

#ifndef _WIN32
__attribute__((constructor))
#endif
void xy_init(void)
{
	int ret = xy_runtime_ensure();
	XY_SET_ERR(ret);
}
