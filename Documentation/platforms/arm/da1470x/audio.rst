==================================
Audio and voice activity detection
==================================

Two drivers that listen to the same microphone and are otherwise
independent of each other:

========================  ============================  =====================
Option                    What it is                    Device
========================  ============================  =====================
``CONFIG_DA1470X_AUDIO``  Capture and playback through  ``/dev/audio/pcm0``
                          the sample rate converter
``CONFIG_DA1470X_VAD``    The always-on block that      ``/dev/vad0``
                          raises an interrupt on a
                          sound above the noise floor
========================  ============================  =====================

Either can be built without the other.  The ``audio`` configuration of the
development kit has both, with ``mictest``, ``vadtest`` and
``nxrecorder``.

What has been run and what has not
==================================

This page separates the two on purpose.  "Run" means on the DA14706
development kit with its analogue microphone.

================================================  ==========================
Item                                              State
================================================  ==========================
Capture, analogue microphone, 16 kHz 16 bit mono  Run: six buffers of 2048
                                                  samples at the right rate;
                                                  +12 dB of amplifier gain
                                                  multiplies the level by
                                                  four
Amplifier in differential mode, 30 dB             Run
Detector: one detection per clap at 5 dB          Run, before the handler
                                                  wrote the sleep bit (see
                                                  below)
Detector's wake-up entry appears and goes         Run, for mode changes made
                                                  from a task
Detector's sleep bit written by the handler       Built, not run
Wake-up entry released by the handler             Built, not run
Detector clocked from the crystal by default      Built, not run
``nxrecorder`` accepting the device               Built, not run
Buffers of 1024 bytes, three of them              Built, not run
Pulse density (digital microphone) path           Written, never run
Pulse code serial port, either direction          Written, never run
Playback                                          Written, never run
Stereo                                            Not implemented
A detection waking the M33 from standby           Not measured
Listening with PD_SYS off ("VAD sleep")           Not possible yet
================================================  ==========================

The microphone
==============

The kit carries an analogue microphone powered from P0.21.  Its output
goes to two places at once: the detector's own pin, and the programmable
amplifier in front of the sigma-delta converter on P1.05 and P1.06.  Both
setup functions of the board drive P0.21, so the microphone is powered
whichever driver is built.

Capture
=======

A path is built from the audio power domain, the sample rate converter and
its clock, an interface (the analogue converter, the pulse density
interface or the pulse code port) and one DMA channel.  The board
describes the path in a ``struct da1470x_audio_config_s``; the rate, the
width and the gain are fixed there, and a request for anything else is
refused.

The amplifier and the converter are powered when the capture starts and
powered down when it stops.

``mictest [buffers]`` captures and prints the peak and the average of each
buffer, which is enough to tell a live microphone from a silent one.

Memory
------

The driver allocates no sample memory.  The application asks for buffers
with ``AUDIOIOC_ALLOCBUFFER`` and the audio upper half takes each from the
heap, the header and the samples in one block.
``CONFIG_DA1470X_AUDIO_BUFSIZE`` and ``CONFIG_DA1470X_AUDIO_NBUFFERS`` are
only what the driver answers to ``AUDIOIOC_GETBUFFERINFO``; an application
is free to allocate fewer or smaller ones.

==========================  ==========  ===============  ==================
Setting                     Heap        One buffer       State
==========================  ==========  ===============  ==================
4096 bytes x 4 (default)    about 16 K  128 ms at 16 k   Run
1024 bytes x 3 (``audio``)  about 3 K   32 ms            Built, not run
512 bytes x 2               about 1 K   16 ms            Not built
==========================  ==========  ===============  ==================

Samples lost between buffers
----------------------------

The DMA moves one buffer and stops.  The next transfer is started by a
worker on the low priority queue after the finished buffer has been
handed back, so there is a gap at every buffer boundary whose length is
however long that worker takes to run.  The converter's small FIFO is the
only thing that covers it.

The driver clears the converter's overflow flag when a path starts and
never looks at it again, so samples lost in that gap are lost silently.
Until the flag is counted there is no way to say from the driver that a
configuration captures without loss, and smaller buffers mean more
boundaries.  This has to be settled before the small configurations can
be called working.

