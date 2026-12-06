# SDM – Serial Debug Monitor

SDM is a cross-platform (Windows, macOS, Linux) desktop tool for live inspection of variables in a
running microcontroller. It is the **master** of the *Single Wire Debug Monitor* (SWDM) protocol;
the slave side runs in the firmware (see [`doc/swdm.h`](doc/swdm.h)).

- Loads the ELF file of the firmware and decodes its debug information (DWARF 2–5) into a symbol tree.
  It handles structs, unions, classes, base classes, arrays, enums, bitfields and C++ namespaces and static members.
  The tree can be sorted by name or by address, and filtered.
- Variables and struct members go into a **monitor list**, which polls them cyclically over a serial port and shows live values.
  Neighbouring variables are merged into block reads, and requests use the shortest address width.
- Values can be **written** by editing the value cell. A read-only lock prevents accidental writes.
- 1-wire mode (TX/RX tied, echo checked) and 2-wire mode. Any baud rate; the default is 250 Bd.
- Monitor lists and their settings are stored as readable JSON (`*.sdm.json`).
- The ELF is reloaded automatically when the firmware is rebuilt.

## Usage

1. **File → Open ELF** (Ctrl+O) and pick the firmware ELF. You can also pass it on the command line: `sdm firmware.elf` or `sdm list.sdm.json`.
2. Add variables to the monitor list with a double-click, Enter, drag & drop or the context menu.
   Adding a struct or an array adds all of its members. If that is more than 16 entries, SDM asks first and shows the
   estimated polling cycle time at the current baud rate. A single click on a tree entry selects that row in the monitor list.
   Colors show the data size (8/16/32/64 bit, bitfield, array, struct); hover over the *Type* header for the legend.
3. **Target → Settings** (Ctrl+,) sets the port, baud rate, 1-wire/2-wire mode, timeout margin and address width.
4. **Connect** (Ctrl+K), then **Start Polling** (F5) or **Read Once** (F6).
5. Change the display format (auto/dec/hex/bin/char) in the *Fmt* column. Edit the *Value* column to write to the target.

## Building

Requirements: a C++20 compiler (Visual Studio 2022, Xcode 15+ or GCC 11+/Clang 14+), CMake ≥ 3.24 and
Ninja on macOS/Linux. **Qt does not need to be installed.** On the first configure, CMake downloads
the official prebuilt Qt (qtbase + qtserialport) from download.qt.io into `.deps/` (about 60 MB).
No Python is needed.

```powershell
cmake --preset msvc
```

```powershell
cmake --build --preset msvc-release
```

```powershell
ctest --preset msvc-release
```

On macOS and Linux, use the `macos` / `linux` presets in the same way (`cmake --preset linux`,
`cmake --build --preset linux-release`, `ctest --preset linux-release`). On Linux the Qt runtime needs the usual X11/xcb and
OpenGL packages. The package list is in [`.github/workflows/ci.yml`](.github/workflows/ci.yml).

Options:

| CMake variable / env | Meaning |
|---|---|
| `SDM_QT_DIR` | Use an existing Qt 6 installation (the prefix holding `lib/cmake/Qt6`) instead of downloading |
| `SDM_QT_VERSION` | Qt version to download (default 6.12.1) |
| `SDM_DEPS_CACHE` (also env) | Download cache directory, shared between checkouts |
| `SDM_BUILD_TESTS` | Build the unit tests (default ON) |
| `SDM_SYSTEM_LIBELF` | Use the system libelf (elfutils) instead of the bundled one |
| `SDM_DEPLOY_ON_BUILD` | Windows: run windeployqt after the build so `sdm.exe` starts from the build folder (default ON) |

`cmake --install build/<preset> --config Release --prefix <dir>` installs SDM together with the Qt runtime.
CI builds a zip (Windows), a dmg (macOS) and a tar.gz (Linux) this way.

## Source layout

```
src/lib/swdm      SWDM master: protocol encoder/decoder, CRC, dependency-free C++ (no Qt)
src/lib/libelf    bundled libelf 0.8.13 (LGPL-2.0)
src/lib/libdwarf  bundled libdwarf 2.3.4 (LGPL-2.1)
src/util          byte order helpers, application settings
src/core          ELF/DWARF reader, symbol database, value codec, monitor list, read planner, JSON files
src/io            serial transport, SWDM link (timeouts, echo, recovery), poller
src/view          main window, symbol tree, monitor list, settings dialog
tests             unit tests, bit-level simulation of the original slave from doc/swdm.h, test ELFs
```

## Monitor list format

```json
{
  "format": "sdm-monitor",
  "version": 1,
  "elf": "../build/firmware.elf",
  "serial":   { "port": "COM5", "baud": 250, "wire": 1, "timeoutMarginMs": 100 },
  "protocol": { "addressWidth": "auto", "mergeAdjacent": true },
  "readOnly": false,
  "items": [
    { "symbol": "g_motor.speed", "format": "dec" },
    { "symbol": "app::g_sensor.raw", "format": "hex" },
    { "symbol": "g_matrix[1][2]", "format": "auto" }
  ]
}
```

- `elf` is relative to the JSON file.
- Rows are stored by symbol path, not by address, so they survive rebuilds.
- `addressWidth` is `auto`, `16`, `24`, `32` or `64`; `format` is `auto`, `dec`, `hex`, `bin` or `char`.
- Unknown keys are kept and written back unchanged, so newer versions and other tools can extend the format.

Symbol path syntax:

- Members are joined with `.` and array elements with `[n]`.
- Names are C++-qualified with `::`, for example `ns::Class::member` or `func::s_static` for a function-local static.
- File-local statics that exist in several files get `@file.c`, for example `s_count@uart.c`.

## Tests

`ctest` runs these tests:

- the protocol master
- value formatting and parsing
- the symbol database
- the read planner
- the JSON files
- the ELF reader
- the serial link

The link tests run the **original slave code from `doc/swdm.h`** in a bit-level simulation of the
open-collector line. They cover 1-wire and 2-wire mode, CRC, sync, echo and timeout errors, and recovery.

The ELF tests use the files in `tests/data`, built from `tests/data/src` by
`tests/data/build_test_elfs.sh` (GCC/Clang, DWARF 2/4/5, ARM Cortex-M little and big endian, C++).
Put your own firmware ELFs into `tests/data/user/` to get a load/resolve smoke test of them.
`sdm_elfdump <file.elf> [filter]` prints what SDM decodes from an ELF.

## License

SDM is licensed under the GNU General Public License v3.0 or later (see [LICENSE](LICENSE)).
The bundled libelf and libdwarf are LGPL (see their folders). Qt is used under the LGPL/GPL.
`doc/swdm.h` is the reference slave implementation (AGPL-3.0-or-later or commercial, see its header).
It is not part of the SDM application; only the test binaries compile it.
