/****************************************************************************
 * arch/arm/include/da1470x/snc.h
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

/* Talking to the sensor node controller (SNC), the DA1470x's Cortex-M0+.
 *
 * Messages go both ways as {type, len, payload}.  From user space they are
 * written to and read from /dev/snc0, one message per write() or read(),
 * as struct snc_msg_s trimmed to its payload.  Inside the kernel the same
 * messages go through da1470x_snc_send() and a handler per type.
 *
 * This header is also included by the controller's firmware, which is
 * built without NuttX; everything NuttX-specific is guarded.
 */

#ifndef __ARCH_ARM_INCLUDE_DA1470X_SNC_H
#define __ARCH_ARM_INCLUDE_DA1470X_SNC_H

/****************************************************************************
 * Included Files
 ****************************************************************************/

#ifndef __ASSEMBLY__
#  include <stdint.h>
#  include <arch/chip/snc_timebase.h>
#endif

#ifdef __NuttX__
#  include <nuttx/fs/ioctl.h>
#endif

/****************************************************************************
 * Pre-processor Definitions
 ****************************************************************************/

#define SNC_MSG_MAX_PAYLOAD     256

/* Message types.  0x0000-0x00ff belong to the framework, 0x0100 and up to
 * the firmware application that is loaded.
 */

#define SNC_MSG_PING            0x0001  /* M33 -> SNC: any payload */
#define SNC_MSG_PONG            0x0002  /* SNC -> M33: the same payload */
#define SNC_MSG_LOG             0x0003  /* SNC -> M33: text */
#define SNC_MSG_SLEEP_POLICY    0x0004  /* M33 -> SNC: uint32_t, 1 deep */

#define SNC_MSG_APP             0x0100

/* The demo firmware (CONFIG_DA1470X_SNC_FW_DEMO) */

#define SNC_DEMO_PERIOD         0x0100  /* M33 -> SNC: uint32_t ms, 0 off */
#define SNC_DEMO_TICK           0x0101  /* SNC -> M33: snc_demo_tick_s */
#define SNC_DEMO_WATCH          0x0102  /* M33 -> SNC: snc_demo_watch_s */
#define SNC_DEMO_EDGE           0x0103  /* SNC -> M33: snc_demo_edge_s */
#define SNC_DEMO_FAULT          0x0104  /* M33 -> SNC: fault on purpose */

/* The input firmware (CONFIG_DA1470X_SNC_FW_INPUT): the controller watches
 * pins -- buttons, a touch controller's interrupt line -- and tells the
 * M33 only when one has settled in a new state, so the M33 neither polls
 * them nor takes an interrupt for every bounce.
 */

#define SNC_INPUT_CONFIG        0x0200  /* M33 -> SNC: snc_input_config_s */
#define SNC_INPUT_EVENT         0x0201  /* SNC -> M33: snc_input_event_s */

#define SNC_INPUT_NPORTS        3

/* Sensor jobs (CONFIG_DA1470X_SNC_FW_HUB): the controller samples at a
 * rate it is given and sends what it measured in batches, each stamped so
 * that the M33 can put every sample on its own time line without having
 * been awake when it was taken.  See <arch/chip/snc_timebase.h>.
 */

#define SNC_SENSOR_CONFIG       0x0300  /* M33 -> SNC: snc_sensor_config_s */
#define SNC_SENSOR_BATCH        0x0301  /* SNC -> M33: snc_sensor_batch_s
                                         *             and its samples */

#define SNC_SENSOR_JOB_SYNTH    1       /* A made-up accelerometer */

/* The controller's sample clock ticks every 5 ms, which is also how often
 * the input job looks at its pins, and a sensor job samples on a whole
 * number of those ticks.
 */

#define SNC_SENSOR_TICK_US      5000

#define SNC_SENSOR_FLAG_RESYNC  0x01    /* Timing starts afresh with this
                                         * batch: its first, or the
                                         * controller found its sample
                                         * clock and the timebase apart */

/* The time base of the stamps, in snc_shared_s.timebase */

#define SNC_TIMEBASE_NONE       0       /* The M33 has no such timer */
#define SNC_TIMEBASE_TIMER      1
#define SNC_TIMEBASE_TIMER2     2

