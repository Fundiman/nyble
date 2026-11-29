# Building Nyble (current, post-v0.7)

The root `Makefile` builds both components in order and links the main browser binary. You can still build each component separately with `make -C NybleJS ...` and `make -C NybleR ...`.

## Terms

| Term | What it means |
|---|---|
| `nyble` / `nyble.exe` | Main Nyble browser binary (`NybleJS/nyble`) |
| `njs` / `njs.exe` | NybleJS CLI + REPL binary |
| NybleJS | JavaScript engine front end, CLI, embedding API, and browser host (`NybleJS/`) |
| Ant / AntJS / `libant.a` | The C JavaScript engine that powers NybleJS v1; lives in `third_party/ant` (submodule) or a prepared dist in `tools/ant` |
| NybleR | Native C/C++ renderer (`NybleR/`) |
| `deps` | NybleR target that builds its vendored Lexbor/Tint/Mesa/Trex/etc. into `NybleR/build/local` |
| `CMake` | Build/config generator used for NybleR and its local dependencies |
| `Meson` + `Ninja` | Build system used to produce `libant.a` |
| `pkg-config` | Small helper that supplies include/link flags for installed libraries |

## Nyble — root build

From the repository root:

```bash
make
./NybleJS/nyble --script NybleJS/examples/browser_frame_loop.js --frames 3 --width 64 --height 64
```

On Windows use `.\NybleJS\nyble.exe`. The root build drives `make -C NybleR deps nybler` first, then links the main `nyble` binary through `make -C NybleJS nyble`. Windows uses Zig's MinGW target for the renderer and C++ dependencies (`USE_ZIG=1`) together with the Zig-built libant dist in `third_party/ant/build-embed-zig/libant`; there are no MSVC runtime flags. Mesa's generated C sources keep MinGW GCC (plain C ABI). The default `njs` CLI and embed examples are unchanged.

Use `make smoke` for the browser frame-loop smoke and `make clean` to remove both component build trees.

## NybleJS — just test the existing binary

From the repository root on Windows:

```powershell
.\NybleJS\njs.exe --version
.\NybleJS\njs.exe -c "console.log(1 + 1)"
.\NybleJS\njs.exe --meow
```

A piped REPL check:

```powershell
echo 1+1 | .\NybleJS\njs.exe
```

`-c` evaluates a string; `console.log(...)` prints. The old v0.7 engine is tagged at `nyblejs-v0.7-final`; v1 is backed by Ant.

## NybleJS — rebuild `njs.exe`

This checkout already contains a prepared Ant dist at `tools/ant`, so on Windows:

```powershell
make -C NybleJS
```

If sources changed and you want a clean rebuild:

```powershell
make -C NybleJS clean
make -C NybleJS
```

The Makefile defaults to `ANT_DIR=../tools/ant` on Windows. If you built a different Ant dist, point at it explicitly:

```powershell
make -C NybleJS ANT_DIR=../third_party/ant/build-embed-zig/libant USE_ZIG=1
```

On POSIX, build the native Ant dist first:

```bash
git submodule update --init --recursive
make -C NybleJS ant-posix
make -C NybleJS
./NybleJS/njs --version
```

## NybleR — full native renderer

From the repository root:

```bash
make -C NybleR deps
make -C NybleR nybler
make -C NybleR check
```

- `deps` builds the vendored dependencies locally into `NybleR/build/local`.
- `nybler` builds/installs `libnybler.a` / `nybler.lib`, headers, CMake package metadata, and `nybler.pc`.
- `check` runs all smokes plus the C/C++ quick-start examples.

List targets and overridable variables:

```bash
make -C NybleR help
```

For consuming the installed SDK from another project, see `NybleR/docs/QUICKSTART.md`.

## Common mistakes

- Expecting `make` at the repo root to only build JavaScript: it now builds NybleR and links the main `nyble` browser binary.
- Expecting `njs` to be at `./njs`: it is now `NybleJS/njs.exe` on Windows, or `NybleJS/njs` on POSIX.
- Expecting v0.7 behavior: v1 uses Ant, uses `console.log()` for output, and keeps Node compatibility on in the CLI by default.
- Trying to link NybleR with a C linker only: the static library contains C++ dependencies; use a C++ linker (or enable `CXX` in CMake).
