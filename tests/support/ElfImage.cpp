// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.

#include "ElfImage.h"

#include <QFile>

#if defined(SDM_SYSTEM_LIBELF)
#include <gelf.h>
#include <libelf.h>
#else
#include <libelf/gelf.h>
#include <libelf/libelf.h>
#endif

namespace test {

bool ElfImage::load(const QString& path, QString* error)
{
  sections_.clear();
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) {
    if (error) {
      *error = f.errorString();
    }
    return false;
  }
  QByteArray file = f.readAll();

  elf_version(EV_CURRENT);
  Elf* elf = elf_memory(file.data(), static_cast<std::size_t>(file.size()));
  if (!elf || elf_kind(elf) != ELF_K_ELF) {
    if (elf) {
      elf_end(elf);
    }
    if (error) {
      *error = QStringLiteral("not an ELF file");
    }
    return false;
  }

  GElf_Ehdr eh {};
  gelf_getehdr(elf, &eh);
  relocatable_ = eh.e_type == ET_REL;

  std::size_t shstrndx = 0;
  elf_getshstrndx(elf, &shstrndx);

  Elf_Scn* scn = nullptr;
  while ((scn = elf_nextscn(elf, scn)) != nullptr) {
    GElf_Shdr sh {};
    if (!gelf_getshdr(scn, &sh) || sh.sh_type != SHT_PROGBITS || !(sh.sh_flags & SHF_ALLOC)) {
      continue;
    }
    const char* name = elf_strptr(elf, shstrndx, sh.sh_name);
    Section s;
    s.name    = QString::fromLatin1(name ? name : "");
    s.address = sh.sh_addr;
    if (Elf_Data* d = elf_rawdata(scn, nullptr); d && d->d_buf) {
      s.data = QByteArray(static_cast<const char*>(d->d_buf), static_cast<qsizetype>(d->d_size));
    }
    sections_.push_back(std::move(s));
  }
  elf_end(elf);
  return true;
}


QByteArray ElfImage::read(std::uint64_t address, std::uint64_t size) const
{
  for (const Section& s : sections_) {
    if (relocatable_ && s.name != QLatin1String(".data")) {
      continue;
    }
    const std::uint64_t base = relocatable_ ? 0U : s.address;
    if (address >= base && address + size <= base + static_cast<std::uint64_t>(s.data.size())) {
      return s.data.mid(static_cast<qsizetype>(address - base), static_cast<qsizetype>(size));
    }
  }
  return {};
}

} // namespace test
