/****************************************************************************
 * arch/arm/src/da1470x/da1470x_snc_sensor.c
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

/* Sensors that the sensor node controller measures, as NuttX sensor
 * devices on the M33.
 *
 * The controller samples on its own clock and sends what it has in
 * batches (see <arch/chip/snc.h> and snc/app_hub.c).  This is the other
 * end: activating the device, its interval and its batch latency become
 * one message to the controller, and every batch that arrives is pushed
 * to the sensor's subscribers one sample at a time, each with the moment
 * it was taken.  The M33 sleeps in between; it is woken once per batch,
 * not once per sample.
 *
 * A batch carries its times as raw counts of the timer the M33's own
 * clock runs on.  They are resolved against that clock here, when the
 * batch is handled, and converted by the same function the clock uses
 * (<arch/chip/snc_timebase.h>), so a sample's time stamp is a reading of
 * CLOCK_MONOTONIC as it stood when the sample was taken.
 *
 * What is done when things are not as they should be:
 *
 *   A batch older than SNC_TB_GUARD cannot be resolved with certainty.
 *   It is dropped and counted, never stamped with a guess.
 *
 *   Samples missing between two batches -- the controller could not queue
 *   one -- are counted and not made up.  The time stamps of what did
 *   arrive are unaffected, so a reader sees the hole as a jump in time.
 *
 *   A batch that restarts the controller's timing is delivered with the
 *   new timing and counted.  The samples taken between the old origin and
 *   the new one keep the stamps they were given.
 *
 *   Time never runs backwards within the topic.  If a batch would start
 *   at or before the last sample already pushed, it is moved to one
 *   period after it, and that is counted too.
 *
 * The only sensor so far is the made-up accelerometer of job_synth.c.  It
 * is registered as instance 1 by the boards that use it, so that nothing
 * can mistake it for a real one at instance 0.
 */

/****************************************************************************
 * Included Files
 ****************************************************************************/

#include <nuttx/config.h>

#include <sys/types.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <errno.h>
#include <debug.h>

#include <nuttx/mutex.h>
#include <nuttx/sensors/sensor.h>

#include <arch/chip/snc.h>
#include <arch/chip/snc_timebase.h>

#include "da1470x_snc.h"
#include "da1470x_tickless.h"

#ifdef CONFIG_DA1470X_SNC_SENSOR

/****************************************************************************
 * Pre-processor Definitions
 ****************************************************************************/

#define SNC_SENSOR_DEFAULT_US   40000   /* 25 Hz until told otherwise */

/* The controller's samples are in mm/s^2 */

#ifdef CONFIG_SENSORS_USE_B16
#  define SNC_ACCEL_VALUE(raw)  ((sensor_data_t)(((int64_t)(raw) << 16) / 1000))
#else
#  define SNC_ACCEL_VALUE(raw)  ((sensor_data_t)(raw) / 1000)
#endif

/****************************************************************************
 * Private Types
 ****************************************************************************/

struct snc_sensor_s
{
  struct sensor_lowerhalf_s lower;  /* Must be first */
  mutex_t  lock;                    /* Guards the three settings */
  bool     active;
  uint32_t interval_us;             /* As asked for */
  uint32_t latency_us;

  /* Only the handler touches these */

  bool     have_last;
  uint32_t next_seq;                /* Sequence number expected next */
  uint64_t last_count;              /* Time base of the last sample pushed */

  /* Reported through SNCIOC_STATUS */

  uint32_t batches;
  uint32_t samples;
  uint32_t stale;
  uint32_t resync;
  uint32_t gaps;
  uint32_t clamped;
  uint32_t invalid;
};

/****************************************************************************
 * Private Function Prototypes
 ****************************************************************************/

static int snc_sensor_activate(FAR struct sensor_lowerhalf_s *lower,
                               FAR struct file *filep, bool enable);
static int snc_sensor_set_interval(FAR struct sensor_lowerhalf_s *lower,
                                   FAR struct file *filep,
                                   FAR uint32_t *period_us);
static int snc_sensor_batch(FAR struct sensor_lowerhalf_s *lower,
                            FAR struct file *filep,
                            FAR uint32_t *latency_us);

/****************************************************************************
 * Private Data
 ****************************************************************************/

static const struct sensor_ops_s g_snc_sensor_ops =
{
  .activate     = snc_sensor_activate,
  .set_interval = snc_sensor_set_interval,
  .batch        = snc_sensor_batch,
};

static struct snc_sensor_s g_snc_accel =
{
  .lock        = NXMUTEX_INITIALIZER,
  .interval_us = SNC_SENSOR_DEFAULT_US,
};

/* One batch on its way to the subscribers.  Only the handler uses it. */

static struct sensor_accel g_snc_accel_events[SNC_SENSOR_ACCEL_MAX];

/****************************************************************************
 * Private Functions
 ****************************************************************************/

