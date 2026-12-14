/****************************************************************************
 * arch/arm/src/da1470x/snc/job_synth.c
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

/* A made-up accelerometer.  It stands where a real sensor's job will, so
 * that everything after the measurement -- batching, time stamps, the
 * mailbox, the driver on the M33 and whatever reads from it -- can be
 * checked before a sensor exists, and checked from the values alone:
 *
 *   x  the sample's index modulo 1000, so order and loss show at once
 *   y  a sine of 64 samples to the turn, so spacing shows as a shape
 *   z  gravity, constant
 *
 * This file is the model for the detectors that will follow it: integer
 * arithmetic only, no register access and no header but <stdint.h>, so
 * the same source builds for the controller and for a test on a host.
 */

/****************************************************************************
 * Included Files
 ****************************************************************************/

#include <stdint.h>

#include "job_synth.h"

/****************************************************************************
 * Private Data
 ****************************************************************************/

/* SNC_SYNTH_SINE_AMPL * sin(2 * pi * i / 64) for the first quarter turn */

static const int16_t g_quarter[SNC_SYNTH_SINE_PERIOD / 4 + 1] =
{
  0, 196, 390, 581, 765, 943, 1111, 1269, 1414,
  1546, 1663, 1764, 1848, 1914, 1962, 1990, 2000
};

/****************************************************************************
 * Public Functions
 ****************************************************************************/

void snc_synth_accel(uint32_t index, int16_t xyz[3])
{
  uint32_t phase = index % SNC_SYNTH_SINE_PERIOD;
  uint32_t quarter = SNC_SYNTH_SINE_PERIOD / 4;
  int16_t sine;

  if (phase <= quarter)
    {
      sine = g_quarter[phase];
    }
  else if (phase <= 2 * quarter)
    {
      sine = g_quarter[2 * quarter - phase];
    }
  else if (phase <= 3 * quarter)
    {
      sine = -g_quarter[phase - 2 * quarter];
    }
  else
    {
      sine = -g_quarter[4 * quarter - phase];
    }

  xyz[0] = (int16_t)(index % SNC_SYNTH_COUNTER_MOD);
  xyz[1] = sine;
  xyz[2] = SNC_SYNTH_GRAVITY;
}
