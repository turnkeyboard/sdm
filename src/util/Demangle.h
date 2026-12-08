// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// Small demangler for Itanium C++ ABI symbol names (GCC, Clang), output like c++filt.
// Covers what shows up as data objects in the ELF symbol table: vtables, typeinfo, guard
// variables and (function) static variables with their nested, local and template names.
// Anything it does not understand is reported as not demangled.

#ifndef SDM_UTIL_DEMANGLE_H
#define SDM_UTIL_DEMANGLE_H

#include <QString>

#include <optional>
#include <string>
#include <string_view>

namespace util {

// "_ZTVN3mcu4uartE" -> "vtable for mcu::uart". A leading extra '_' ("__Z...", added by some
// toolchains, e.g. Renesas RX and Mach-O) is accepted. std::nullopt if not mangled or not supported.
std::optional<std::string> demangle(std::string_view symbol);

// demangle() for QString, returns the symbol itself if it cannot be demangled
QString demangled(const QString& symbol);

} // namespace util

#endif // SDM_UTIL_DEMANGLE_H
