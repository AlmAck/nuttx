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

.. warning::

   On the one kit all of this was run on, the microphone delivers no
   sound.  Claps, speech, a finger tapping the microphone and a 1 kHz tone
   from a loudspeaker 20 cm away leave the captured level where it is,
   about 38 counts on average, and the detector's reports do not line up
   with noise bursts played at known times.  The microphone has its 3 V
   and its output measures 0 V.  The chip's side is in order: the
   registers are the ones the vendor's code writes, shorting the
   amplifier's inputs takes the level to 2 counts and 18 dB less gain
   takes it to 5.

   A second, new kit behaves the same.  Its microphone net comes out on
   the motherboard as TP112, and a finger on that test point is a signal
   both drivers see: the capture goes from 38 counts to two or three
   thousand, and the detector, at 10 dB and a minimum event of 128
   cycles, reported every touch and nothing between touches, while the
   untouched kit beside it reported nothing in 40 s.  The path from the
   microphone net to the samples and to the interrupt therefore works;
   what is missing is a microphone driving the net.

   The amplifier's mode is not the cause either.  With a 1 kHz tone
   switched on and off each second, on both kits:

   ==============================  ==========  =======  ===============
   Amplifier                       Register    Level    Follows the tone
   ==============================  ==========  =======  ===============
   Differential (what is set)      ``0xe23``   38-41    No
   Single ended, positive input    ``0xfa3``   4        No
   Differential, second code       ``0xf23``   41       No
   Single ended, negative input    ``0xea3``   82       No
   Positive branch alone           ``0xfa1``   410      No
   ==============================  ==========  =======  ===============

   The level is the average in counts; the last three rows were measured
   on the second kit only.  The floor in differential mode comes from the
   negative input, which only reaches ground through a capacitor.  With the
   positive input alone the floor is a tenth of that, and ten seconds of
   it, read out and listened to, hold no 1 kHz: 0.2 counts with the tone
   and 0.1 without, against a steady 1.7 counts near 750 Hz that is there
   with and without the tone and is not sound.

   So everything below about timing, buffers and registers stands, and
   nothing below says the drivers have heard a sound.  The detections
   counted under "False detections" were of an input with no microphone
   signal on it, and say nothing about a room.

================================================  ==========================
Item                                              State
================================================  ==========================
Capture, analogue microphone, 16 kHz 16 bit mono  Run, but no sound heard
Amplifier in differential mode, 30 dB             Run
Buffers of 1024 bytes, three of them              Run: 200 buffers, none
                                                  late, longest gap 153 us
Next buffer started from the DMA interrupt        Run, idle and under load
``AUDIOIOC_DA1470X_GETFLOW``                      Run
Detector's sleep bit written by the handler       Run: the register reads
                                                  "listening" on entry
Detector clocked from the crystal by default      Run
Detector's wake-up entry appears and goes         Run, for mode changes made
                                                  from a task
Wake-up entry released by the handler             Built, not run
``nxrecorder`` accepting the device               Built, not run
Pulse density (digital microphone) path           Written, never run
Pulse code serial port, either direction          Written, never run
Playback                                          Written, never run
Stereo                                            Not implemented
A detection waking the M33 from standby           Not measured
Listening with PD_SYS off ("VAD sleep")           Not possible yet
================================================  ==========================

The microphone
==============

The kit carries an analogue microphone powered from P0.21 through 100
ohm.  Its output passes a coaxial test connector with a switch in it (J9),
which disconnects the microphone when something is plugged in, and then
goes to two places at once: the detector's own pin, and the programmable
amplifier in front of the sigma-delta converter on P1.05 and P1.06.

P0.21 does a second thing.  It is the select input of an analogue switch
between the amplifier's two pads and the rest of the board: high, the pads
are on the microphone; low, they are on the expansion header as plain
P1.05 and P1.06.  A capture with P0.21 low is therefore quiet whatever the
microphone does.  P0.21 is also one of the display's data lines.

Both setup functions of the board drive P0.21, so the microphone is
powered whichever driver is built.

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
buffer, which is enough to tell a live microphone from a silent one: a
live one does not stay at one level while somebody taps it.

