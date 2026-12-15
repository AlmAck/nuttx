/****************************************************************************
 * arch/arm/src/da1470x/snc/app_input.c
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

/* Input firmware for the sensor node controller: the input job and
 * nothing else.  See job_input.c for what the job does.
 *
 * The pins are sampled every SNC_INPUT_SAMPLE_MS from the controller's
 * own timer, which runs only while something is being watched.
 */

/****************************************************************************
 * Included Files
 ****************************************************************************/

#include <nuttx/config.h>

#include "snc_rt.h"
#include "job_input.h"

/****************************************************************************
 * Private Data
 ****************************************************************************/

/* A message's payload is read as the structure it carries, so the buffer
 * has to be aligned like one.  The Cortex-M0+ faults on a word or a
 * halfword at an odd address.
 */

static uint8_t g_buf[SNC_MSG_MAX_PAYLOAD] __attribute__((aligned(4)));

/****************************************************************************
 * Public Functions
 ****************************************************************************/

int main(void)
{
  static const char hello[] = "input firmware up";
  uint32_t ticks_done = 0;

  snc_rt_init();
  snc_rt_ready();
  snc_send(SNC_MSG_LOG, hello, sizeof(hello) - 1);

  for (; ; )
    {
      uint16_t type;
      int len;

      snc_rt_wait();

      g_snc_cmd_pending = false;
      while (snc_ring_space(&g_snc_shared->to_m33) >=
             sizeof(struct snc_msg_hdr_s) + SNC_MSG_MAX_PAYLOAD &&
             (len = snc_recv(&type, g_buf, sizeof(g_buf))) >= 0)
        {
          if (snc_rt_system_message(type, g_buf, len))
            {
              continue;
            }

          if (type == SNC_INPUT_CONFIG &&
              len >= (int)sizeof(struct snc_input_config_s))
            {
              snc_input_configure((const struct snc_input_config_s *)g_buf);
              snc_timer_start(snc_input_watching() ?
                              SNC_INPUT_SAMPLE_MS : 0);
            }
        }

      /* One sample per wake-up, credited with every tick since the last,
       * so a late wake-up neither loses settling time nor invents it.
       */

      if (ticks_done != g_snc_timer_ticks)
        {
          uint32_t now = g_snc_timer_ticks;

          snc_input_sample(now - ticks_done);
          ticks_done = now;
        }
    }

  return 0;
}
