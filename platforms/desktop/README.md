# Tracker Desktop (Mac app)

The Tracker CE software of the Tracker+, compiled for a Mac. The Tracker+ in Desktop Mode is its
screen, controls and sound output. It enters Desktop Mode by itself when the app is open, or with
Config > USB > Desktop Mode.

How it works:

- `core/` is compiled to WebAssembly, which is 32-bit like the Tracker+, so projects and settings
  have the same layout in memory and on disk. `src/` stands in for the Tracker+ hardware.
- `app/` is the Mac app (Electron). The Tracker code runs on its own thread (`engineWorker.js`).
- `src/Ft812.cpp` is the display chip in software. It turns what the Tracker code draws into
  commands for two screens: the window and the Tracker+. Only changed bytes are sent.
- The messages to the Tracker+ are described in `core/interface/desktopMode/desktopLink.h`.
- Outside Desktop Mode the Tracker+ has no serial port. The app then sends a short MIDI message about
  once a second (`core/interface/desktopMode/desktopCall.h`). The Tracker+ answers by entering Desktop
  Mode, but only when it is not in use (`Interface::isReadyForDesktopMode`).
- `icon/` is the app icon: `icon.svg`, a simpler drawing for the smallest size, and the `.icns` made from them.
- A folder on the Mac stands in for the SD card.
- Samples have 1 GB of memory while they load (Tracker+: 60 MB). After that, long ones play from the
  Mac's disk, so a project can hold far more. The Sample Editor has 256 MB of its own.
- The app carries the Tracker+ firmware it belongs with (`app/engine/firmware/`, put there by the
  workflow). Tracker > Versions compares it with the Tracker+ and copies it to the SD card.
  The firmware is named after its content, not a commit, so a change to the app alone needs no new
  firmware, also when it touches `core/` inside `PLATFORM_DESKTOP`.

Left out: the synth engines and `.ptfx` effects (ready-made ARM code), MIDI, games, pictures, radio.

Build, with [Emscripten](https://emscripten.org) 7.0.5 and Node 22 or later:

    source <emsdk>/emsdk_env.sh
    make -j8
    cd app && npm install && npm start

Tests, no hardware needed (`OUT=<folder>` saves the screens as pictures):

    node tests/link_test.js      # window and Tracker+ show the same, input, lights, reconnecting
    node tests/connect_test.js   # the Tracker+ enters and leaves Desktop Mode by itself
    node tests/project_test.js   # save, open and save again
    node tests/sound_test.js     # pitch, volume, pattern timing
    node tests/memory_test.js    # samples far bigger than the Tracker+'s memory
    node tests/random_test.js 1  # random pads, buttons and knob turns
    tests/dspinst_test.sh        # sound maths against real ARM instructions (Linux, qemu-user)
    NODE_PATH=app/node_modules node tests/app_test.js

The workflow "Build Mac App" builds, tests and packages the app on every push.
