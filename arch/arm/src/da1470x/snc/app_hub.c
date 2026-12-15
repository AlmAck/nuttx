/****************************************************************************
 * arch/arm/src/da1470x/snc/app_hub.c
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

/* Hub firmware for the sensor node controller: everything a wearable
 * wants done while the M33 sleeps, in one image.  Each job is switched on
 * by a message and costs nothing until then; the controller's timer runs
 * only while a job needs it.
 *
 *   input   job_input.c: watch pins, report settled changes
 *   synth   job_synth.c: a made-up accelerometer, sent in batches
 *
 * Timing.  The timer ticks every SNC_SENSOR_TICK_US while the input job
 * is watching, and a sensor job samples every so many ticks; with no
 * input to watch it ticks once per sample, so the controller wakes no
 * more often than it has to.  Either way a sensor's period is a whole
 * number of those ticks, snc_sensor_period().
 *
 * Time stamps.  Samples are not stamped by reading a clock when each is
 * taken: how long the controller took to wake up would end up in the
 * data.  The M33's time base is read once, on the tick a job's timing
 * starts from, and sample j after that is at anchor + j * dt, exactly,
 * because the sample timer and the time base count the same clock.  The
 * time base is read again after every wake-up only to check that the two
 * still agree, and to take out of the origin the time that first wake-up
 * took; when they do not agree, the job starts its timing afresh and says
 * so in the next batch.
 */

/****************************************************************************
 * Included Files
 ****************************************************************************/

#include <nuttx/config.h>

#include "snc_rt.h"
#include "job_input.h"
#include "job_synth.h"

/****************************************************************************
 * Private Types
 ****************************************************************************/

struct synth_s
{
  bool     on;
  bool     anchoring;   /* The next tick is where the timing starts */
  uint8_t  flags;       /* For the next batch sent */
  uint16_t batch_n;     /* Samples that make a batch */
  uint32_t dt;          /* Counts from one sample to the next */
  uint32_t div;         /* Timer ticks from one sample to the next */
  uint32_t sub;         /* Ticks since the last sample */
  uint32_t anchor;      /* Time base on the tick the timing started */
  uint32_t pulled;      /* How far that has been moved back since */
  uint32_t taken;       /* Samples since then */
  uint32_t seq;         /* Samples since the job was switched on */
};

struct batch_s
{
  struct snc_sensor_batch_s hdr;
  struct snc_sensor_accel_s samples[SNC_SENSOR_ACCEL_MAX];
};

/****************************************************************************
 * Private Data
 ****************************************************************************/

static struct synth_s g_synth;
static struct batch_s g_batch;
static uint32_t g_period;       /* Counts per timer tick, 0 when stopped */
static uint32_t g_ticks_done;
/* A message's payload is read as the structure it carries, so the buffer
 * has to be aligned like one.  The Cortex-M0+ faults on a word or a
 * halfword at an odd address.
 */

static uint8_t g_buf[SNC_MSG_MAX_PAYLOAD] __attribute__((aligned(4)));

/****************************************************************************
 * Private Functions
 ****************************************************************************/

static void say(const char *text)
{
  uint16_t len = 0;

  while (text[len] != '\0')
    {
      len++;
    }

  snc_send(SNC_MSG_LOG, text, len);
}

/* Send what has been collected.  A batch that does not fit in the ring is
 * lost, and counted by the runtime; the M33 sees the hole in the sequence
 * numbers.  The flags are kept for the next one in that case, so that a
 * restart of the timing is never lost with it.
 */

static void synth_flush(void)
{
  uint32_t now = 0;

  if (g_batch.hdr.n == 0)
    {
      return;
    }

  snc_timebase_read(&now);

  g_batch.hdr.job   = SNC_SENSOR_JOB_SYNTH;
  g_batch.hdr.flags = g_synth.flags;
  g_batch.hdr.dt    = g_synth.dt;
  g_batch.hdr.tq    = now;

  if (snc_send(SNC_SENSOR_BATCH, &g_batch,
               sizeof(g_batch.hdr) +
               g_batch.hdr.n * sizeof(struct snc_sensor_accel_s)) == 0)
    {
      g_synth.flags = 0;
    }

  g_batch.hdr.n = 0;
}

static void synth_sample(void)
{
  struct snc_sensor_accel_s *s = &g_batch.samples[g_batch.hdr.n];
  int16_t xyz[3];

  g_synth.taken++;

  if (g_batch.hdr.n == 0)
    {
      g_batch.hdr.t0  = (g_synth.anchor + g_synth.taken * g_synth.dt) &
                        SNC_TB_MASK;
      g_batch.hdr.seq = g_synth.seq;
    }

  snc_synth_accel(g_synth.seq, xyz);
  s->x = xyz[0];
  s->y = xyz[1];
  s->z = xyz[2];

  g_synth.seq++;
  g_batch.hdr.n++;

  if (g_batch.hdr.n >= g_synth.batch_n)
    {
      synth_flush();
    }
}

/* Start the job's timing afresh from the next tick */

