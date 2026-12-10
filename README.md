# Frame Tap U 0.5.5

<img width="1344" height="756" alt="Frame Tap U banner" src="https://github.com/user-attachments/assets/6eec8b51-559f-4e5a-b78a-ff2df7adf459" />

**An experimental Wii U homebrew receiver for Nintendo Switch video, audio, and controller input.**

Frame Tap U displays a Nintendo Switch stream on both the TV and the Wii U GamePad. It works with [Switch Frame Tap](https://github.com/TomasUribe/switch-frame-tap).

> **Development status:** Version 0.1 was built with GitHub Actions and displayed video on real Wii U hardware, with approximately 0.8 seconds of delay when exiting a game. Versions 0.2 and later have received PC-side testing of the network receiver and queue, but **version 0.5.3 has not yet been confirmed working on real Wii U hardware**. Treat this release as experimental.

## Features

- Nintendo Switch video displayed on the TV and GamePad.
- Stereo PCM audio at 48 kHz, played through SDL2.
- GamePad button and analog-stick input forwarded to the Switch.
- Selectable network modes, an on-screen performance monitor, CSV statistics, and diagnostic logs.
- Manual connection using the Switch's IP address.

## What's new in 0.5.3

- **More resilient packet handling:** Unknown, oversized, or malformed packets (including unusually large audio/video packets or invalid dimensions) are discarded instead of immediately disconnecting the receiver. When a video packet is discarded, the app requests a complete frame. A connection is dropped only if synchronization is lost.
- Discarded and invalid packets are recorded, including the 32-byte packet header, in `sd:/wiiu/apps/frametap/error.txt`.
- **Shutdown diagnostics:** Each shutdown step is written to `salida.txt`, which is overwritten on every exit. If the app hangs while closing, the last line can help identify the step where it stopped.
- SDL2 audio is initialized only after a connection is established and audio is enabled. With audio disabled using **-** in the menu, the app does not initialize or use SDL audio. This can help determine whether a shutdown hang is audio-related.

## Version history

### 0.5.2
- Fixed controller status flickering. Previously, the receiver treated the "controller accepted" flag as if it applied only to an individual packet, so it was lost when a later packet did not contain that bit. The accepted state is now retained for 3 seconds without a new header containing the flag.

### 0.5.1
- Fixed controller detection. Version 0.5 discarded header bit 128 before the app could read it. The controller status now changes to `YES` when the Switch accepts input.
- Added a **+** option before connecting to enable or disable controller input. The setting is saved in `mando.txt`.
- The monitor now shows the actual version and controller state: `YES`, `app`, `off`, or `Switch no`.
- Pressing **B** now displays "Disconnected" instead of "Connection lost".

### 0.5
- Added GamePad button and stick forwarding to the Switch using the `SFTI` message, matching the PC viewer's input protocol.
- Requires **Controls from the viewer** to be enabled in Switch Frame Tap on the Switch. If the option is disabled, Frame Tap U detects this and does not send controller input.
- Button mapping: A, B, X, Y, L, R, ZL, ZR, +, -, D-pad, analog sticks, and stick clicks. The GamePad's **TV** button acts as the Switch HOME button.
- Capture, gyroscope, and touchscreen input are not supported.
- While controller input is active, B, X, and Y are no longer assigned to the Wii U app. **Hold + and - for 1 second** to switch between controller mode and app mode. In app mode: B disconnects, X toggles the monitor, and Y controls audio.
- The app releases controller input when disconnected. If the app crashes, the Switch releases the controller after 0.5 seconds and disconnects it after 3 seconds.
- This version has not yet been tested on the Wii U console.

### 0.4.1
- Improved audio stability. In version 0.4, the audio queue was paused and cleared repeatedly during a session. The app now avoids pausing when data runs out, buffers 100 ms before playback starts, and skips a single packet if the queue falls more than 250 ms behind.
- The `audio_vacios` CSV field is informational only.

### 0.4
- Added Switch audio playback: stereo PCM at 48 kHz, using SDL2. **Game audio** must be enabled in Switch Frame Tap on the Switch.
- **-** toggles audio on or off; the setting is saved in `audio.txt`.
- The CSV includes `audio_cola_ms`, `audio_vacios`, and `audio_resync` for investigating stutter or audio delay.
- The default network mode is now 512K. **Y** no longer cycles through 64K, which performed worse in testing.
- Building this version requires the `wiiu-sdl2` package. Version 0.4 had not yet been built or tested on the Wii U console.

### 0.3
- The monitor and CSV now record the received resolution and the name of each rejected network option.
- Added a **64K** network mode; **Y** cycles the mode (`red.txt = 3`).
- Reduced the on-screen monitor to three short lines to cover less of the image.
- This version was checked with GitHub Actions but had not yet been built for the console.

### 0.2
- Split network reception and decoding into separate threads, using a short queue.
- Added three network modes, selectable with **Y** in the menu: **Basic (same as 0.1)**, **Enhanced 128K** (initial setting), and **Enhanced 512K**. The enhanced modes use additional network memory and TCP options, similar to Moonlight.
- Added an on-screen performance monitor (**X** toggles it) and session logging to `sd:/wiiu/apps/frametap/stats.csv`. New sessions are appended to the file.

## Performance monitor

| Field | Description |
|---|---|
| video / audio Mbps | Incoming data per second. |
| received / decoded / displayed | Frames per second received, decoded, and rendered. |
| decode ms | Time spent decoding each frame. At 60 FPS, a frame budget is about 16.7 ms. |
| full queue % | Percentage of time the network receiver had to wait because there was no room for video data. |
| on Switch ms | Age of the frame on the Switch when it was sent; this is not the total end-to-end latency. |

These are diagnostic hints, not definitive measurements. A high **full queue** value and decode times near or above 16 ms may point to decoding limits. A nearly empty queue combined with a low frame rate and an increasing **on Switch** value may point to network or transmission issues. A received frame rate below 60 FPS can also be normal when the game itself runs at 30 FPS.

### Comparing network modes

Use the same scene at 720p Low for 30–60 seconds per mode. Press **B** to disconnect, **Y** to change the mode, and **A** to reconnect. The Basic mode already uses separate threads; to compare against the original 0.1 implementation, use the older 0.1 `.wuhb` file.

## Building

The output file is `frametap.wuhb`. Choose one of the following methods.

1. **Docker** (from the project directory):

       docker build -t frametap-builder .
       docker run --rm -v "$PWD":/project frametap-builder make

2. **GitHub Actions:** Push the project folder, including `.github`, to a repository. Open **Actions > build** and download the `frametap-wuhb` artifact.

3. **Local devkitPro installation:**

       dkp-pacman -S wiiu-dev ppc-freetype wiiu-sdl2
       make

If the build fails, include the complete first error message when reporting the issue.

## Setup and usage

1. On the Wii U, copy `frametap.wuhb` to `sd:/wiiu/apps/`.
2. On the Switch, install and launch Switch Frame Tap. Set **Connection** to **Network**, **Max resolution** to **720p**, and start with **Low** quality. Restart the Switch if required by the sender.
3. Connect both consoles to the same network. A wired LAN adapter for the Wii U is recommended.
4. Close the PC or Android viewer if it is running; the Switch sender supports only one viewer at a time.
5. Launch Frame Tap U, enter the Switch's IP address using the D-pad, and press **A**.
6. Launch a game on the Switch. The Switch Frame Tap module may take about 30 seconds after startup to become available.

**Controls:** B disconnects. HOME exits the app. The Switch IP address is saved in `sd:/wiiu/apps/frametap/ip.txt`.

To use controller forwarding, enable **Controls from the viewer** in Switch Frame Tap on the Switch and enable controller input in Frame Tap U before connecting.

## Current limitations and notes

- The project is experimental. Features added after version 0.1 still require confirmation on real Wii U hardware.
- No automatic device discovery or automatic reconnection.
- Both consoles must be connected to the same local network; a wired connection for the Wii U is recommended.
- Controller forwarding requires the corresponding viewer-input option in Switch Frame Tap.
- Capture, gyroscope, and touchscreen input are not supported.
- Colors may look slightly different because the shader is based on Moonlight and has not been calibrated for the Switch's color format.
- Large or malformed packets are handled by the 0.5.3 receiver; loss of synchronization can still terminate the connection.

## First-test checklist

When testing on a real Wii U, please check:

1. The app launches and displays the IP address screen.
2. The app reports **Connected** and displays an image after a Switch game is opened.
3. Video smoothness and latency in both a menu and a game with significant motion.
4. Any blocks, flickering, freezes, or crashes, including how long it takes for them to occur.
5. Whether B and HOME respond correctly.
6. Audio playback and controller input, if those features are enabled.

Please include the Wii U model, connection type (Wi-Fi or Ethernet), Switch Frame Tap settings, and relevant files from `sd:/wiiu/apps/frametap/` when reporting a problem.

## PC-side tests

Run the available tests from the project directory:

    python3 tests/test_sft.py
    cc -pthread tests/queue_test.c src/queue.c -o /tmp/queue_test && /tmp/queue_test

## License and third-party components

This project is licensed under **GPL-3.0-or-later** (see `LICENSE`).

Parts of `src/font.c`, `src/font.h`, and `src/shaders/` come from [Moonlight Wii U](https://github.com/GaryOderNichts/moonlight-wiiu). `src/video.c` is based on its decoder and rendering implementation, and `src/net.c` is based on its network configuration. The network receiver is original project code and does not include code from Switch Frame Tap.

## Credits

- **Yesica landay** — Project idea, real-hardware testing, and project direction.
- **Claude** (Anthropic) — Client implementation, including protocol, video, audio, and controller features.
- **Gemini** (Google) — Banner artwork.
- **ChatGPT** (OpenAI) — Project documentation and presentation text.
- **Sender protocol:** [Switch Frame Tap](https://github.com/TomasUribe/switch-frame-tap).
- **Video, shaders, and font components:** [Moonlight Wii U](https://github.com/GaryOderNichts/moonlight-wiiu) (GPL-3.0).
