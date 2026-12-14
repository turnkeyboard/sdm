# SDM – Serial Debug Monitor

[![CI](https://github.com/turnkeyboard/sdm/actions/workflows/ci.yml/badge.svg)](https://github.com/turnkeyboard/sdm/actions/workflows/ci.yml)
[![CodeQL](https://github.com/turnkeyboard/sdm/actions/workflows/codeql.yml/badge.svg)](https://github.com/turnkeyboard/sdm/actions/workflows/codeql.yml)
[![Release](https://img.shields.io/github/v/release/turnkeyboard/sdm?include_prereleases&sort=semver)](https://github.com/turnkeyboard/sdm/releases)
[![License: GPL-3.0-or-later](https://img.shields.io/badge/license-GPL--3.0--or--later-blue.svg)](LICENSE)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C.svg?logo=cplusplus&logoColor=white)](https://en.cppreference.com/w/cpp/20)
[![Qt 6](https://img.shields.io/badge/Qt-6-41CD52.svg?logo=qt&logoColor=white)](https://www.qt.io/)
[![CMake ≥ 3.24](<https://img.shields.io/badge/CMake-%E2%89%A5%203.24-064F8C.svg?logo=cmake&logoColor=white>)](https://cmake.org/)
[![Platforms](<https://img.shields.io/badge/platform-Windows%20%7C%20macOS%20%7C%20Linux-lightgrey.svg>)](#building)
[![DWARF 2–5](https://img.shields.io/badge/DWARF-2%E2%80%935-orange.svg)](https://dwarfstd.org/)
[![SWDM: single header](<https://img.shields.io/badge/SWDM-single%20header-brightgreen.svg>)](src/lib/swdm/swdm.h)

**Watch and change variables on a running microcontroller over a single pin. You need no debug probe,
no UART and no halting.**

SDM is a cross-platform desktop tool for live inspection and altering of firmware variables. It is the frontend **master**
of the *Single Wire Debug Monitor* (SWDM) protocol. The client (slave) is a small piece of code that runs in the firmware:
the `cdd::swdm` driver of [turnkeyboard](https://github.com/turnkeyboard/turnkeyboard), its primary target, or
[`src/lib/swdm/swdm.h`](src/lib/swdm/swdm.h) in any other firmware.
It only needs one GPIO and a 1 ms tick, and implements a software UART on that pin. Alternatively a hardware UART can be used to gain speed.
On the PC side, any USB-UART adapter is enough. SWDM also runs over CAN, with any CAN adapter that Qt SerialBus supports.

## History

SDM is the modern Qt frontend of the header-only tool swdm.h which contains a master, client and software UART, developed around 2014 by Bernd Hempelmann and me.
The basic idea came from [Christopher Kormanyos](https://github.com/ckormanyos) who invented a closed-source tool called "RDM++" which consisted of a Windows frontend and a proprietary protocol to monitor automotive ECUs.
As we wanted to be able to debug small Atmel CPUs as well, we set up a simple and compact protocol with error detection. A closed-source fork of RDM++ supporting the new SWDM protocol for tests was built as well.
A decade passed and I needed to use the swdm.h debugger in a turnkeyboard project, so I created this modern frontend here and named it SDM. It's now part of the turnkeyboard suite as swdm.h is integrated in the framework as CDD driver.

SDM reads the firmware's ELF file, so you pick variables comfortably by name (like `g_motor.speed`, `app::g_sensor.raw[3]`). Rebuild the firmware, and SDM reloads the symbols and keeps your monitor list up to date.

![SDM with the ELF of a Renesas RX130 firmware: the symbol tree filtered to cctalk, the monitor list, and action buttons in the toolbar](doc/screenshot.png)

## Features

- **Symbol browser.** Decodes the ELF's DWARF 2–5 debug information into a symbol tree. It handles structs,
  unions, classes, base classes, arrays, enums, bitfields, C++ namespaces and static members. You can sort the tree by name or by address, and filter it.
- **Cyclic monitor.** Variables and struct members go into a monitor list that polls them over the serial port and shows live values. Changed values are highlighted. Neighbouring variables are merged into block
  reads, and each request uses the shortest address width.
- **Write access.** Edit a value cell to write to the target. A read-only lock prevents accidental writes.
- **Action buttons.** Colored toolbar buttons that write a fixed value to a variable or an address with one click,
  for example to trigger a reset or a command. They are stored with the monitor list.
- **Display formats.** Auto, dec, hex, bin and char, chosen per row. Enums are shown with their names.
- **Wiring.** 1-wire mode (TX and RX tied, the echo is checked) or 2-wire (real UART) mode. Any baud rate works; the default is 250 Bd.
- **CAN.** SWDM over CAN with a request ID and a response ID, through PEAK, Vector, Systec, TinyCAN, J2534 PassThru
  or SocketCAN adapters. The port box lists serial ports and CAN interfaces together.
- **Monitor lists.** Lists and their settings are stored as readable JSON (`*.sdm.json`), by symbol path, so they survive rebuilds.
- **Auto reload.** The ELF is reloaded automatically when the firmware is rebuilt.
- **Single-header protocol.** [`src/lib/swdm/swdm.h`](src/lib/swdm/swdm.h) holds the master, the client and the
  software UART in one MIT-licensed C++11 header, with no dependencies, no heap and no I/O. The same file runs in the
  firmware and in SDM, and you can drop it into your own test tools.

## Hands-on

This example watches a counter in a Cortex-M firmware.

### Add the client in turnkeyboard

[turnkeyboard](https://github.com/turnkeyboard/turnkeyboard) is the primary target of SWDM. It ships the client as device driver `cdd::swdm` ([`src/cdd/generic/swdm.h`](https://github.com/turnkeyboard/turnkeyboard/blob/main/src/cdd/generic/swdm.h)).
The driver is based on `util/swdm.h`, the same file as [`src/lib/swdm/swdm.h`](src/lib/swdm/swdm.h) here.
Its row in the device's config table selects one of two transports:

- **Software UART** on one pin: 250 Bd from the 1 kHz `service()` of the device table, for SDM's 1-wire mode.
  It needs no UART and no task. The HAL calls the `service()` of every device from its tick hook, so there is no code to write.
- **Real UART**: a UART device of the board, any baud rate, 8N1, with separate RX and TX lines, for SDM's 2-wire mode.
  A worker task, created by the driver's `init()`, opens the device and answers the requests.

You only configure the driver in the board's `hal_config.h`. This is the software UART on PC1:

```cpp
// 1. the driver header, next to the other CDD includes
#include "cdd/generic/swdm.h"

// 2. dio table: the line is an open-drain output, released (high) at start, positive polarity
MCU_CONFIG_BEGIN(dio)
//            port               bit  init value                function                  direction                  driver                   speed                    input character             polarity
  ...
  MCU_CONFIG( mcu::dio::port_C,   1,  mcu::dio::pin_init_high,  mcu::dio::pin_fcn_io,     mcu::dio::pin_dir_output,  mcu::dio::pin_drv_odpu,  mcu::dio::pin_spd_norm,  mcu::dio::pin_inp_default,  mcu::dio::pin_pol_pos )  // PC1: SWDM line
  ...
MCU_CONFIG_END

// 3. the swdm row: the pin of the line (row index = unit id)
CDD_CONFIG_BEGIN(swdm)
//              port              bit
  CDD_CONFIG( { mcu::dio::port_C,   1 } )                             // software UART on PC1
//CDD_CONFIG( { drv::port_none,     0 }, hal::dev::com1, 115200UL )   // or: real UART com1 at 115200 Bd
CDD_CONFIG_END

// 4. device table: a handle for the driver, anywhere after dio
HAL_CONFIG_BEGIN
  ...
  HAL_CONFIG( swdm,    cdd::swdm,          0  )   // single wire debug monitor
HAL_CONFIG_END
```

- The NUCLEO-F401RE, STM32F4DISCOVERY and STM32F401C-DISCO boards already have steps 1 and 3, with PC1 as the line.
  Their device table row is commented out because the apps do not use it. Remove the `//` in front of
  `HAL_CONFIG( swdm, ...)`, and make sure no other dio row or device uses PC1.
- The dio row must have positive polarity: the driver sets `true` to release the line. `pin_drv_odpu` uses the internal
  pull-up; with an external pull-up, `pin_drv_od` is enough.
- For the real UART, use the second row instead: `drv::port_none` as the pin, then the UART device and its baud rate
  (`0` keeps the device's parameters). Step 2 is not needed then. In SDM, select the same baud rate and 2-wire mode.
  The stack of the worker task is set by `CDD_SWDM_STACK`.
- turnkeyboard builds with debug information. Open the ELF from `out/<board>-<app>/bin/<app>.elf` in SDM, for example after `.\tkb build NUCLEO-F401RE-blinky`.
- Every global or static variable of the app can be watched or altered.

### Add the client to any other firmware

Copy [`src/lib/swdm/swdm.h`](src/lib/swdm/swdm.h) into the firmware; it needs nothing else. For the software UART,
derive a class from `swdm::uart`, implement the two pin functions, and call `service()` every millisecond:

```cpp
#include "swdm.h"

class board_swdm final : public swdm::uart
{
protected:
  bool get_line() const override { return gpio_read(SWDM_PIN); }          // true = high (idle)
  void set_line(bool high) const override { gpio_write(SWDM_PIN, high); } // open drain, high = released
};

static board_swdm g_swdm;
volatile std::uint32_t g_counter;   // something to watch

extern "C" void SysTick_Handler()   // 1 kHz
{
  g_swdm.service();
  ++g_counter;
}
```

With a hardware UART (any baud rate, 8N1, separate RX and TX lines, SDM's 2-wire mode), use `swdm::client`, the
protocol without the software UART. Feed it every received byte:

```cpp
#include "swdm.h"

static swdm::client g_swdm;

void uart_received(std::uint8_t data)   // every received byte, from the RX interrupt or a task
{
  if (g_swdm.receive(data)) {           // a request was executed: send the response
    std::uint8_t tx;
    while (g_swdm.transmit(tx)) {
      uart_send(tx);
    }
  }
}
```

- Build the firmware with debug information (`-g`). **SDM needs the DWARF data in the ELF file**.
- The client accepts addresses up to 32 bit. Define `SWDM_64_BIT_ADDRESS_SUPPORT` before the include for a 64-bit target.
- The software UART samples each bit 4 times, so the baud rate is the tick rate / 4. A 1 ms tick gives 250 Bd.
- With a hardware UART, call `g_swdm.reset()` on a framing error, so the client waits for the next request.

### 2. Wire the target to a USB-UART adapter

1-wire mode needs one signal line plus GND:

```
 MCU pin (open drain) ──┬──[4.7k]── VCC        pull-up
                        ├────────── RX         USB-UART adapter, same logic level as the MCU
                        └───►|───── TX         Schottky diode, cathode at TX
 GND ────────────────────────────── GND
```

The adapter receives its own request bytes (the echo) before the response. SDM checks the echo byte by
byte, so collisions and wiring faults are detected. Use 2-wire mode for an adapter that does not echo
the request bytes.

### 3. Monitor

```powershell
sdm firmware.elf
```

1. **Target → Settings** (Ctrl+,): select the serial port, 250 Bd and 1-wire.
2. Find `g_counter` in the symbol tree (type in the filter box) and double-click it to add it to the monitor list.
3. **Connect** (Ctrl+K), then **Start Polling** (F5). The value counts up.
4. Double-click the *Value* cell, type `0` and press Enter to write to the target.
5. **File → Save Monitor List** (Ctrl+S) stores the list as `*.sdm.json`. Next time, open it directly: `sdm counter.sdm.json`.

At 250 Bd a 4-byte read takes about half a second (13 bytes on the wire). A faster tick on the target
gives a proportionally faster baud rate.

#### Action buttons

Firmware often has variables that you set to a value to trigger something: a reset flag, a start command, a mode.
An action button writes such a value with one click. The buttons have their own **Actions** toolbar, which appears
when the monitor list has buttons.

- Right-click a symbol in the tree or a row in the monitor list and choose **Configure as Button**.
  You can also use **Target → Action Buttons**, or right-click the Actions toolbar.
- **Target** is a symbol path such as `g_cmd.reset`, `g_motor.cfg.speed` or `buf[3]`.
  Its address and type come from the ELF.
- The target can also be an address, such as `0x0000F010`. An address needs a **Type**: `uint8` to `uint64`,
  `int8` to `int64`, `float` or `double`. The byte order comes from the ELF, or is little-endian without an ELF.
- **Value** is entered as in the *Value* column: `1`, `0x10`, `0b101`, `-5`, `2.5`, `'c'`, `true`, or an enum name.
- Each button has a label, an icon from the built-in set and a color. The dialog checks the target and the value
  against the loaded ELF and shows a preview of the button.

A click writes the value like a *Value* cell edit, and the status bar confirms it. An aligned 1, 2, 4 or 8 byte
value is written with one type access, so the target sees it change at once. A button is disabled while SDM is
not connected or the list is read-only. It is also disabled when its target is missing from the ELF or cannot
be written (a bitfield), or when the value does not parse. The tooltip says why.

### 4. SWDM over CAN

The same SWDM requests and responses also run over CAN:

- **Request:** SDM splits the request bytes into classic 8-byte data frames with the *request ID*. A frame that is
  not full is padded with `0x00`. Every request starts in a new frame.
- **Response:** the target answers with frames on the *response ID*, padded the same way. SDM ignores the padding
  after the response's CRC, and frames with other IDs.
- **IDs:** 11-bit by default, or 29-bit (extended frame format).

In SDM, pick the CAN interface in the port box. It lists the serial ports and then every CAN interface the
adapters report, as `plugin:interface`, for example `peakcan:usb0`, `vectorcan:can0` or `socketcan:can0`. You can
also type one. Then set the CAN parameters in **Target → Settings**:

- **Bitrate**: the bitrate of the bus, or *Interface default*, which leaves it as it is (SocketCAN set up with `ip link`).
- **Request ID** and **Response ID**, in hex. SDM does not connect until both are set.
- **29-bit IDs** for the extended frame format.
- **Timeout margin**: the latency of the CAN adapter, added to the 100 ms response time of the client.

SDM uses [Qt SerialBus](https://doc.qt.io/qt-6/qtcanbus-backends.html) and ships its plugins. The adapter driver comes
from the vendor: PCAN-Basic for PEAK, the XL Driver Library for Vector, and so on. Kvaser and Ixxat adapters are not
supported by Qt SerialBus.

In the firmware, feed the payload of every request frame into `swdm::client::receive()`. When it returns `true`,
send the response at once, and drop the rest of that frame:

```cpp
#include "swdm.h"

#include <cstring>

static swdm::client g_swdm;

void can_received(const std::uint8_t* data, std::uint8_t length)   // a frame with the request id
{
  for (std::uint8_t i = 0U; i < length; ++i) {
    if (g_swdm.receive(data[i])) {             // request complete and executed
      std::uint8_t frame[8] = { 0U };          // padded with 0x00
      std::uint8_t n = 0U;
      std::uint8_t b;
      while (g_swdm.transmit(b)) {
        frame[n++] = b;
        if (n == 8U) {
          can_send(RESPONSE_ID, frame, 8U);
          std::memset(frame, 0, sizeof(frame));
          n = 0U;
        }
      }
      if (n != 0U) {
        can_send(RESPONSE_ID, frame, 8U);
      }
      return;                                  // the rest of the frame is padding
    }
  }
}
```

The client must get no more bytes while its response is pending: a byte fed into `receive()` before `transmit()`
has sent the response discards it. Between requests, the client ignores everything but the request sync `0x55`, so
the `0x00` padding is harmless there.

### 5. Use the protocol master in your own tools

The master is in the same header. Copy `swdm.h` into your tool.
It does no I/O itself: you send the bytes it returns, and feed it every byte you receive.

```cpp
#include "swdm.h"

swdm::master m(true);                                  // 1-wire: expects the echo first
swdm::request r;
r.address = 0x20000100U;                               // &g_counter
r.length  = 4U;
r.acc     = swdm::access::type;                        // one 32-bit value, MSB first
r.width   = swdm::min_addr_width(r.address, r.length); // 16/24/32/64 bit address

// bytes at 250 Bd + 100 ms response time of the client + 20 ms latency of the USB adapter
const auto deadline = now_ms() + swdm::transaction_time_ms(r, 250U, 20U);
uart_write(m.begin(r));                                // request bytes
while (m.state() == swdm::status::pending) {
  if (auto b = uart_read_byte()) {
    m.feed(*b);                                        // echo, then response
  }
  else if (now_ms() > deadline) {
    m.timeout();
  }
}
if (m.state() == swdm::status::ok) {
  const auto counter = static_cast<std::uint32_t>(swdm::from_big_endian(m.data()));
}
```

## Protocol

| Frame    | Layout                                                                                                                                   |
| -------- | ---------------------------------------------------------------------------------------------------------------------------------------- |
| request  | `0x55` · mode · address (2/3/4/8 bytes, big-endian) · data (write only, 1–16 bytes) · crc                                         |
| response | `0xAA` · data (read only, 1–16 bytes) · crc. A write is answered with `0xAA 0x00`                                                 |
| mode     | bit 0–3: length − 1 · bit 4–5: address width · bit 6: type access (1/2/4/8 bytes, MSB first) · bit 7: write                        |
| crc      | CRC-8/MAXIM (reflected poly 0x8C, init 0, no final XOR). The request CRC covers mode, address and data; the response CRC covers the data |

The line is idle high. After about 40 ms of idle line the client resets its receiver. SDM leaves this gap
after every error, so the client resynchronizes.

The client starts its response within 100 ms (`SWDM_MAX_RESPONSE_TIME`). `transaction_time_ms()` adds this to the
time of the bytes on the wire. On top, SDM adds the *timeout margin* of its settings (default 20 ms) for the latency
of the USB-UART adapter.

Over CAN, the timeout is the 100 ms response time of the client plus the CAN timeout margin and the time of the
longest transaction on the bus (7 frames). There is no echo, and the bytes of a frame arrive together.

## Building

Requirements: a C++20 compiler (Visual Studio 2022 or newer, Xcode 15+, or GCC 11+/Clang 14+), CMake ≥ 3.24,
and Ninja on macOS and Linux. The `msvc` preset uses the newest Visual Studio that your CMake knows. **You do not need to install Qt.** On the first configure, CMake downloads the
official prebuilt Qt (qtbase, qtserialport and qtserialbus) from download.qt.io into `.deps/`, about 60 MB. Python is not needed.

```powershell
cmake --preset msvc
```

```powershell
cmake --build --preset msvc-release
```

```powershell
ctest --preset msvc-release
```

On macOS and Linux, use the `macos` and `linux` presets the same way (`cmake --preset linux`,
`cmake --build --preset linux-release`, `ctest --preset linux-release`). On Linux, the Qt runtime needs the
usual X11/xcb and OpenGL packages; the package list is in [`.github/workflows/ci.yml`](.github/workflows/ci.yml).

| CMake variable / env          | Meaning                                                                                               |
| ----------------------------- | ----------------------------------------------------------------------------------------------------- |
| `SDM_QT_DIR`                | Use an existing Qt 6 installation (the prefix that holds `lib/cmake/Qt6`) instead of downloading Qt |
| `SDM_QT_VERSION`            | Qt version to download (default 6.12.1)                                                               |
| `SDM_DEPS_CACHE` (also env) | Download cache directory, shared between checkouts                                                    |
| `SDM_BUILD_TESTS`           | Build the unit tests (default ON)                                                                     |
| `SDM_SYSTEM_LIBELF`         | Linux: use the system libelf (elfutils) instead of the bundled one                                    |
| `SDM_DEPLOY_ON_BUILD`       | Windows: run windeployqt after the build, so `sdm.exe` starts from the build folder (default ON)    |

`cmake --install build/<preset> --config Release --prefix <dir>` installs SDM together with the Qt runtime.
CI builds a zip (Windows), a dmg (macOS) and a tar.gz (Linux) this way. They are attached to every CI run as artifacts.

## Monitor list format

```json
{
  "format": "sdm-monitor",
  "version": 1,
  "elf": "../build/firmware.elf",
  "transport": "serial",
  "serial":   { "port": "COM5", "baud": 250, "wire": 1, "timeoutMarginMs": 20 },
  "can":      { "plugin": "peakcan", "device": "usb0", "bitrate": 500000, "requestId": "0x601",
                "responseId": "0x581", "extendedIds": false, "timeoutMarginMs": 20 },
  "protocol": { "addressWidth": "auto", "mergeAdjacent": true },
  "readOnly": false,
  "items": [
    { "symbol": "g_motor.speed", "format": "dec" },
    { "symbol": "app::g_sensor.raw", "format": "hex" },
    { "symbol": "g_matrix[1][2]", "format": "auto" }
  ],
  "actions": [
    { "label": "Reset", "target": "g_cmd.reset", "value": "1", "color": "#e5484d", "icon": "power" },
    { "label": "Mode 2", "target": "0x0000F010", "type": "uint16", "value": "2", "color": "#3ddc84", "icon": "play" }
  ]
}
```

- `elf` is relative to the JSON file.
- `transport` is `serial` or `can` and selects the section that is used. A file without it uses the serial line.
  The `can` section is written once CAN was set up. The IDs are hex strings.
- `addressWidth` is `auto`, `16`, `24`, `32` or `64`. `format` is `auto`, `dec`, `hex`, `bin` or `char`.
- `actions` holds the action buttons and is only written when the list has buttons. `type` is only set for an
  address target: a symbol brings its type from the ELF. `icon` is one of `play`, `pause`, `stop`, `power`, `reset`,
  `bolt`, `flag`, `bell`, `check`, `cross`, `plus`, `minus`, `up`, `down` and `star`, or empty for no icon.
- Unknown keys are kept and written back unchanged, so newer versions and other tools can extend the format.

Symbol paths:

- Members are joined with `.`, and array elements use `[n]`.
- Names are C++-qualified with `::`, for example `ns::Class::member`, or `func::s_static` for a function-local static.
- A file-local static that exists in several files gets `@file.c`, for example `s_count@uart.c`.

## Source layout

```
src/lib/swdm      swdm.h: SWDM master, client and software UART in one header (MIT, C++11, no dependencies), shared with turnkeyboard
src/lib/libelf    bundled libelf (LGPL-2.0), version in version.json
src/lib/libdwarf  bundled libdwarf (LGPL-2.1), version in version.json
src/util          byte order helpers, application settings
src/core          ELF/DWARF reader, symbol database, value codec, monitor list, read planner, JSON files
src/io            serial and CAN transport, SWDM link (timeouts, echo, recovery), poller
src/view          main window, symbol tree, monitor list, settings dialog, action buttons
tests             unit tests, bit-level simulation of the original client (swdm::uart), test ELFs
```

Each bundled library has a `version.json` with its upstream version, licence and homepage. `localFiles` lists
the files that belong to SDM, everything else is upstream code. CMake takes the version from `version.json` and
stops if the library's own sources state another one (`VERSION` for libelf, `DW_LIBDWARF_VERSION` in
`libdwarf.h`), so update `version.json` together with the sources.


## Releases

Releases are made by [release-please](https://github.com/googleapis/release-please) from
[Conventional Commits](https://www.conventionalcommits.org/) on `main`: `fix:` bumps the patch version,
`feat:` the minor version, and `feat!:` or a `BREAKING CHANGE:` footer the major version.
release-please keeps a release PR up to date with the next version (`CMakeLists.txt`, `version.txt`) and `CHANGELOG.md`.
Merging it tags `vX.Y.Z` and publishes the GitHub release. The CI workflow then attaches the Windows, macOS and Linux packages.
The first release is 1.0.0. The version in `CMakeLists.txt` is the one SDM shows in **Help → About** and with `--version`.

Every release has these prebuilt packages, each with the Qt runtime and the CAN plugins:

| Package | Contents |
|---|---|
| `sdm-windows-x64.zip` | `bin/sdm.exe` with the Qt and MSVC runtime, no installation needed |
| `sdm-macos-universal.dmg` | `sdm.app` for Apple Silicon and Intel, macOS 13 or newer |
| `sdm-linux-x64.tar.gz` | `bin/sdm` with the Qt libraries, built on Ubuntu 24.04 |

The packages are not signed by a publisher. Windows SmartScreen may ask once (**More info → Run anyway**).
macOS needs a few more steps, see below.


### Starting SDM on macOS

The macOS app has only an ad-hoc signature: it is not signed with an Apple Developer ID and not notarized by Apple.
So Gatekeeper blocks the first start, and you have to allow SDM once for each version you download:

1. Open `sdm-macos-universal.dmg` and drag `sdm.app` into **Applications**.
2. Start SDM from **Applications**. macOS reports that it cannot verify that "sdm" is free of malware.
   Click **Done**, not **Move to Trash**.
3. Open **System Settings → Privacy & Security** and scroll down to **Security**. Next to the message that "sdm" was
   blocked, click **Open Anyway**, and confirm with your password or Touch ID. The button is shown for about an hour
   after the blocked start.
4. Start SDM again and confirm with **Open** (or **Open Anyway**). From then on, SDM starts normally.

On macOS 13 and 14 there is a shortcut: Control-click `sdm.app`, choose **Open**, and confirm with **Open**.
Since macOS 15, this shortcut no longer works, so use the steps above.

If macOS instead reports that "sdm" is damaged and can't be opened, remove the download quarantine in the Terminal
and start SDM again:

```sh
xattr -dr com.apple.quarantine /Applications/sdm.app
```


## License

SDM is licensed under the GNU General Public License v3.0 or later (see [LICENSE](LICENSE)).
The bundled libelf and libdwarf are LGPL (see their folders). Qt is used under the LGPL/GPL.
[`src/lib/swdm/swdm.h`](src/lib/swdm/swdm.h) is licensed under the MIT License (see its header). It is the same file
as `src/gen/util/swdm.h` in turnkeyboard.
