/****************************************************************************
 * arch/arm/include/da1470x/audio.h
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

#ifndef __ARCH_ARM_INCLUDE_DA1470X_AUDIO_H
#define __ARCH_ARM_INCLUDE_DA1470X_AUDIO_H

/****************************************************************************
 * Included Files
 ****************************************************************************/

#include <stdint.h>

#include <nuttx/audio/audio.h>

/****************************************************************************
 * Pre-processor Definitions
 ****************************************************************************/

/* What the DA1470x audio paths offer beyond the standard audio interface.
 *
 * AUDIOIOC_DA1470X_GETFLOW
 *   Whether anything was lost between one buffer and the next.
 *
 *   The DMA moves one buffer at a time, and the interrupt that ends one
 *   starts the next, so with a buffer waiting in the queue nothing is
 *   lost: the gap is the length of that interrupt, tens of microseconds,
 *   and the converter's FIFO covers it.  When no buffer is waiting -- the
 *   application did not give one back in time -- nothing is captured
 *   until one arrives, and the samples of that time are gone.
 *
 *   The driver measures the time from the end of each buffer to the start
 *   of the next and reports what it has seen since the path was started.
 *   A buffer started more than 250 us after the one before it ended
 *   counts as late.  A reader that counts the buffers it is given can
 *   compare its count with 'last' and know which frame does not follow
 *   on from the one before, and by how much.
 *
 *   The converter also has overflow flags.  They were tried first and
 *   stayed clear on the kit while five sixths of the samples were being
 *   lost, so nothing here relies on them.
 */

#define AUDIOIOC_DA1470X_GETFLOW  _AUDIOIOC(0x80)  /* OUT: struct
                                                    * da1470x_audio_flow_s */

/****************************************************************************
 * Public Types
 ****************************************************************************/

struct da1470x_audio_flow_s
{
  uint32_t buffers;      /* Buffers started since the path was started */
  uint32_t late;         /* Of which were started late */
  uint32_t lost_us;      /* Time not captured before those, in total */
  uint32_t last;         /* The latest late buffer, counting from 1; 0 if
                          * there has been none */
  uint32_t last_us;      /* How late that one was */
  uint32_t max_us;       /* The longest gap before any buffer, late or
                          * not */
};

#endif /* __ARCH_ARM_INCLUDE_DA1470X_AUDIO_H */
