<p align="center">
  <img src="https://raw.githubusercontent.com/tty-pt/libxylem/main/assets/logo.png" alt="@tty-pt/xylem logo" width="220" />
</p>

# @tty-pt/xylem

[![npm version](https://img.shields.io/npm/v/@tty-pt/xylem.svg)](https://www.npmjs.com/package/@tty-pt/xylem)
[![License: BSD-2-Clause](https://img.shields.io/badge/License-BSD--2--Clause-blue)](#)
[![TypeScript Ready](https://img.shields.io/badge/TypeScript-Ready-3178C6?logo=typescript)](#)
[![Node.js Native](https://img.shields.io/badge/Node.js-N--API-339933?logo=node.js)](#)
[![WebAssembly](https://img.shields.io/badge/WebAssembly-Reactor-654FF0?logo=webassembly)](#)
[![Zero Dependencies](https://img.shields.io/badge/dependencies-0-success)](#)

> Universal Node.js and Browser bindings for **`libxylem`**, the extensible C module bus and dynamic hook dispatch runtime. Canonical C headers: `<ttypt/xy.h>` and `<ttypt/xy-mod.h>`.

📖 **Full C & Module Bus Documentation**: See the main [**libxylem GitHub README**](https://github.com/tty-pt/libxylem#readme) for `XY_DECL` / `XY_IMPL` cross-`.so` symbol contracts, `xy_load()` DAG resolution, and hook dispatch.

---

## 1. Quickstart & Installation

```bash
npm config set @tty-pt:registry https://tty.pt/npm/
npm install @tty-pt/xylem
```

**Native OS & Mobile Packages (`tty.pt`)**: Prebuilt native C packages (`libxylem`) for Linux (`apt`, `apk`, `pacman`, `dnf`), macOS (`brew`), Windows (`winget`, MSYS2), OpenBSD (`pkg_add`), plus static mobile sysroots for Android (`https://tty.pt/android/`) and iOS (`https://tty.pt/ios/` — `libxylem.xcframework`, supporting `XY_STATIC_MOD` and `xy_load_mem()`) are available via the [**tty.pt package repositories**](https://github.com/tty-pt/ci/blob/main/docs/install.md).

```typescript
import { XylemBus, areg, call } from "@tty-pt/xylem";

// 1. Register a dynamic hook listener
const unregister = areg("on_event", (payload) => {
  console.log("Received event payload:", payload);
  return { status: "processed" };
});

// 2. Dispatch event across registered listeners
const results = call("on_event", { userId: 101, action: "login" });
console.log("Hook return values:", results);

unregister();
```

---

## 2. JavaScript / TypeScript API Reference

### `XylemBus`
Dynamic module hook and lifecycle event bus.
* `constructor()`: Initializes an isolated event bus.
* `.register(name: string, listener: Function): () => boolean`: Registers hook and returns unsubscribe function. Automatically registers into compiled `xylem.wasm` via `xy_areg()`.
* `.call(name: string, ...args: any[]): any[]`: Dispatches hook sequentially, collecting return values.
* `.has(name: string): boolean`: Checks if any listeners are registered for hook.
* `.unregister(name: string, listener: Function): boolean`: Unregisters specific listener.
* `.list(): string[]`: Lists all registered hook names.

### Standalone Functions & Capability Bridge
* `areg(name: string, listener: Function): () => boolean`: Registers listener on the global default bus.
* `call(name: string, ...args: any[]): any[]`: Dispatches hook on the global default bus.
* `createXylemBridge(options?)` (`@tty-pt/xylem/bridge`): Registers Web HAL `xy_*` hook dispatch imports on a Stele `CapabilityRegistry` or WASM environment.
* `getXylemWasm(): WebAssembly.Instance`: Returns the WebAssembly instance loaded on the Stele shared-memory substrate.
* `version(): string`: Returns the library semantic version string.

---

## 3. C Development Headers & Native Integration

```makefile
CFLAGS += -I./node_modules/@tty-pt/xylem/include
LDLIBS += -lxylem
```

---

## License

BSD-2-Clause — Copyright (c) 2026, Paulo Quirino <quirinpa@gmail.com>. See [LICENSE](https://github.com/tty-pt/libxylem/blob/main/LICENSE).
