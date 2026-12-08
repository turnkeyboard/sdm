// SPDX-License-Identifier: GPL-3.0-or-later
// C++ test variables for the SDM ELF/DWARF reader tests (see build_test_elfs.sh).

#include <cstdint>

namespace app {

struct Base {
  std::int32_t id;
};

class Sensor : public Base {
public:
  float         value;
  static std::uint32_t instances;
  std::uint16_t raw;
};

std::uint32_t Sensor::instances = 2;
Sensor g_sensor = { { 7 }, 1.5f, 300 };

namespace {
int hidden = 3;
}

enum class Mode : std::uint8_t { Off = 0, On = 1, Auto = 2 };
Mode g_mode = Mode::Auto;

int tick()
{
  static int s_ticks = 11;
  return ++s_ticks;
}

} // namespace app

int main()
{
  return app::g_sensor.raw + app::hidden + app::tick() + static_cast<int>(app::g_mode);
}
