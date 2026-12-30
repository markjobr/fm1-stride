# Stride

Stride turns the M-VAVE FM-1 into a groovebox that works the way Ableton Move does. It has four
tracks: a drum rack on track 1 and a poly synth on tracks 2 to 4. Each track holds eight clips, and
the clips line up in eight scenes. You play the keys, step-sequence, record, or capture what you
just played, then launch clips and scenes in the session grid.

Stride is not made by or affiliated with Ableton. It is a fork of
[X0X](https://github.com/charlesvestal/fm1-x0x), which is built on Felucca. The drum sounds are X0X's
909 and 808.

> This is a first beta. Stride has been built and tested in the simulator and the browser emulator,
> but not yet on an FM-1. Install it at your own risk (see [Install](#s1)).

---

## Contents

1. Install
2. Getting started
3. Controls
4. Session view
5. Note view
6. Steps
7. Recording and Capture
8. The drum rack
9. The synth
10. Settings, mixing and effects
11. Saving
12. MIDI
13. Troubleshooting
14. Credits

---

## 1. Install

To try Stride before you install it, open the emulator (`emu/` on the Stride site). It runs the same
code in your browser, with sound.

To install Stride on your FM-1:

1. Open the installer (`install/` on the Stride site) in Chrome or Edge.
2. Connect the FM-1 to the computer with a USB data cable, straight into the computer.
3. Press Install. Leave the cable in until it finishes. The FM-1 then restarts into Stride.

From the command line, run `pip3 install mido python-rtmidi`, then run
`python3 tools/fm1_install.py stride-0.1.fwsc`.

### With M-Flasher

[M-Flasher](https://github.com/tidelands/m-flasher) installs the same `stride-0.1.fwsc` file. It runs
on Windows, macOS and Linux.

1. Connect the FM-1 by USB.
2. Open M-Flasher and choose the firmware file. From the command line, run
   `m-flasher firmware stride-0.1.fwsc`.
3. M-Flasher asks the running firmware to restart into the chip's download mode. Stride answers
   that, and so do M-VAVE's firmware and Felucca. If it doesn't happen, hold OCT- and OCT+ together
   for five seconds on Stride.
4. M-Flasher saves a full backup of the FM-1 first. Keep it: restoring it puts the FM-1 back
   exactly as it was.

M-Flasher writes only the firmware area, 0x4000 to 0x92FFF. It keeps the FM-1's bootloader and
leaves everything after the firmware alone, so Stride starts from its demo set the first time.

It may warn that the installed firmware keeps its data in other places. That is expected when
coming from M-VAVE's firmware: Stride ignores data it didn't write. Both FM-1 flash chips, the
original and the one in units sold from late 2026, are supported.

Installing replaces whatever is in the FM-1's project memory. Projects saved by X0X or by M-VAVE's
firmware are not deleted on purpose, but Stride writes its clips over the same flash.

To go back, the installer's "Back to the stock firmware" puts M-VAVE's own firmware (V15 or V16)
back. M-VAVE's updater, M-UPGRADE, works too.

---

## 2. Getting started

The first time it starts, Stride has a demo set in scene 1: a beat on track 1, a bass on track 2
and chords on track 3. Track 4 is empty.

Count the white keys 1 to 16 from the left, and the black keys 1 to 11.

1. **Play the demo.** The screen shows the session grid. Press PLAY. Three clips play. Press white
   key 1 to stop the drums' clip at the next bar, then press it again to bring it back.
2. **Go to track 4.** Turn ALGORITHM to track 4, or press black key 4. Press HOME for the note view:
   the keys now play the Lead synth. OCT- and OCT+ change the octave.
3. **Step in a line.** Press SEQ. The white keys are now 16 steps. Play a note first, then press SEQ
   and tap steps 1, 4, 7 and 11. The note goes in each step.
4. **Change a step.** Hold step 4 and turn KNOB 1 to change its pitch. KNOB 2 sets the velocity,
   KNOB 3 the length and KNOB 4 the nudge.
5. **Shape the sound.** Let go of the step. Turn SELECT to page through the synth: OSCILLATORS,
   MIXER, FILTER and so on. KNOB 1 to 4 set the page's four values. Turn PRESETS to try other
   sounds.
6. **Record.** Press SEQ to leave the steps. Press REC and play the keys. Your notes go into the clip
   as it loops. Press REC again to stop recording.
7. **Capture.** You don't have to press REC first. Play something you like, then press SAVE.
   Stride makes a clip of what you just played, in the next empty slot, and plays it.
8. **Make a scene.** Press HOME for the session. Hold LFO (copy), press white key 9 (scene 1), then
   white key 10 (scene 2). Scene 1 is copied to scene 2. Press white key 10 to launch scene 2 at
   the next bar.

Stride saves by itself a moment after you stop.

---

## 3. Controls

| Control | Does | With SEL (shift) |
| --- | --- | --- |
| PLAY | Play and stop | Stop all clips at the next bar |
| REC | Record into the track's clip | |
| HOME | Session view or note view (closes the settings) | |
| SEQ | The steps, in the note view | |
| SAVE | Capture what you just played | Save now |
| ENV | Undo | Redo |
| LFO (hold) | Copy: press the source, then the destination | |
| GLO (hold) | Delete: press what to delete | Open or close the settings |
| ARP (hold) | Loop: press a step to end the loop there. OCT+ doubles the loop and copies it, OCT- halves it | |
| FX | Mute the track | Solo the track |
| EDIT | The next page | |
| OCT- / OCT+ | The octave. In the steps, the bar before or after | |
| ALGORITHM | The track | |
| SELECT | The page | |
| PRESETS | The track's preset: a synth sound or a drum kit | |
| KNOB 1-4 | The page's four values. Holding a step: pitch, velocity, length, nudge | Tempo moves by 0.1 BPM, not 1 |
| MASTER | Volume | |

Turned fast, a knob moves twice as far.

---

## 4. Session view {#s4}

HOME switches between the session view and the note view. In the session view, the screen shows
the four tracks as rows and the eight clip slots as columns. A clip is drawn in its track's colour:

- dim when it is not playing
- bright, with a bar showing where it is, while it plays
- red while it records
- with a flashing outline when it is waiting for the next bar to start or stop

The white outline is the selected slot.

- **Black keys 1-4:** select tracks 1-4. Hold FX and press one to mute it. Hold SEL and FX together
  and press one to solo it.
- **Black keys 5-8:** mute or unmute tracks 1-4. A lit key is a track you can hear.
- **Black key 9:** stop all clips.
- **Black key 10:** stop this track.
- **Black key 11:** tap tempo.
- **White keys 1-8:** the selected track's clips. Press a clip to launch it at the next bar, and
  press it again while it plays to stop it. When the transport is stopped, launching a clip starts
  it. Pressing an empty slot selects it, ready for REC or steps.
- **White keys 9-16:** scenes 1-8. A scene launches each track's clip in that column. A track with
  no clip there stops.
- **Copy:** hold LFO, press a clip, then a slot. A scene copies the same way.
- **Delete:** hold GLO and press a clip or a scene.

In the session view the four knobs set the four tracks' volume. EDIT or SELECT switches them to
pan, the reverb send or the delay send.

Clips launch on the next bar. Settings > TEMPO > Launch makes it the next beat, or at once.

---

## 5. Note view {#s5}

The note view shows the selected track's clip:

- On a synth track, a piano roll.
- On the drum track, one row per pad, with the selected pad highlighted.

Below the clip are the current page's four knobs. At the bottom are the page's name and where the
keys are.

**Synth tracks.** The keys play the synth like a piano. The lit keys are the scale's root notes and
the dim keys are the other notes in the scale. Settings > KEYS AND SCALE sets the root and scale,
and Keys > IN KEY puts only the scale's notes on the white keys, like Move's in-key layout. OCT-
and OCT+ shift the octave by three each way.

**The drum track.** The 16 white keys are the 16 pads. The black keys select tracks 1-4. The last
pad you played is the selected one: the PAD pages edit it, and the steps write it.

---

## 6. Steps {#s6}

In the note view, SEQ turns the white keys into the clip's 16 steps. Lit keys are steps with notes,
dim keys are steps inside the loop, and the playhead blinks as it moves. OCT- and OCT+ page through
the four bars.

- **Tap a step** to add a note there, or to clear the notes it has.
  - A synth track adds the last note or chord you played.
  - The drum track adds the selected pad.
- **Hold a step and turn a knob** to edit what is in it:
  - KNOB 1: pitch
  - KNOB 2: velocity
  - KNOB 3: length, in quarter-steps
  - KNOB 4: nudge, up to just under a step late
- **Drum track:** SEL plus a white key selects that pad, with a preview, while you stay in the
  steps.
- **Loop length:** hold ARP and press a step. That step becomes the last one of the loop.
- **Double the loop:** ARP plus OCT+ doubles the loop and copies what is in it. ARP plus OCT- halves
  it.
- **Beyond the loop:** a step past the end of the loop extends the loop to that bar.
- **Copy a step:** hold LFO, press a step, then press another step.
- **Delete:** hold GLO and press steps to clear them. In the play view, GLO plus a pad clears that
  pad from the clip.

If the slot is empty, the first step you add makes a one-bar clip.

---

## 7. Recording and Capture {#s7}

**REC** records into the selected track.

- **A clip is playing on the track:** the notes are added to it as it loops (overdub).
- **The slot is empty:** a new clip starts at the next bar and grows one bar at a time, up to four,
  until you press REC again.
- **The transport is stopped:** REC starts it.

Recorded notes are quantised to 1/16 notes. Settings > RECORD AND MIDI > RecQnt makes it 1/8, or
off.

**Capture (SAVE)** keeps what you played without recording it first, like Move's Capture button.

- **While the transport plays:** Capture takes the bars you just played, one, two or four of them,
  and starts the new clip in time.
- **While it is stopped:** Capture takes your last phrase at the current tempo and starts the
  transport.

Either way the clip goes in the track's next empty slot. A pause of four seconds or more starts a
new phrase.

The metronome clicks while you record. Settings > TEMPO > Click turns it on all the time, or off.

---

## 8. The drum rack {#s8}

Track 1 is a 16-pad drum rack. Each pad plays one voice of the 909 or the 808. These are X0X's
circuit models: 9W9's TR-909 and 8W8's TR-808. The default rack:

| Pads 1-8 | 909 BD, SD, CP, CH, OH, RS, LT, HT |
| --- | --- |
| Pads 9-16 | 808 BD, SD, CP, CH, OH, CB, CY, 909 RD |

Pages, turned with SELECT:

- **PAD 1/3, 2/3, 3/3:** the selected pad's voice controls (tune, decay, level, drive, distortion,
  sends, pan), as many as that voice has.
- **PAD SOUND:** KNOB 1 picks the pad's voice, any of the 22. KNOB 2 and KNOB 3 set the 909's accent
  and velocity response, and KNOB 4 sets the 808's level.
- **TRACK MIX:** the track's level, pan, reverb send and delay send.

The closed hat cuts the open hat in each machine. Two pads on the same voice share its sound.

PRESETS picks a kit: Rack 909/808, Punchy, Lo-Fi, Deep 808 (the 808 on pads 1-5) or Tight.

---

## 9. The synth {#s9}

Tracks 2-4 each play a subtractive poly synth made for Stride, shaped after Ableton's Drift. The
three tracks share eight voices. When all eight are in use, a new note takes the oldest one. If
the FM-1 runs short of time, Stride drops a voice and brings it back when there is room again.

| Page | KNOB 1 | KNOB 2 | KNOB 3 | KNOB 4 |
| --- | --- | --- | --- | --- |
| OSCILLATORS | Wave 1 (saw, square, triangle, sine) | Wave 2 | Pitch 2 (±24 semitones) | Detune (±50 cents) |
| MIXER | Mix (osc 1 to osc 2) | Pulse width | Noise | Drift (analog-style wandering) |
| FILTER | Cutoff | Resonance | Envelope amount (±) | Type (LP12, LP24, BP, HP) |
| FILTER ENVELOPE | Attack | Decay | Sustain | Release |
| AMP ENVELOPE | Attack | Decay | Sustain | Release |
| LFO | Rate | To pitch | To cutoff | Shape (sine, triangle, square, S&H) |
| VOICE | Mode (poly, mono, legato) | Glide | Velocity to filter | Key tracking |
| OUTPUT | Drive | Volume | Octave | |
| TRACK MIX | Level | Pan | Reverb send | Delay send |

The presets are:

- Warm Pad, Sub Bass, Acid Line, Pluck, Brass
- Soft Keys, Lead, Strings, Glass Bell, Chord Stab
- Wobble, Noise Sweep, Hoover, Organ, Square Bass, Init

A `*` after the name means you have changed the sound since loading it.

---

## 10. Settings, mixing and effects {#s10}

SEL + GLO opens the settings. SELECT or EDIT pages through them, and HOME or SEL + GLO closes them.

| Page | KNOB 1 | KNOB 2 | KNOB 3 | KNOB 4 |
| --- | --- | --- | --- | --- |
| TEMPO | Tempo (20-300 BPM; with SEL 0.1 steps) | Swing | Launch (none, beat, bar) | Click (off, rec, on) |
| KEYS AND SCALE | Root | Scale | Keys (piano, in key) | Velocity of the keys |
| RECORD AND MIDI | Record quantise | MIDI out (off, clock, notes, both) | MIDI channel | Theme |
| REVERB | Decay | Tone | Low cut | Level |
| DELAY | Time (synced) | Feedback | Tone | Level |
| MASTER | Drive | Compressor | DJ filter | Pump (ducks on the drums) |

The scales are:

- Major, minor, dorian, phrygian, lydian, mixolydian, locrian
- Harmonic minor, melodic minor
- Major and minor pentatonic, blues, chromatic

The FM-1's keys have no velocity. Every note plays at the Velocity set here, 100 at first. Steps
take their velocity from it too.

---

## 11. Saving {#s11}

Stride saves your clips, sounds and settings by itself, about a second and a half after your last
change once the transport is stopped. It saves only when stopped because writing the flash pauses
the audio for a moment. SEL + SAVE saves at once, when stopped.

Each clip is saved on its own. If the power goes while saving, the copy before the cut is kept.

Undo (ENV) and redo (SEL + ENV) cover clip edits, recording, capture, deleting and copying, presets
and sound changes, the last eight of them.

---

## 12. MIDI {#s12}

Stride takes notes in over USB and on the TRS jack, on four channels in a row: tracks 1-4 on
channels 1-4 at first. Settings > RECORD AND MIDI > MIDI channel moves the first one. Notes that
come in play the track, and they are recorded and captured like the keys. On the drum track,
notes 36-51 are pads 1-16.

MIDI out has four settings:

- **CLOCK:** sends clock, start and stop. This is the default.
- **NOTES:** sends the clips' notes on the same channels.
- **BOTH:** sends both.
- **OFF:** sends nothing.

The FM-1 also appears as a USB audio input, so a computer can record Stride's output.

---

## 13. Troubleshooting {#s13}

- **The sound breaks up.** Too many synth notes at once: Stride lowers its polyphony by itself.
  Play fewer long notes, or shorten the releases.
- **Update mode.** Hold OCT- and OCT+ together for five seconds. The FM-1 goes into the chip's own
  update mode, where the installer can reach it.
- **Safe mode.** If Stride crashes twice while starting, it starts in safe mode: no sound, and USB
  on so you can reinstall. PLAY tries again.

### Recovering an FM-1 that won't start {#recovering-an-fm-1-that-won-t-start}

If the FM-1 shows up on USB as 4C4A:8057 (the chip's update mode), `tools/fm1_rescue.sh` puts the
stock firmware back. These are X0X's tools, unchanged. Otherwise, use
[FM-1-transporter](https://github.com/kurogedelic/FM-1-transporter).

---

## 14. Credits {#s14}

- **Stride's app:** the clip sequencer, the synth, the screens and the controls. GPL-3.0-only.
- **X0X** by Charles Vestal: the platform layer, the dual-core audio, the effects bus and master,
  the installer and the emulator. GPL-3.0-only.
- **Felucca** by Leo Kuroshita (@kurogedelic), Hügelton Instruments: the hardware layer, USB, the
  flash storage and the update loader.
- **The 909:** from [9W9](https://github.com/athousanddetails/schwung-9W9) (athousanddetails), after
  ER-99 by Matthew Cieplak.
- **The 808:** from [8W8](https://github.com/athousanddetails/schwung-8W8); its rim shot after
  sc808.
- **Dual-core findings:** Melodee (keremimo) and Jangada (zednaked), and speed-ups from Optimist.
- **Fonts:** Barlow Semi Condensed and Terminus (SIL OFL 1.1).

Ableton and Move are trademarks of Ableton AG. M-VAVE and FM-1 are trademarks of their owners.
