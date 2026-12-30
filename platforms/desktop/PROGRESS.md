# Progress

Plan: 1. start up and draw, 2. sound, 3. projects, 4. new features chosen by Max.
Steps 1-3 are built. Next: Max tests the app on the Tracker+, then reviews.

## Done

- The real Tracker code runs in the app and draws all its screens in the window.
- The Tracker+ in Desktop Mode shows the same picture and lights; its pads, buttons and knob work
  the app. It reconnects by itself, and a damaged message repairs itself.
- Connecting: with the app open, the Tracker+ enters Desktop Mode by itself, and leaves it 10 s after
  the app is gone. It waits while it plays, saves, has something held down, or shows Config, File, the
  Sample Loader, Sample Editor or Sample Recorder. After Shift + Config it stays out until the app was
  gone for 10 s. Its open project stays in memory, and unsaved changes go to its Workspace at once.
- Sound: samples (long ones stream from disk), pattern playback, sample editor effects, master
  volume, equalizer. Tracker > Sound Output chooses the Tracker+ (the Mac while it is not there) or the
  Mac. Never both at once: they would be slightly apart.
- Samples are no longer limited by the Tracker+'s memory, and the Sample Loader does not show it. One
  load, of one or more files, can be 101 minutes of stereo; the project can hold more. The Sample
  Editor takes 12 min 40 s (Tracker+: 44 s).
- Projects: a Mac folder stands in for the SD card. Save, open, autosave, save on closing, WAV export.
- Versions: the app has its matching firmware inside, shows whether the Tracker+ runs it (Tracker >
  Versions) and copies it to the SD card over USB.
- Firmware: leaving Desktop Mode loads the Tracker+'s own font again; the waiting text names the app.

## How it was checked

| What | How |
| --- | --- |
| Firmware for all 3 devices | compiled by GitHub Actions |
| Original and Mini unchanged | firmware files byte for byte the same as before (same compiler) |
| Picture, input, lights, reconnecting, leaving | simulated: a second copy of the Tracker code plays the Tracker+ |
| Connecting by itself, waiting, staying out | simulated: `tests/connect_test.js`; the app's MIDI message on a GitHub Mac. Real Tracker+: not yet |
| Pitch, volume, pattern timing, projects | simulated: `tests/` |
| Loading, playing and editing big samples | simulated: `tests/memory_test.js` |
| Sound maths | against real ARM instructions in an emulator |
| Project, pattern, instrument and settings files | every field at the same place as in the firmware |
| The packaged app | started and used by a test on a GitHub Mac |
| Copying firmware to the card | simulated with a folder; the real card and ejecting it: not yet |
| Choosing the sound output | `tests/app_test.js`, with a made-up list of outputs |
| Real USB connection, sound delay, real projects | not yet: needs Max's Tracker+ |

## Does not work yet

- Bass Boost and Space on the Master screen do nothing.
- Recording in the Sample Recorder is silent: no input reaches the app.
- Pictures in the image viewer, games, radio.
- Left out on purpose: synth engines, `.ptfx` effects, MIDI. A project keeps its synth settings and
  patches.
- Desktop Mode can also be chosen inside the app, where it only shows the waiting screen.

## Decisions

- The Tracker code is compiled to WebAssembly in an Electron app: 32-bit like the Tracker+, so files
  stay compatible, and the USB connection works as in the Chrome test page.
- The app is not signed with a paid Apple account: macOS asks once before opening it.
- The app makes no internet connection, so it cannot tell when a new build exists. Versions > Find New
  Versions opens the builds page in the browser. A new app always brings its firmware.
- No protocol change: `kProtocolVersion` stays 1.
- Dividing by zero gives zero, as on the Tracker+ (`tools/arm_division.js`); the code relies on it.

## Open points

- A project made in the app can be too big for the Tracker+ itself: samples over 44 s play there but
  cannot be edited, and long wavetable or granular samples may not load.
- Start and end points and slices are saved in 65535 steps per sample, also in the app. In a 10-minute
  sample one step is 9 ms.
- The app uses the Tracker+'s display memory. If the app and firmware come from different versions,
  icons could look wrong on the Tracker+ after leaving Desktop Mode, until it is restarted.
