// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include "ElfReader.h"

#include <QFile>

#if defined(SDM_SYSTEM_LIBELF)
#include <gelf.h>
#include <libelf.h>
#else
#include <libelf/gelf.h>
#include <libelf/libelf.h>
#endif

#include <cstring>
#include <memory>

namespace core {

namespace {
  constexpr std::uint64_t shfCompressed = 0x800U;   // SHF_COMPRESSED (not known to libelf 0.8)

  struct ElfDeleter {
    void operator()(Elf* e) const { if (e) elf_end(e); }
  };

  void setError(QString* error, const QString& msg)
  {
    if (error) {
      *error = msg;
    }
  }
}


QString ElfReader::machineName(int machine)
{
  switch (machine) {
    case 3   : return QStringLiteral("x86");
    case 8   : return QStringLiteral("MIPS");
    case 20  : return QStringLiteral("PowerPC");
    case 21  : return QStringLiteral("PowerPC64");
    case 40  : return QStringLiteral("ARM");
    case 42  : return QStringLiteral("SuperH");
    case 44  : return QStringLiteral("TriCore");
    case 62  : return QStringLiteral("x86-64");
    case 83  : return QStringLiteral("AVR");
    case 87  : return QStringLiteral("V850");
    case 88  : return QStringLiteral("M32R");
    case 94  : return QStringLiteral("Xtensa");
    case 105 : return QStringLiteral("MSP430");
    case 113 : return QStringLiteral("Altera Nios II");
    case 173 : return QStringLiteral("Renesas RX");
    case 183 : return QStringLiteral("AArch64");
    case 189 : return QStringLiteral("MicroBlaze");
    case 199 : return QStringLiteral("Renesas RL78");
    case 243 : return QStringLiteral("RISC-V");
    default  : return QStringLiteral("machine %1").arg(machine);
  }
}


QString ElfReader::machineName() const
{
  return machineName(machine_);
}


bool ElfReader::load(const QString& path, QString* error)
{
  *this = ElfReader();

  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) {
    setError(error, QStringLiteral("cannot open %1: %2").arg(path, file.errorString()));
    return false;
  }
  // libelf works on a private, writable copy of the image
  QByteArray image = file.readAll();
  if (image.size() < 16 || std::memcmp(image.constData(), "\x7f" "ELF", 4) != 0) {
    setError(error, QStringLiteral("%1 is not an ELF file").arg(path));
    return false;
  }

  if (elf_version(EV_CURRENT) == EV_NONE) {
    setError(error, QStringLiteral("libelf initialization failed"));
    return false;
  }
  std::unique_ptr<Elf, ElfDeleter> elf(elf_memory(image.data(), static_cast<size_t>(image.size())));
  if (!elf || elf_kind(elf.get()) != ELF_K_ELF) {
    setError(error, QStringLiteral("libelf: %1").arg(QString::fromLocal8Bit(elf_errmsg(-1))));
    return false;
  }

  GElf_Ehdr ehdr;
  if (!gelf_getehdr(elf.get(), &ehdr)) {
    setError(error, QStringLiteral("libelf: %1").arg(QString::fromLocal8Bit(elf_errmsg(-1))));
    return false;
  }
  class_   = (ehdr.e_ident[EI_CLASS] == ELFCLASS64) ? 64 : 32;
  endian_  = (ehdr.e_ident[EI_DATA] == ELFDATA2MSB) ? util::Endian::Big : util::Endian::Little;
  machine_ = ehdr.e_machine;

  // section header string table index
  size_t shstrndx = ehdr.e_shstrndx;
#if defined(SDM_SYSTEM_LIBELF)
  elf_getshdrstrndx(elf.get(), &shstrndx);
#endif

  Elf_Scn* scn = nullptr;
  while ((scn = elf_nextscn(elf.get(), scn)) != nullptr) {
    GElf_Shdr shdr;
    if (!gelf_getshdr(scn, &shdr)) {
      continue;
    }
    if (const char* name = elf_strptr(elf.get(), shstrndx, shdr.sh_name)) {
      const QByteArray n(name);
      if (n == ".debug_info" || n == ".zdebug_info") {
        hasDebugInfo_ = true;
        if (n.startsWith(".z") || (shdr.sh_flags & shfCompressed)) {
          compressedDebug_ = true;
        }
      }
    }
    if (shdr.sh_type != SHT_SYMTAB) {
      continue;
    }
    Elf_Data* data = elf_getdata(scn, nullptr);
    if (!data || shdr.sh_entsize == 0) {
      continue;
    }
    const size_t count = shdr.sh_size / shdr.sh_entsize;
    for (size_t i = 0; i < count; ++i) {
      GElf_Sym sym;
      if (!gelf_getsym(data, static_cast<int>(i), &sym)) {
        continue;
      }
      if (GELF_ST_TYPE(sym.st_info) != STT_OBJECT || sym.st_size == 0 || sym.st_shndx == SHN_UNDEF) {
        continue;
      }
      const char* name = elf_strptr(elf.get(), shdr.sh_link, sym.st_name);
      if (!name || !*name) {
        continue;
      }
      ElfSymbol s;
      s.name    = QString::fromUtf8(name);
      s.address = sym.st_value;
      s.size    = sym.st_size;
      s.global  = GELF_ST_BIND(sym.st_info) != STB_LOCAL;
      objects_.push_back(std::move(s));
    }
  }
  return true;
}

} // namespace core