``mictest 312 0 0 1 10`` also holds ten seconds of the samples in memory
and prints where, for twenty seconds after the capture is over.  A
debugger can save that memory to a file, sixteen bit little endian
samples at 16 kHz, to be listened to on a computer.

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
1024 bytes x 3 (``audio``)  about 3 K   32 ms            Run
512 bytes x 2               about 1 K   16 ms            Not built
==========================  ==========  ===============  ==================

Between two buffers
-------------------

The DMA moves one buffer and stops.  The interrupt that ends it starts the
next one from the queue, so with a buffer waiting nothing is lost: the gap
measured on the kit is about 150 us, which the converter's FIFO covers.

It was not always so.  The next transfer used to be started by a worker on
the low priority queue, after the finished buffer had been handed back.
On an idle system that was quick enough, but with a task keeping the
processor busy at the same priority buffers of 32 ms arrived 200 ms apart:
five sixths of the sound was lost, and nothing said so.

What can still go wrong is the application.  If it does not give a buffer
back before the ones in the queue are used up, nothing is captured until
it does.  With three buffers of 32 ms that is 64 ms of grace, so whatever
reads the microphone has to run at a priority that gets it the processor
within that.

``AUDIOIOC_DA1470X_GETFLOW`` (``<arch/chip/audio.h>``) reports it.  The
driver times the gap before every buffer and returns how many buffers were
started, how many more than 250 us late, the time lost in all, which
buffer was the latest late one and by how much, and the longest gap seen.
A reader that counts its buffers can tell which frame does not follow on
from the one before.

The converter's own overflow flags were tried first.  They stayed clear
through the loss described above, so nothing relies on them.

Starting a capture
------------------

The amplifier and the converter are off between captures.  Measured on the
kit, with the capture started as soon as a detection had been read:

* 0.37 ms from reading the detection to asking for the start;
* 8.7 ms for the start itself, most of it the converter's regulator;
* the first buffer of 32 ms handed over 33.4 ms after the start was asked
  for.

The samples are sound from the second millisecond on, but they ride on an
offset that starts near 2300 counts and decays with a time constant of
about 10 ms: under 100 counts after 28 ms, gone after 35.  A consumer that
removes the offset itself can use the samples from the start; one that
does not should skip the first 35 ms.

The first capture after power-up is different: the input sits at about
16000 counts for 100 to 200 ms before it comes down.  It happens once.
A capture four seconds later, one minute later and four minutes later
each showed only the short settling above, a little longer after the
longer pause.  A dummy capture at boot gets it out of the way.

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

The block does not stop listening by itself.  Read on entry to the
handler, before the write, ``VAD_CTRL3`` showed listening mode on every
one of 21 detections on the kit.  Earlier versions of the driver wrote
nothing there and only believed the block asleep.

False detections
----------------

With the tuning the block resets to, a sound has only to last 32 clock
cycles, about a millisecond, to count, and in a quiet room the detector
fired about once every second or two at a sensitivity of 5 dB.  The
minimum length is what governs it; a longer settling delay or the other
clock made little difference.  Thirty seconds each, same sensitivity:

==============================  =============  =======================
Minimum event                   Quiet room     Claps every 5 s, speech
==============================  =============  =======================
32 cycles, 1 ms (reset value)   20 to 21       not measured
64 cycles, 2 ms                 5              9
128 cycles, 4 ms                6              not cleanly measured
256 cycles, 8 ms                0              1: it misses claps
==============================  =============  =======================

These were taken before it was known that the microphone of this kit is
silent (see the warning at the top).  They show how often the detector
fires on whatever noise an input without a microphone carries, and that
the minimum length governs that; they are not a false detection rate of a
room, and the column with claps and speech is not a measure of anything.
A table over sensitivity and the two tracking rates, and a false detection
rate over ten minutes, need a working microphone first.  Everything is set through
``VADIOC_SETCONFIG``; ``vadtest`` takes the values on its command line.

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
* The amplifier and the converter are off while listening; what a
  capture started after the wake costs is under "Starting a capture".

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