/****************************************************************************
 * Name: snc_sensor_real_us
 *
 * Description:
 *   The period the controller will really sample at for a requested one:
 *   a whole number of its clock ticks, expressed in time the way the
 *   clock expresses it.  100 Hz comes back as 10009 us, which is 99.9 Hz.
 *
 ****************************************************************************/

static uint32_t snc_sensor_real_us(uint32_t interval_us)
{
  uint32_t hz = da1470x_tickless_freq();

  return (uint32_t)snc_tb_count2us(snc_sensor_period(interval_us, hz), hz);
}

/****************************************************************************
 * Name: snc_sensor_send
 *
 * Description:
 *   Tell the controller how the job stands now.  The lock must be held.
 *
 ****************************************************************************/

static int snc_sensor_send(FAR struct snc_sensor_s *priv)
{
  struct snc_sensor_config_s cfg;
  uint32_t n = 1;

  if (priv->active && priv->latency_us > priv->interval_us)
    {
      n = priv->latency_us / priv->interval_us;
      if (n > SNC_SENSOR_ACCEL_MAX)
        {
          n = SNC_SENSOR_ACCEL_MAX;
        }
    }

  cfg.job         = SNC_SENSOR_JOB_SYNTH;
  cfg.reserved    = 0;
  cfg.batch_n     = (uint16_t)n;
  cfg.interval_us = priv->active ? priv->interval_us : 0;

  return da1470x_snc_send(SNC_SENSOR_CONFIG, &cfg, sizeof(cfg));
}

/****************************************************************************
 * Name: snc_sensor_activate
 ****************************************************************************/

static int snc_sensor_activate(FAR struct sensor_lowerhalf_s *lower,
                               FAR struct file *filep, bool enable)
{
  FAR struct snc_sensor_s *priv = (FAR struct snc_sensor_s *)lower;
  bool was;
  int ret;

  nxmutex_lock(&priv->lock);

  was = priv->active;
  priv->active = enable;

  ret = snc_sensor_send(priv);
  if (ret < 0)
    {
      priv->active = was;
    }

  nxmutex_unlock(&priv->lock);
  return ret;
}

/****************************************************************************
 * Name: snc_sensor_set_interval
 *
 * Description:
 *   Take the requested period and hand back the one the controller will
 *   really run at, so that whoever asked can see the true rate.
 *
 ****************************************************************************/

static int snc_sensor_set_interval(FAR struct sensor_lowerhalf_s *lower,
                                   FAR struct file *filep,
                                   FAR uint32_t *period_us)
{
  FAR struct snc_sensor_s *priv = (FAR struct snc_sensor_s *)lower;
  int ret = OK;

  if (*period_us == 0)
    {
      return -EINVAL;
    }

  nxmutex_lock(&priv->lock);

  priv->interval_us = *period_us;
  *period_us = snc_sensor_real_us(priv->interval_us);

  if (priv->active)
    {
      ret = snc_sensor_send(priv);
    }

  nxmutex_unlock(&priv->lock);
  return ret;
}

/****************************************************************************
 * Name: snc_sensor_batch
 *
 * Description:
 *   How long the controller may hold samples before it sends them.  One
 *   message carries SNC_SENSOR_ACCEL_MAX samples at most, so the latency
 *   handed back is never longer than that many periods.
 *
 ****************************************************************************/

static int snc_sensor_batch(FAR struct sensor_lowerhalf_s *lower,
                            FAR struct file *filep,
                            FAR uint32_t *latency_us)
{
  FAR struct snc_sensor_s *priv = (FAR struct snc_sensor_s *)lower;
  uint32_t real;
  uint32_t n;
  int ret = OK;

  nxmutex_lock(&priv->lock);

  real = snc_sensor_real_us(priv->interval_us);
  n    = *latency_us / priv->interval_us;

  if (n > SNC_SENSOR_ACCEL_MAX)
    {
      n = SNC_SENSOR_ACCEL_MAX;
    }

  priv->latency_us = n * priv->interval_us;
  *latency_us = n > 1 ? n * real : 0;

  if (priv->active)
    {
      ret = snc_sensor_send(priv);
    }

  nxmutex_unlock(&priv->lock);
  return ret;
}

/****************************************************************************
 * Name: snc_sensor_handler
 *
 * Description:
 *   One batch from the controller, on the low priority work queue.
 *
 ****************************************************************************/

