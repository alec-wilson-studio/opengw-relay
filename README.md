# opengw-relay

**opengw-relay** is a fork of [OpenTyria](https://github.com/ldufr/OpenTyria) serving as the local network relay between a Guild Wars client (`127.0.0.1:6112`) and the [OpenGW](https://github.com/alec-wilson-studio/opengw) Godot engine.

All game rules, combat, AI, loot, quests, and roguelite logic live in **OpenGW**. This binary handles the wire protocol on localhost so the client and engine can communicate.

---

## Responsibilities

- **Local client session handling:** Runs on `127.0.0.1` to handle local authentication, character selection, and map loads without connecting to external servers.
- **UDP bridge to OpenGW:** Forwards player input (movement, skills, clicks, inventory/upgrade actions, dialogs, and chat commands) to OpenGW over local UDP, and relays OpenGW's world updates back to the client.
- **Safety & bounds validation (`RelayCheck`):** Validates packet sizes, live agent IDs, map bounds, and skill ID ranges before relaying packets to the client so malformed or stale messages do not crash the game.
- **Data-driven slash commands (`commands.txt`):** Supports built-in local commands (`/pause`, `/drive`, `/knob`, `/warp`, `/ogw`) plus an optional `commands.txt` file beside the binary so new slash commands can be forwarded to OpenGW without recompiling C.
- **Equipped & backpack item routing:** Manages client bag and equipment slot state for loot drops, weapon swaps, and hero driving.

---

## Adding Custom Slash Commands

Place a `commands.txt` file next to the `OpenTyria` binary:

```text
# Forward "/stats [args]" to OpenGW as a generic command (code 5)
stats

# Or bind a custom numeric command code (1..255) and whether it takes an arg (0 or 1)
ping 6 0
```

Blank lines and `#` comments are ignored.

---

## Building & Testing

Built as a single self-contained C binary with vendored `sqlite3` and `mbedtls` (no external runtime dependencies):

```bash
gcc -O2 \
  -I deps/mbedtls-3.6.0/include \
  -I deps/mbedtls-3.6.0/library \
  -I deps/sqlite-amalgamation-3460000 \
  code/OpenTyria/build_open_tyria.c \
  deps/sqlite-amalgamation-3460000/sqlite3.c \
  deps/mbedtls-3.6.0/library/bignum.c \
  deps/mbedtls-3.6.0/library/bignum_core.c \
  deps/mbedtls-3.6.0/library/chacha20.c \
  deps/mbedtls-3.6.0/library/constant_time.c \
  deps/mbedtls-3.6.0/library/platform_util.c \
  -o OpenTyria -lpthread -lm -ldl
```

To build and run the built-in C unit test suite (relay guards, movement sync, capture dialogs, and `commands.txt` parsing):

```bash
gcc -O2 -DCOMPILE_TESTS \
  -I deps/mbedtls-3.6.0/include \
  -I deps/mbedtls-3.6.0/library \
  -I deps/sqlite-amalgamation-3460000 \
  code/OpenTyria/build_open_tyria.c \
  deps/sqlite-amalgamation-3460000/sqlite3.c \
  deps/mbedtls-3.6.0/library/bignum.c \
  deps/mbedtls-3.6.0/library/bignum_core.c \
  deps/mbedtls-3.6.0/library/chacha20.c \
  deps/mbedtls-3.6.0/library/constant_time.c \
  deps/mbedtls-3.6.0/library/platform_util.c \
  -o OpenTyria.tests -lpthread -lm -ldl && ./OpenTyria.tests
```

---

## Scope & Legal

- **Local-only:** Designed strictly for local single-player and private co-op play with OpenGW.
- **No game assets or client patchers:** Ships no `Gw.dat`, `Gw.exe`, or client executables.
- **Independent project:** Not affiliated with, endorsed by, or sponsored by ArenaNet or NCSOFT.

---

## License & Credits

Released under the [Unlicense](LICENSE) (public domain), matching upstream [OpenTyria](https://github.com/ldufr/OpenTyria). Vendored dependencies: `sqlite3` (public domain) and `mbedtls` (Apache-2.0 / GPL-2.0).
