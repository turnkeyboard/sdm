#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds the test ELF files for tst_elf from the sources in src/.
# Needs gcc, g++ and clang (with ARM targets), e.g. on Ubuntu or in WSL:
#   sh tests/data/build_test_elfs.sh
set -e
cd "$(dirname "$0")"
S=src
CFLAGS="-O0 -fno-common -fno-pie -no-pie"

# x86-64, linked, gcc with DWARF 5 / 4 / 2 (DWARF 2 uses DW_AT_bit_offset for bitfields)
gcc $CFLAGS -gdwarf-5 -o gcc_x64_dwarf5.elf $S/testvars.c $S/testvars2.c
gcc $CFLAGS -gdwarf-4 -o gcc_x64_dwarf4.elf $S/testvars.c $S/testvars2.c
gcc $CFLAGS -gdwarf-2 -gstrict-dwarf -o gcc_x64_dwarf2.elf $S/testvars.c $S/testvars2.c

# x86-64, linked, clang DWARF 5 (DW_OP_addrx / .debug_addr)
clang -O0 -fno-common -fno-pie -no-pie -gdwarf-5 -o clang_x64_dwarf5.elf $S/testvars.c $S/testvars2.c

# C++: namespaces, classes, inheritance, static members
g++ -O0 -fno-pie -no-pie -gdwarf-4 -o gcc_x64_cpp.elf $S/testvars_cpp.cpp
# same with LTO: definitions in "<artificial>" CUs refer to the early debug info (abstract origin chain)
g++ -O0 -flto -fno-pie -no-pie -gdwarf-4 -o gcc_x64_cpp_lto.elf $S/testvars_cpp.cpp

# ARM Cortex-M (32 bit), relocatable objects, little and big endian
clang --target=thumbv7em-none-eabi -mcpu=cortex-m4 -O0 -fno-common -gdwarf-4 -c -o clang_thumb_le.o $S/testvars.c
clang --target=thumbebv7em-none-eabi -mcpu=cortex-m4 -O0 -fno-common -gdwarf-4 -c -o clang_thumb_be.o $S/testvars.c

ls -l *.elf *.o
