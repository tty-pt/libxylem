all := libxylem
LDLIBS-libxylem := -lstele -lcorm
libxylem-obj-y := src/libxylem-module.o src/libxylem-dispatch.o src/libxylem-runtime.o
LDLIBS-libxylem-watch := -lxylem -lstele -lcorm -lpthread

WASM_SRCS := src/libxylem-wasm.c
WASM_GLOBAL_BASE := 983040
WASM_EXPORTS := xy_areg xy_errno xy_strerror

TEST_DIR := tests
TEST_SIMPLE_NAMES := test_core test_errors test_macros test_main test_deps \
	test_objectpath test_auto_init test_multi_call test_get test_unload \
	test_region_state test_region_identity test_ctx_abi test_claim_at \
	test_ptr_args test_xy_last_dispatch test_mem_mod
TESTS := ${TEST_SIMPLE_NAMES:%=${TEST_DIR}/%}
TEST_DEPS :=
TEST_CFLAGS := -Iinclude -Itests -pthread
TEST_LDFLAGS := -pthread
TEST_LDLIBS := -lxylem ${LDLIBS-libxylem}

include ttypt/include.mk

CFLAGS := -Iinclude ${CFLAGS}

.c.${SO}:
	@mkdir -p ${@D}
	${cc} -o $@ $< ${CFLAGS} ${TEST_CFLAGS} -fPIC -shared ${LDFLAGS} -lxylem ${LDLIBS-libxylem}

TEST_MOD_NAMES := mod_basic mod_multi mod_void mod_bare mod_dep_provider \
	mod_dep_consumer mod_auto mod_adder mod_multiplier mod_regionid_a \
	mod_stale_ctx mod_no_abi mod_regionid_b mod_regionid_c mod_unload \
	mod_unload2 mod_cascade_child mod_cascade_parent mod_claim_simple \
	mod_cascade_deep_a mod_cascade_deep_b mod_cascade_deep_c \
	mod_region_state mod_ptr_args mod_ptr_args_caller mod_xylast_inner \
	mod_xylast_first mod_xylast_second mod_xylast_third mod_ca_root \
	mod_ca_p1 mod_ca_p1child mod_ca_p2

TEST_MODS := ${TEST_DIR}/test_mod.${SO} ${TEST_MOD_NAMES:%=${TEST_DIR}/mods/%.${SO}}
${TEST_MODS}: lib/libxylem.${SO}

TEST_SIMPLE_BINS := ${TEST_BINS_AUTO}
TEST_BIN_NAMES := ${TEST_SIMPLE_NAMES} test_static_mod
TEST_BINS := ${TEST_BIN_NAMES:%=${TEST_DIR}/%${EXE}}
BENCH_BIN := ${TEST_DIR}/bench_dispatch${EXE}
VALIDATION_BINS := ${TEST_BINS} ${BENCH_BIN}

${TEST_SIMPLE_BINS}: lib/libxylem.${SO}
${TEST_DIR}/test_objectpath${EXE}: ${TEST_DIR}/mods/mod_basic.${SO} ${TEST_DIR}/mods/mod_multi.${SO}
${TEST_DIR}/test_ctx_abi${EXE}: ${TEST_DIR}/mods/mod_stale_ctx.${SO} ${TEST_DIR}/mods/mod_no_abi.${SO}
${TEST_DIR}/test_claim_at${EXE}: ${TEST_DIR}/mods/mod_ca_root.${SO} ${TEST_DIR}/mods/mod_ca_p1.${SO} ${TEST_DIR}/mods/mod_ca_p1child.${SO} ${TEST_DIR}/mods/mod_ca_p2.${SO}
${TEST_DIR}/test_xy_last_dispatch${EXE}: ${TEST_DIR}/mods/mod_xylast_inner.${SO} ${TEST_DIR}/mods/mod_xylast_first.${SO} ${TEST_DIR}/mods/mod_xylast_second.${SO} ${TEST_DIR}/mods/mod_xylast_third.${SO}

${TEST_DIR}/bench_dispatch${EXE}: ${TEST_DIR}/bench_dispatch.c lib/libxylem.${SO}
	@mkdir -p ${TEST_DIR}/mods
	${cc} -o $@ ${TEST_DIR}/bench_dispatch.c ${CFLAGS} ${TEST_CFLAGS} -O2 ${LDFLAGS} -lxylem ${LDLIBS-libxylem} ${TEST_LDFLAGS}

