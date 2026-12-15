/****************************************************************************
 * arch/arm/include/da1470x/snc_timebase.h
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Licensed to the Apache Software Foundation (ASF) under one or more
 * contributor license agreements.  See the NOTICE file distributed with
 * this work for additional information regarding copyright ownership.  The
 * ASF licenses this file to you under the Apache License, Version 2.0 (the
 * "License"); you may not use this file except in compliance with the
 * License.  You may obtain a copy of the License at
 *
 *   http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS, WITHOUT
 * WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.  See the
 * License for the specific language governing permissions and limitations
 * under the License.
 *
 ****************************************************************************/

/* The time the M33 and the sensor node controller have in common.
 *
 * The M33's system time is a count of the low power clock: a free running
 * 24 bit timer that the tickless driver extends to 64 bits in software.
 * The controller can read the same timer, so it stamps what it measures
 * with the raw 24 bit count and nothing else has to be shared: the M33
 * turns a raw count into a full one by looking for the latest moment, not
 * after now, whose low 24 bits match.
 *
 * That is exact as long as the stamp is resolved within one period of the
 * counter of being taken, 512 s at 32768 Hz.  SNC_TB_GUARD is half of
 * that.  Nothing here refuses a stamp: a caller that wants to be sure
 * compares snc_tb_age() with the guard and drops what looks older.  A
 * stamp from a little after 'now' looks a whole period old, so a caller
 * that can meet one has to resolve it from a later reading.
 *
 * The count is turned into time with the same function, and the same
 * rate, that produce the M33's own clock, so a stamp and a reading of
 * the system time (clock_systime_timespec(), CLOCK_BOOTTIME to user code)
 * are directly comparable and cannot round differently.
 * If the low power clock is an RC oscillator, both are off by the same
 * amount.
 *
 * Nothing here depends on NuttX or on the hardware; it builds anywhere
 * <stdint.h> exists.
 */

#ifndef __ARCH_ARM_INCLUDE_DA1470X_SNC_TIMEBASE_H
#define __ARCH_ARM_INCLUDE_DA1470X_SNC_TIMEBASE_H

/****************************************************************************
 * Included Files
 ****************************************************************************/

#include <stdint.h>

/****************************************************************************
 * Pre-processor Definitions
 ****************************************************************************/

#define SNC_TB_BITS     24
#define SNC_TB_PERIOD   (UINT32_C(1) << SNC_TB_BITS)
#define SNC_TB_MASK     (SNC_TB_PERIOD - 1)

/* A stamp further back than this is not resolved */

#define SNC_TB_GUARD    (SNC_TB_PERIOD / 2)

/****************************************************************************
 * Inline Functions
 ****************************************************************************/

/* How far behind 'now' a raw count lies, in counts, 0..SNC_TB_MASK */

static inline uint32_t snc_tb_age(uint64_t now, uint32_t raw)
{
  return ((uint32_t)now - raw) & SNC_TB_MASK;
}

/* The full count of a raw one taken no more than a period before 'now' */

static inline uint64_t snc_tb_resolve(uint64_t now, uint32_t raw)
{
  return now - snc_tb_age(now, raw);
}

/* A count as seconds and nanoseconds.  The seconds are split off before
 * the remainder is scaled, so neither product can overflow.
 */

static inline void snc_tb_count2time(uint64_t count, uint32_t hz,
                                     uint64_t *sec, uint32_t *nsec)
{
  uint64_t s = count / hz;

  *sec  = s;
  *nsec = (uint32_t)(((count - s * hz) * UINT64_C(1000000000)) / hz);
}

/* A count as microseconds, by way of the nanoseconds above and not
 * directly: this is what a reader of the clock gets when it turns a
 * struct timespec into microseconds, to the last digit.
 */

static inline uint64_t snc_tb_count2us(uint64_t count, uint32_t hz)
{
  uint64_t sec;
  uint32_t nsec;

  snc_tb_count2time(count, hz, &sec, &nsec);
  return sec * UINT64_C(1000000) + nsec / 1000;
}

/* A period in microseconds as counts, to the nearest, never less than 1 */

static inline uint32_t snc_tb_us2count(uint32_t us, uint32_t hz)
{
  uint64_t count = ((uint64_t)us * hz + 500000) / 1000000;

  return count == 0 ? 1 : (uint32_t)count;
}

#endif /* __ARCH_ARM_INCLUDE_DA1470X_SNC_TIMEBASE_H */