The voice activity detector
===========================

The block has three modes:

``VAD_MODE_STANDBY``
  Off.  This is where it is left when it is registered and when the
  device is closed.

``VAD_MODE_SLEEP``
  The analogue part is powered and nothing is detected.  The datasheet
  recommends this mode while the same microphone is being recorded.

``VAD_MODE_LISTENING``
  A sound far enough above the tracked noise floor for long enough raises
  the interrupt.

A read of ``/dev/vad0`` returns one ``struct vad_event_s`` per detection
and blocks until there is one; ``poll()`` works.  The tuning can only be
changed while the block is not listening, so ``VADIOC_SETCONFIG`` takes it
to standby and back.

After a detection
-----------------

The interrupt handler writes the sleep bit, as the programming sequence
in the datasheet asks, and the block stays asleep until the reader sets
``VAD_MODE_LISTENING`` again.  A sound that lasts would otherwise be
reported for as long as it does.

Whether the block also stops listening by itself is not established.
Earlier versions of the driver wrote nothing in the handler and one
detection per clap was measured with them, which suggests that it does;
the datasheet's sequence suggests that it does not.  Reading
``VAD_CTRL3`` on entry to the handler, before the write, would settle it
and has not been done.  The measurement has not been repeated with the
write in place.

Clock
-----

When no configuration is passed at registration the block is clocked from
the 32.768 kHz crystal if the low power clock is running from it, and
from the low power RC oscillator otherwise.  The datasheet recommends the
crystal.

Waking the system
-----------------

While the block is listening the driver holds an entry in the power
domain controller's table that names the detector as a trigger for the
M33, and gives it back when the listening ends, including when a
detection ends it.  ``VADIOC_SETWAKEUP`` turns that off for a caller that
wants to listen without being woken; ``VADIOC_GETWAKEUP`` says whether an
entry is held.

This matters only when PD_SYS is switched off.  While the domain is
powered the interrupt reaches the processor through the NVIC with or
without the entry.

``vadtest [seconds] [sensitivity]`` listens and prints the noise floor
once a second and every detection.

What listening in extended sleep needs
======================================

The datasheet's "VAD sleep" has PD_SYS off, the detector and the
microphone powered, and a typical 25.9 uA.  None of it is arranged yet;
it depends on the resume path described in :doc:`extended_sleep`.  When
that exists, this is what is missing:

* A 3 V rail in sleep.  The detector and the microphone are both supplied
  from V30.  ``POWER_CTRL_REG`` resets with ``LDO_RET_V30_SLEEP_EN`` set,
  and ``da1470x_pwr_init()`` only adds bits to that register, so by the
  datasheet the retention regulator is already on in sleep; the full
  regulator (``LDO_V30_SLEEP_EN``) is not.  Neither has been read back on
  the kit, and whether the retention regulator holds the microphone's
  supply clean enough is a bench question.
* The microphone's supply pin, P0.21, held high across the sleep by its
  pad latch.
* The detector's clock running in sleep, which the low power clock does.
* The resume path acknowledging the detector's entry without losing the
  interrupt, the same care the buttons need.
* The amplifier and the converter are off while listening; a capture
  started after the wake has to wait for the converter's regulator, and
  the first samples are the decimation filter settling.  How many is not
  measured.

A digital microphone
====================

The detector cannot use one: its input is analogue only.

The capture driver has a pulse density path, never run.  It is mono: the
two channels of the converter appear at two data registers, so two
microphones sharing one clock and one data line as left and right need a
second DMA channel filling a second buffer, and the converter's FIFO,
which the hardware forbids in stereo, has to go.  One microphone at a
time, choosing the clock edge with the path's ``pdm_swap``, needs none of
that.

The board's ``BOARD_PDM_CLK_PIN`` and ``BOARD_PDM_DATA_PIN`` are P1.02 and
P1.10.  No code muxes them yet.  On the kit as it stands P1.02 drives an
LED and P1.10 is the RTS line of UART1.
