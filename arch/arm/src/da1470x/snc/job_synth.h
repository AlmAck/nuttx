/****************************************************************************
 * arch/arm/src/da1470x/snc/job_synth.h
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

#ifndef __ARCH_ARM_SRC_DA1470X_SNC_JOB_SYNTH_H
#define __ARCH_ARM_SRC_DA1470X_SNC_JOB_SYNTH_H

/****************************************************************************
 * Included Files
 ****************************************************************************/

#include <stdint.h>

/****************************************************************************
 * Pre-processor Definitions
 ****************************************************************************/

#define SNC_SYNTH_COUNTER_MOD  1000   /* x runs 0..999 */
#define SNC_SYNTH_SINE_PERIOD  64     /* Samples in one turn of y */
#define SNC_SYNTH_SINE_AMPL    2000   /* mm/s^2 */
#define SNC_SYNTH_GRAVITY      9807   /* mm/s^2 */

/****************************************************************************
 * Public Function Prototypes
 ****************************************************************************/

/* The sample with this index, as x, y and z in mm/s^2 */

void snc_synth_accel(uint32_t index, int16_t xyz[3]);

#endif /* __ARCH_ARM_SRC_DA1470X_SNC_JOB_SYNTH_H */