${TEST_DIR}/test_static_mod${EXE}: ${TEST_DIR}/test_static_mod.c ${TEST_DIR}/static_mod_dep.c ${TEST_DIR}/static_mod_app.c lib/libxylem.${SO}
	@mkdir -p ${TEST_DIR}/mods
	${cc} -c -fPIC -fvisibility=hidden -DXY_STATIC_MOD=static_dep ${CFLAGS} ${TEST_CFLAGS} \
		-o ${TEST_DIR}/static_mod_dep.o ${TEST_DIR}/static_mod_dep.c
	objcopy --keep-global-symbol=xy_mem_static_dep ${TEST_DIR}/static_mod_dep.o
	${cc} -c -fPIC -fvisibility=hidden -DXY_STATIC_MOD=static_app ${CFLAGS} ${TEST_CFLAGS} \
		-o ${TEST_DIR}/static_mod_app.o ${TEST_DIR}/static_mod_app.c
	objcopy --keep-global-symbol=xy_mem_static_app ${TEST_DIR}/static_mod_app.o
	${cc} -o $@ ${TEST_DIR}/test_static_mod.c ${TEST_DIR}/static_mod_dep.o ${TEST_DIR}/static_mod_app.o \
		${CFLAGS} ${TEST_CFLAGS} ${LDFLAGS} -lxylem ${LDLIBS-libxylem} ${TEST_LDFLAGS}

RUST_MANIFEST := rust/Cargo.toml
RUST_TARGET_DIR := /tmp/xy-rust-target
RUST_FIXTURES := ${TEST_DIR}/mods/mod_rust_basic.${SO} \
	${TEST_DIR}/mods/mod_rust_caller.${SO} \
	${TEST_DIR}/mods/mod_rust_definer.${SO}

${TEST_DIR}/mods/mod_rust_basic.${SO}: rust/tests/mods/mod_rust_basic/src/lib.rs rust/tests/mods/mod_rust_basic/Cargo.toml
${TEST_DIR}/mods/mod_rust_caller.${SO}: rust/tests/mods/mod_rust_caller/src/lib.rs rust/tests/mods/mod_rust_caller/Cargo.toml
${TEST_DIR}/mods/mod_rust_definer.${SO}: rust/tests/mods/mod_rust_definer/src/lib.rs rust/tests/mods/mod_rust_definer/Cargo.toml
${RUST_FIXTURES}: rust/xylem/src/lib.rs rust/xylem-macros/src/lib.rs lib/libxylem.${SO}
	@mkdir -p ${TEST_DIR}/mods
	cargo build --manifest-path ${RUST_MANIFEST} \
		--package mod-rust-${@:${TEST_DIR}/mods/mod_rust_%.${SO}=%} \
		--target-dir ${RUST_TARGET_DIR}
	cp ${RUST_TARGET_DIR}/debug/libmod_rust_${@:${TEST_DIR}/mods/mod_rust_%.${SO}=%}.${SO} $@

test-build: lib/libxylem.${SO} ${TEST_MODS} ${VALIDATION_BINS}

rust-fixtures: lib/libxylem.${SO} ${RUST_FIXTURES}
rust-test: rust-fixtures

bench: test-build
	@LD_LIBRARY_PATH=./lib ./${BENCH_BIN}

test: test-build
	@set -e; \
	for bin in ${VALIDATION_BINS}; do \
		name=$$(basename $$bin); \
		echo "Running $${name%${EXE}}..."; \
		LD_LIBRARY_PATH=./lib ./$$bin; \
	done; \
	echo "All validation targets passed!"

clean: test-clean

test-clean:
	rm -f libxylem.o \
		${TEST_DIR}/mods/mod_dep.so \
		${TEST_DIR}/mods/mod_dep_b.so \
		${TEST_DIR}/mods/mod_dep_c.so \
		${TEST_DIR}/mods/mod_dep_provider.o \
		${TEST_DIR}/static_mod_dep.o \
		${TEST_DIR}/static_mod_app.o \
		${TEST_MODS} \
		${TEST_BINS} \
		${TEST_DIR}/test_threads${EXE} \
		${TEST_DIR}/bench_dispatch${EXE}

rust-clean:
	rm -rf ${RUST_TARGET_DIR}
