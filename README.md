# vphysics-rubikon-shim

Runs TF2's Rubikon physics library (`vphysics_rubikon.so`) on a 64-bit Linux Garry's Mod dedicated server, and ports TF2's player-movement fix for it.

## Status

On the GMod `dev` branch, Rubikon loads, creates every physics interface the engine asks for, and simulates props. This was last checked against dedicated-server build 26959270.

Without the movement fix, players cannot slide along the sides of props on a Rubikon server. `gmsv_wallbugfix` ports TF2's fix. Whether it restores sliding is not yet confirmed in-game.

The `public`, `prerelease` and `x86-64` branches are not supported. Their tier0 and physics interfaces differ from the ones Rubikon was built against.

## Requirements

- A GMod dedicated server on the `dev` branch (app 4020, `-beta dev`). Its `srcds_linux64` needs glibc 2.38 or newer, for example Debian trixie.
- `vphysics_rubikon.so` from a TF2 install (`bin/linux64/`).
- GCC and Python 3 to build and test.

## Components

`install.sh` installs three pieces into the server.

- **The shim (`vphysics_srv.so`).** It replaces GMod's IVP physics library. Rubikon imports two functions that GMod's `libtier0_srv.so` lacks, `__wrap_fopen` and `__wrap_open`, and the shim provides them. On the engine's first `CreateInterface` call, the shim makes its own symbols visible to Rubikon, loads the unmodified `vphysics_rubikon.so` from the same directory, and forwards the call. The shim depends on libc alone. If it pulled `libstdc++.so.6` into the global scope, `std::call_once` in Rubikon's threads would crash.
- **Library name links.** Rubikon asks for TF2's names, `libtier0.so` and `libvstdlib.so`. The installer links these to GMod's `_srv` files.
- **The movement fix (`gmsv_wallbugfix_linux64.dll`).** This is a server Lua binary module, loaded by `lua/autorun/server/rubikon_wallbugfix.lua`. It replaces GMod's `CGameMovement::ClipVelocity` in `server_srv.so` with the version TF2 runs at its default `sv_wallbug 0`. The difference from GMod's version is two changes:
  - It removes only the part of the velocity that points into the surface. GMod's version also removes the part moving away from it.
  - It adds a push of 0.03125 units (`DIST_EPSILON`) away from the surface.

  The module finds the function by a byte signature. If the signature does not match exactly once, it logs a message and leaves movement unpatched.

## Usage

```sh
make            # build/vphysics_srv.so and build/gmsv_wallbugfix_linux64.dll
SERVER=SERVER_DIR RUBIKON=RUBIKON_SO make test
./install.sh install SERVER_DIR RUBIKON_SO    # backs up IVP as bin/linux64/vphysics_srv_ivp.so
./install.sh status SERVER_DIR
./install.sh uninstall SERVER_DIR
```

`SERVER_DIR` is the dedicated server's root directory, which holds `srcds_linux64`. `RUBIKON_SO` is the path to `vphysics_rubikon.so`. Restart SRCDS after `install` or `uninstall`.

Reinstalling is safe. The installer backs up `vphysics_srv.so` only when it is GMod's IVP library, never the shim or a raw Rubikon copy. It replaces files by renaming, so a running server keeps the files it has loaded.

The tests are skipped unless `SERVER` and `RUBIKON` are set.

## Known limitations

- **`dev` updates daily.** An update can move `ClipVelocity` and break the module's signature. `test_wallbugfix_signature_matches_this_server_build_once` detects this. Refresh `kSignature` in `src/wallbugfix.cpp` when it fails.
- **The fix applies to all surfaces.** It changes movement against world brushes too, not only props. Movement tricks that depend on GMod's original clipping can behave differently.
- **Clients still predict with GMod's original `ClipVelocity`.** Small prediction corrections can appear while a player slides along a surface.
- **Rubikon warns about `sv_wallbugs` at startup.** The message says `sv_wallbugs` must exist and be enabled, and GMod has no such convar. Expect the warning even with the fix installed. The module provides the movement behavior, not the convar.
