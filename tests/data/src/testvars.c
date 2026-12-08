/* SPDX-License-Identifier: GPL-3.0-or-later
 * Test variables for the SDM ELF/DWARF reader tests (see build_test_elfs.sh).
 * All checked variables are initialized, so their image is in .data. */

#include <stdbool.h>
#include <stdint.h>

typedef enum { STATE_IDLE = 0, STATE_RUN = 1, STATE_ERROR = 5, STATE_NEG = -2 } state_t;

typedef struct {
  uint8_t  mode;
  uint16_t limit;
} config_t;

typedef struct {
  config_t cfg;
  float    speed;
  state_t  state;
  int32_t  position;
  uint8_t  flags_a : 3;
  uint8_t  flags_b : 5;
  uint16_t raw     : 12;
  int16_t  delta   : 4;
  union {
    uint32_t u32;
    float    f32;
  };
  char     name[8];
  double   values[3];
} motor_t;

motor_t g_motor = { { 1, 1000 }, 12.5f, STATE_RUN, -1234, 5, 17, 0xABC, -3, { 0x11223344U }, "M1", { 1.0, 2.0, 3.0 } };
uint32_t g_counter = 42;
int16_t  g_matrix[2][3] = { { 1, 2, 3 }, { 4, 5, -6 } };
volatile bool g_enabled = true;
uint8_t  g_big_array[250] = { 1 };
static uint16_t s_local = 7;
const char* g_text = "hello";
int64_t  g_i64 = -5;
uint64_t g_u64 = 0x1122334455667788ULL;
double   g_double = 3.25;
state_t  g_state = STATE_NEG;

int counter_func(void)
{
  static int s_calls = 3;
  return ++s_calls + s_local;
}
