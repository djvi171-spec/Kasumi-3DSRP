# PlayStation Remote Play in Kasumi

This experimental New 3DS build runs the direct 3DSRP client inside Kasumi.
It targets the New 3DS, New 3DS XL and New 2DS XL. No separate 3DSRP
installation, PC or relay is required. Use your own console on a trusted
local network. PS4 requires system software 8.0 or newer.

## Install and pair

1. Back up `sdmc:/3ds/kasumi/` and `sdmc:/3ds/n3ds-remoteplay/` if present.
   On a homebrew-enabled handheld, copy the CIA to the SD card and install it
   with FBI. **The CIA replaces an existing Kasumi installation** (title ID
   `0004000004B53400`). To keep your existing installation, put the 3DSX in
   a separate folder under `sdmc:/3ds/` and open it in Homebrew Launcher.
   Both builds share SD data. The built-in updater offers upstream Kasumi
   releases, which can replace this modification.
2. Connect the handheld and console to the same network. Enable Remote Play
   on your PS4 or PS5. Keep the console awake for first pairing.
3. In Kasumi choose **PlayStation → Consoles → Add console**. Enter the
   console's local IPv4 address and the Base64 PSN account ID for the
   console user. This is a 12-character value ending in `=`. A 16-character
   hexadecimal ID in Chiaki byte order also works. A username or email
   won't work. You can use the Account ID from an existing Chiaki setup.
4. Get a fresh eight-digit code on the console. On PS5 use **Settings →
   System → Remote Play → Link Device**. On PS4 use **Settings → Remote
   Play Connection Settings → Add Device**. Enter it on the handheld.
   Pairing saves the console and starts the session. If the console requests
   its separate four-digit login passcode, enter it on the handheld.
5. For future sessions choose **Connect**. To switch consoles, highlight
   another saved address in **Consoles**, press A, then B and **Connect**.
   If the console changes IP address, highlight its address and press Y.

## Video settings

Tap **Settings** or press **Y** on the ready screen. Tap **Resolution** or
**Frame rate** to cycle the value, or use the D-pad and A. Press **B** to
return. During a session, open **START → Settings**. Changes save
automatically and apply on the next connection.

![Remote Play settings](../docs/assets/remote-play-settings.png)

The default is **360p at 30 FPS**. You can also request **540p** (960×540)
and **60 FPS** independently. The menu shows the requested stream profile.
The 3DS top screen stays at 400×240, and actual playback depends on the
console, Wi-Fi and hardware decoder. If the picture stalls or the decoder
rejects the stream, try 360p at 30 FPS. All modes use H.264 at 2 Mbps
with Opus audio.

## Controls and data

- Tap **Connect** to start, or use Up/Down and A. Press B or tap
  **Cancel** during discovery or connection to stop the attempt.
- B/A/Y/X correspond to Cross/Circle/Square/Triangle. L/R send L2/R2.
  ZL/ZR send L1/R1. Use the touch screen for the PS button and touchpad.
- SELECT opens the magnifier. START opens the session menu. Select
  **Back to Kasumi** and choose whether to leave the console awake or
  put it into rest mode. At the ready screen, B returns to the hub.
- Kasumi shares `consoles.bin` in `sdmc:/3ds/n3ds-remoteplay/` with the
  standalone direct client. It imports the previous `settings.bin` on first
  use and saves its own preferences in `kasumi-settings.bin`. Changes
  to pairings affect both. Keep this directory private. It contains console
  credentials. Link codes and login passcodes are never saved to disk.
  The optional 3DSRP usage reporting module is omitted. Kasumi's own
  reporting and update settings still apply.

## Integration and verification

Based on [Kasumi 6222c56](https://github.com/p0mpurin/Kasumi/tree/6222c56cc30c415445177dee7cc860ec1130f709)
and [3DSRP a50a310](https://github.com/aurorastudios84/3dsrp/tree/a50a310b05dbf15a93d0610862c5a2815d9ed8c4).
See [build instructions](../README.md#building) and [credits](../THIRD_PARTY.md).
The source bundle includes the pinned Chiaki tree under
`build-chiaki/chiaki-ng`. From a Git checkout, the build script fetches it
or uses a local 3DSRP checkout set via `RP_REPO`.

Kasumi retains SOC and Citro2D while the embedded client owns input and
audio. The 3DSRP decoder driver has separate symbols from libctru's MVD
driver. Remote Play runs only when the other services are idle. It leaves
the last selected library and its login in place.

After building Chiaki, run `python3 tests/run_playstation_test.py` on a
POSIX host with a C compiler. It checks account parsing, PS4/PS5 records,
settings, input mapping and the session loop using simulated hardware and
network events. A physical test should cover first pairing, video, sound,
touch, sleep, disconnect, reopening a saved console and a subsequent Steam
Link session. Live playback and installation have not been verified here.
