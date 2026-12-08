/* SPDX-License-Identifier: GPL-3.0-or-later
 * Second compilation unit: a file static with the same name as in testvars.c */

#include <stdint.h>

static uint16_t s_local = 9;

int counter_func(void);

int main(void)
{
  return counter_func() + s_local;
}