static void snc_sensor_handler(uint16_t type, FAR const void *payload,
                               uint16_t len, FAR void *arg)
{
  FAR struct snc_sensor_s *priv = arg;
  struct snc_sensor_batch_s hdr;
  struct snc_sensor_accel_s s;
  FAR const uint8_t *data = payload;
  uint64_t now;
  uint64_t t0;
  uint32_t hz;
  uint32_t age;
  uint32_t back;
  unsigned int i;

  if (len < sizeof(hdr))
    {
      priv->invalid++;
      return;
    }

  /* The payload has no particular alignment */

  memcpy(&hdr, data, sizeof(hdr));

  if (hdr.job != SNC_SENSOR_JOB_SYNTH)
    {
      return;
    }

  /* A period of nothing would give every sample the same moment */

  if (hdr.n == 0 || hdr.n > SNC_SENSOR_ACCEL_MAX || hdr.dt == 0 ||
      len < sizeof(hdr) + hdr.n * sizeof(s))
    {
      priv->invalid++;
      return;
    }

  /* Where the batch sits on this processor's time line.  It was queued
   * at tq, which is behind now by however long the batch waited.
   */

  now = da1470x_tickless_count();
  hz  = da1470x_tickless_freq();
  age = snc_tb_age(now, hdr.tq);

  if (age > SNC_TB_GUARD)
    {
      priv->stale++;
      return;
    }

  /* The first sample was taken before the batch was queued, by less
   * than a batch.  It can also appear to be a few counts after, when the
   * controller woke up faster to queue the batch than it did when it
   * fixed the origin of its timing.
   */

  back = (hdr.tq - hdr.t0) & SNC_TB_MASK;
  if (back < SNC_TB_GUARD)
    {
      t0 = (now - age) - back;
    }
  else
    {
      t0 = (now - age) + (SNC_TB_PERIOD - back);
    }

  if ((hdr.flags & SNC_SENSOR_FLAG_RESYNC) != 0)
    {
      priv->resync++;
    }

  if (priv->have_last)
    {
      /* A sequence that starts again from zero is the job having been
       * switched off and on, not a loss.
       */

      if (hdr.seq != priv->next_seq && hdr.seq != 0)
        {
          priv->gaps++;
        }

      if (t0 <= priv->last_count)
        {
          t0 = priv->last_count + hdr.dt;
          priv->clamped++;
        }
    }

  for (i = 0; i < hdr.n; i++)
    {
      FAR struct sensor_accel *ev = &g_snc_accel_events[i];

      memcpy(&s, data + sizeof(hdr) + i * sizeof(s), sizeof(s));

      ev->timestamp   = snc_tb_count2us(t0 + (uint64_t)i * hdr.dt, hz);
      ev->x           = SNC_ACCEL_VALUE(s.x);
      ev->y           = SNC_ACCEL_VALUE(s.y);
      ev->z           = SNC_ACCEL_VALUE(s.z);
      ev->temperature = 0;
    }

  priv->have_last  = true;
  priv->next_seq   = hdr.seq + hdr.n;
  priv->last_count = t0 + (uint64_t)(hdr.n - 1) * hdr.dt;
  priv->batches++;
  priv->samples   += hdr.n;

  priv->lower.push_event(priv->lower.priv, g_snc_accel_events,
                         hdr.n * sizeof(struct sensor_accel));
}

/****************************************************************************
 * Name: snc_sensor_started
 *
 * Description:
 *   The controller has been started, perhaps again.  It has forgotten the
 *   job, so tell it once more if the device is in use.
 *
 ****************************************************************************/

static void snc_sensor_started(FAR void *arg)
{
  FAR struct snc_sensor_s *priv = arg;

  nxmutex_lock(&priv->lock);

  if (priv->active)
    {
      snc_sensor_send(priv);
    }

  nxmutex_unlock(&priv->lock);
}

/****************************************************************************
 * Public Functions
 ****************************************************************************/

/****************************************************************************
 * Name: da1470x_snc_sensor_initialize
 ****************************************************************************/

int da1470x_snc_sensor_initialize(int devno)
{
  FAR struct snc_sensor_s *priv = &g_snc_accel;
  int ret;

  priv->lower.type    = SENSOR_TYPE_ACCELEROMETER;
  priv->lower.nbuffer = CONFIG_DA1470X_SNC_SENSOR_NBUFFER;
  priv->lower.ops     = &g_snc_sensor_ops;

  /* The device first: a batch must never find nobody to push to */

  ret = sensor_register(&priv->lower, devno);
  if (ret < 0)
    {
      return ret;
    }

  ret = da1470x_snc_register_handler(SNC_SENSOR_BATCH, snc_sensor_handler,
                                     priv);
  if (ret >= 0)
    {
      ret = da1470x_snc_register_start(snc_sensor_started, priv);
    }

  if (ret < 0)
    {
      da1470x_snc_register_handler(SNC_SENSOR_BATCH, NULL, NULL);
      sensor_unregister(&priv->lower, devno);
    }

  return ret;
}

/****************************************************************************
 * Name: da1470x_snc_sensor_getstatus
 ****************************************************************************/

void da1470x_snc_sensor_getstatus(FAR struct snc_status_s *status)
{
  FAR struct snc_sensor_s *priv = &g_snc_accel;

  status->sensor_batches = priv->batches;
  status->sensor_samples = priv->samples;
  status->sensor_stale   = priv->stale;
  status->sensor_resync  = priv->resync;
  status->sensor_gaps    = priv->gaps;
  status->sensor_clamped = priv->clamped;
  status->sensor_invalid = priv->invalid;
}

#endif /* CONFIG_DA1470X_SNC_SENSOR */