static void synth_reanchor(void)
{
  synth_flush();

  g_synth.div       = g_synth.dt / g_period;
  g_synth.sub       = 0;
  g_synth.anchoring = true;
  g_synth.flags    |= SNC_SENSOR_FLAG_RESYNC;
}

/* Run the timer at the rate the jobs now need.  A change of rate moves
 * the ticks, so a running sensor job has to start its timing again;
 * 'reanchor' asks for that even when the rate stays.
 */

static void retime(bool reanchor)
{
  uint32_t period;

  if (snc_input_watching())
    {
      period = snc_tb_us2count(SNC_SENSOR_TICK_US, g_snc_shared->lpclk_hz);
    }
  else if (g_synth.on)
    {
      period = g_synth.dt;
    }
  else
    {
      period = 0;
    }

  if (period != g_period)
    {
      /* What was collected belongs to the old timing */

      synth_flush();

      g_period = period;
      snc_timer_start_counts(period);
      g_ticks_done = g_snc_timer_ticks;
      reanchor = true;
    }

  if (reanchor && g_synth.on)
    {
      synth_reanchor();
    }
}

static void sensor_configure(const struct snc_sensor_config_s *cfg)
{
  uint32_t now;

  if (cfg->job != SNC_SENSOR_JOB_SYNTH)
    {
      return;
    }

  if (cfg->interval_us == 0)
    {
      synth_flush();
      g_synth.on = false;
      retime(false);
      return;
    }

  if (!snc_timebase_read(&now) || g_snc_shared->lpclk_hz == 0)
    {
      say("sensor job refused: the M33 named no time base");
      return;
    }

  if (!g_synth.on)
    {
      g_synth.seq = 0;
    }

  g_synth.dt      = snc_sensor_period(cfg->interval_us,
                                      g_snc_shared->lpclk_hz);
  g_synth.batch_n = cfg->batch_n == 0 ? 1 : cfg->batch_n;

  if (g_synth.batch_n > SNC_SENSOR_ACCEL_MAX)
    {
      g_synth.batch_n = SNC_SENSOR_ACCEL_MAX;
    }

  g_synth.on = true;
  retime(true);
}

/* The sensor job's share of 'elapsed' timer ticks */

static void synth_ticks(uint32_t elapsed)
{
  uint32_t now;
  uint32_t lag;

  if (!g_synth.on || !snc_timebase_read(&now))
    {
      return;
    }

  if (g_synth.anchoring)
    {
      /* This tick is the origin.  If several went by, the last of them
       * is, and it is the one just read.
       */

      g_synth.anchor    = now;
      g_synth.pulled    = 0;
      g_synth.taken     = 0;
      g_synth.sub       = 0;
      g_synth.anchoring = false;
      return;
    }

  while (elapsed-- > 0)
    {
      if (++g_synth.sub >= g_synth.div)
        {
          g_synth.sub = 0;
          synth_sample();
        }
    }

  /* Every tick counted puts the time base one period further on, so the
   * two can be compared.  The time base is normally a little ahead: that
   * is the time it took to wake up and get here.
   *
   * If it is behind instead, this wake-up was quicker than the one the
   * origin was read on, so the origin was read late by at least that
   * much.  Move it back: over a few ticks it settles on the quickest
   * wake-up seen, and the stamps are late by no more than that.
   *
   * Two periods or more ahead, or a period or more behind, is not a
   * matter of waking up.  Ticks were lost, or the timer does not run at
   * the period it was given, and the stamps would drift from the truth
   * without anyone knowing.  Start again.  The same goes for an origin
   * that keeps having to be moved back: a wake-up cannot have been a
   * whole period late, so that is a timer running short, a little at a
   * time.
   */

  lag = (now - (g_synth.anchor + g_synth.taken * g_synth.dt +
                g_synth.sub * g_period)) & SNC_TB_MASK;

  if (lag >= SNC_TB_GUARD)
    {
      uint32_t early = SNC_TB_PERIOD - lag;

      if (early < g_period && g_synth.pulled + early < g_period)
        {
          g_synth.anchor -= early;
          g_synth.pulled += early;
        }
      else
        {
          synth_reanchor();
        }
    }
  else if (lag >= 2 * g_period)
    {
      synth_reanchor();
    }
}

/****************************************************************************
 * Public Functions
 ****************************************************************************/

int main(void)
{
  static const char hello[] = "hub firmware up";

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
              retime(false);
            }
          else if (type == SNC_SENSOR_CONFIG &&
                   len >= (int)sizeof(struct snc_sensor_config_s))
            {
              sensor_configure((const struct snc_sensor_config_s *)g_buf);
            }
        }

      /* One pass per wake-up, credited with every tick since the last,
       * so a late wake-up neither loses time nor invents it.
       */

      if (g_ticks_done != g_snc_timer_ticks)
        {
          uint32_t now = g_snc_timer_ticks;
          uint32_t elapsed = now - g_ticks_done;

          g_ticks_done = now;

          if (snc_input_watching())
            {
              snc_input_sample(elapsed);
            }

          synth_ticks(elapsed);
        }
    }

  return 0;
}