/* Controller states */

#define SNC_STATE_OFF           0
#define SNC_STATE_BOOTING       1
#define SNC_STATE_READY         2
#define SNC_STATE_FAULT         3

#ifdef __NuttX__

/* ioctls on /dev/snc0.  The base is private to this chip. */

#define _SNCIOCBASE             (0xfe00)
#define _SNCIOC(nr)             _IOC(_SNCIOCBASE, nr)

#define SNCIOC_STATUS           _SNCIOC(1)  /* Arg: struct snc_status_s * */
#define SNCIOC_STOP             _SNCIOC(2)  /* Arg: none */
#define SNCIOC_START            _SNCIOC(3)  /* Arg: none; reload and run */
#define SNCIOC_PDTEST           _SNCIOC(4)  /* Arg: struct snc_pdtest_s * */

#endif

#ifndef __ASSEMBLY__

/****************************************************************************
 * Public Types
 ****************************************************************************/

struct snc_msg_s
{
  uint16_t type;
  uint16_t len;
  uint8_t  payload[SNC_MSG_MAX_PAYLOAD];
};

struct snc_status_s
{
  uint32_t state;               /* SNC_STATE_* */
  uint32_t heartbeat;           /* Advances while the firmware runs */
  uint32_t fault_pc;            /* Where a fault happened */
  uint32_t fault_lr;
  uint32_t dropped_to_m33;      /* Events the controller could not queue */
  uint32_t dropped_to_snc;      /* Commands the M33 could not queue */
  uint32_t hwstatus;            /* SNC_STATUS_REG: idle, locked, watchdog */
  uint32_t deep_sleep;          /* Allowed to sleep with PD_SNC down */
  uint32_t sleeps;              /* Deep sleeps entered */
  uint32_t resumes;             /* Of which ended in a power loss */
  uint32_t sensor_batches;      /* Sensor batches delivered */
  uint32_t sensor_samples;      /* Samples in them */
  uint32_t sensor_stale;        /* Batches too old to stamp, dropped */
  uint32_t sensor_resync;       /* Batches that restarted the timing */
  uint32_t sensor_gaps;         /* Times samples were missing between two
                                 * batches */
  uint32_t sensor_clamped;      /* Batches moved later so that time did
                                 * not run backwards */
  uint32_t sensor_invalid;      /* Batches that made no sense, dropped */
  uint32_t ring_resets;         /* Times the event ring was found out of
                                 * step and emptied */
};

/* SNCIOC_PDTEST: switch PD_SNC off for ms milliseconds, with the
 * controller in deep sleep, and report what it did meanwhile.  A test of
 * the controller's state retention: the M33's console and the other
 * PD_SNC peripherals are unusable while it runs, and only the console
 * UART is set up again afterwards.
 */

struct snc_pdtest_s
{
  uint32_t ms;                  /* In: how long */
  uint32_t went_down;           /* PD_SNC reported down */
  uint32_t heartbeat;           /* Heartbeat advance meanwhile */
  uint32_t sleeps;              /* Deep sleeps entered meanwhile */
  uint32_t resumes;             /* Of which ended in a power loss */
};

struct snc_demo_tick_s
{
  uint32_t count;
  uint32_t heartbeat;
};

struct snc_demo_watch_s
{
  uint8_t  port;                /* 0..2 */
  uint8_t  pin;                 /* 0..31, or 0xff to stop watching */
  uint16_t reserved;
};

struct snc_demo_edge_s
{
  uint8_t  port;
  uint8_t  pin;
  uint8_t  level;
  uint8_t  reserved;
  uint32_t count;
};

/* Watch these pins of one port.  A change counts once the pins have held
 * their new levels for debounce_ms.  An empty mask stops watching the port.
 */

struct snc_input_config_s
{
  uint8_t  port;                /* 0..2 */
  uint8_t  reserved;
  uint16_t debounce_ms;         /* 0 selects the default, 20 ms */
  uint32_t pins;                /* Bit n: Px.n */
};

/* The settled levels of a port's watched pins, and which of them changed */

struct snc_input_event_s
{
  uint8_t  port;
  uint8_t  reserved[3];
  uint32_t levels;
  uint32_t changed;
  uint32_t count;               /* Events sent so far */
};

