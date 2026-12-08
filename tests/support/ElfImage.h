// SPDX-License-Identifier: GPL-3.0-or-later
// This file is part of SDM - Serial Debug Monitor.
//
// Initial memory image of an ELF file (section contents), used by the tests to check
// decoded variables against their initial values without a target.

#ifndef SDM_TEST_ELFIMAGE_H
#define SDM_TEST_ELFIMAGE_H

#include <QByteArray>
#include <QString>

#include <cstdint>
#include <vector>

namespace test {

class ElfImage
{
public:
  bool load(const QString& path, QString* error = nullptr);

  // Relocatable object (ET_REL): addresses are offsets in the .data section
  bool relocatable() const { return relocatable_; }

  // Bytes at [address, address + size), empty if not fully inside one initialized section
  QByteArray read(std::uint64_t address, std::uint64_t size) const;

private:
  struct Section
  {
    QString       name;
    std::uint64_t address = 0;
    QByteArray    data;
  };

  bool relocatable_ = false;
  std::vector<Section> sections_;
};

} // namespace test

#endif