/* Start, change or stop a sensor job.  The controller samples every
 * interval_us as nearly as its clock allows, and sends a batch when it
 * holds batch_n samples or as many as fit in one message, whichever is
 * fewer.  An interval of zero stops the job.
 */

struct snc_sensor_config_s
{
  uint8_t  job;                 /* SNC_SENSOR_JOB_* */
  uint8_t  reserved;
  uint16_t batch_n;             /* Samples per batch; 0 selects 1 */
  uint32_t interval_us;         /* 0 stops the job */
};

/* What every batch starts with; n samples follow.  The times are counts
 * of the timer named by snc_shared_s.timebase, of which the low 24 bits
 * mean something.  Sample i was taken at t0 + i * dt.
 *
 * dt is the period the controller really samples at, which is the
 * requested one rounded to whole counts: 100 Hz from a 32768 Hz clock is
 * 328 counts, 99.9 Hz.
 *
 * A batch has to be resolved within SNC_TB_GUARD counts of tq (256 s at
 * 32768 Hz) for its times to be right; one that looks older is dropped
 * by the M33 and counted, not stamped.
 */

struct snc_sensor_batch_s
{
  uint8_t  job;
  uint8_t  flags;               /* SNC_SENSOR_FLAG_* */
  uint16_t n;                   /* Samples that follow */
  uint32_t t0;                  /* When the first of them was taken */
  uint32_t dt;                  /* Counts from one to the next */
  uint32_t seq;                 /* Index of the first since the job began */
  uint32_t tq;                  /* The timer when the batch was queued */
};

/* A sample of SNC_SENSOR_JOB_SYNTH, in mm/s^2.  x is the sample's index
 * modulo 1000, so whoever receives it can tell order and loss from the
 * values alone; y is a slow sine; z is gravity.
 */

struct snc_sensor_accel_s
{
  int16_t x;
  int16_t y;
  int16_t z;
};

/* The period a sensor job really runs at, in counts of the low power
 * clock, for a requested one in microseconds: the nearest whole number of
 * sample clock ticks, at least one.  Both processors work it out with
 * this, so the M33 can say what the rate will be before a sample exists.
 */

static inline uint32_t snc_sensor_period(uint32_t interval_us, uint32_t hz)
{
  uint32_t tick = snc_tb_us2count(SNC_SENSOR_TICK_US, hz);
  uint32_t want = snc_tb_us2count(interval_us, hz);
  uint32_t n    = (want + tick / 2) / tick;

  return (n == 0 ? 1 : n) * tick;
}

#define SNC_SENSOR_ACCEL_MAX \
  ((SNC_MSG_MAX_PAYLOAD - sizeof(struct snc_sensor_batch_s)) / \
   sizeof(struct snc_sensor_accel_s))

/****************************************************************************
 * Public Function Prototypes
 ****************************************************************************/

#ifdef __NuttX__

#ifdef __cplusplus
extern "C"
{
#endif

/* Queue a message for the controller and ring its doorbell.  Returns OK,
 * -EAGAIN when its command ring is full, -ENODEV when it is not running,
 * or -EIO when it has faulted.
 */

int da1470x_snc_send(uint16_t type, const void *payload, uint16_t len);

/* Have messages of one type delivered to a function, from the low priority
 * work queue, instead of to readers of /dev/snc0.  NULL removes it.
 */

typedef void (*snc_handler_t)(uint16_t type, const void *payload,
                              uint16_t len, void *arg);

int da1470x_snc_register_handler(uint16_t type, snc_handler_t handler,
                                 void *arg);

/* Have a function called, from the low priority work queue, every time
 * the controller has been started: at boot, after SNCIOC_START, after a
 * fault has been recovered from.  A freshly started controller has
 * forgotten everything it was told, so whoever configured it says it
 * again here.
 */

typedef void (*snc_start_t)(void *arg);

int da1470x_snc_register_start(snc_start_t callback, void *arg);

#ifdef __cplusplus
}
#endif

#endif /* __NuttX__ */

#endif /* __ASSEMBLY__ */
#endif /* __ARCH_ARM_INCLUDE_DA1470X_SNC_H */
