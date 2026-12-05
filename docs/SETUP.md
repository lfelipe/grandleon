# Build and run Grandleon from source

For a published build, follow the [player’s guide](PLAYING.md). Campaign authors can start
with [their first battle](CREATING_A_GAME.md). This guide covers building the 0.6
development version and setting up optional console builders.

## Linux desktop bundle

```sh
platform/godot/scripts/build-steamos.sh --output out/grandleon-pc
GRANDLEON_WINDOWED=1 out/grandleon-pc/launch-pc.sh
```

The builder downloads the pinned Godot runtime and verifies its checksum.
Creating games, importing and exporting portable projects, playtesting, and
making Linux player builds all work locally. Nintendo 64 and PlayStation
exports become available when their optional builder payload is installed.

## Working on Grandleon

### Windows builds for 0.6

To build the Windows bundle from source, put Git, Python 3.11 or newer, CMake, Ninja and a
MinGW-w64 compiler with C++ threading support on your PATH, then run:

```powershell
python platform/godot/scripts/build-windows.py
```

The output is `out/grandleon-windows`. Start it with `launch-pc.cmd`. The bundle
includes Godot 4.7.2, the native extension, artwork, audio, translations and Steel
and Cedar. Players need no separate compiler or Godot installation.

To check the installed creator, export a new campaign and play it to victory:

```powershell
python platform/godot/scripts/check-pc-acceptance.py `
  --bundle out/grandleon-windows --output out/windows-acceptance
```

This check uses its own project library and leaves the installed bundle alone.
It removes its disposable creator copy before launching the exported game, and
keeps logs and a victory screenshot. Use a new output directory for each run.

For release acceptance, supply the downloadable ZIP through `--archive`
instead of `--bundle`. The runner extracts it into a fresh accented path
and records the ZIP's SHA-256 and byte count in `result.json`.

Linux developers can cross-build with `cmake/toolchains/WindowsMinGW.cmake`,
then package and check the Windows application under Wine:

```sh
python3 platform/godot/scripts/build-windows.py --no-build \
  --build-dir build-windows-cross06 --package path/to/steel-and-cedar.gpk \
  --wine /usr/bin/wine64 --output out/grandleon-windows
python3 platform/godot/scripts/check-pc-acceptance.py \
  --bundle out/grandleon-windows --output out/windows-acceptance \
  --wine /usr/bin/wine64
```

Compile the supplied package from Steel and Cedar. Packaging verifies the pinned
runtime download, imports Windows resources and refuses to overwrite an existing
output. The Windows-target test suite and rendered creator-to-victory
flow pass under Wine. Wine runs the engine directly because its console relay can
hang after the game exits; the native Windows check uses `launch-pc.cmd`.

The manual **Quality** workflow runs the Windows native build and test suite.
Select the graphics runner option to also run the creator-to-victory check.
That option uses a Windows runner labeled `grandleon-graphics` with an active
desktop and working graphics and audio. Check controllers, audio, saves,
language switching and accented paths on a clean Windows installation.

#### Optional console builders on Windows

The PC editor can use the same Nintendo 64 and PlayStation builder payloads
through WSL 2. Install a default Linux distribution and install Bubblewrap in
it. For Ubuntu, run `sudo apt install bubblewrap` in its WSL terminal. Extract
each builder into the `builders` folder next to `launch-pc.cmd`, with the
manifest at `builders/nintendo64/builder.json` or
`builders/playstation/builder.json`. Use a local drive accessible from WSL
for the editor installation and its project library.

If an export reports `WSL: Failed to translate`, check that your WSL terminal
can open the editor's folder and the project library. For a drive that WSL
has yet to mount, mount it in your default distribution or move the affected
folders to a mounted drive such as `C:`.

Open **Finish & Export** to check each builder. The editor passes the selected
campaign to the Linux payload and collects the output in Windows. The
payload builds inside its usual Bubblewrap sandbox. Desktop editing, playing
and exporting PC games work without WSL.

### Android development build for 0.6

The Android application includes both the player and campaign editor. Build it
on Linux with Java 17, CMake, Ninja, SCons, the host Godot 4.7.2 executable and the
Android SDK packages below:

```sh
sdkmanager "platform-tools" "platforms;android-36" \
    "build-tools;36.1.0" "ndk;28.1.13356709" "ndk;29.0.14206865"
python3 platform/godot/scripts/build-android.py --sdk /path/to/android-sdk
```

The script builds ARM64 and x86_64 native extensions and compiles the included
campaign. On first use it rebuilds the Android part of the Godot export
templates. The document picker patch enables non-local providers. The surface
lifecycle patch preserves Android's surface destruction event when the app
returns to the foreground during a render. The build applies both patches to
pinned Godot 4.7.2 source and verifies the native libraries match the official
templates byte for byte. [Picker patch](../platform/godot/scripts/android-document-picker.patch) · [Surface lifecycle patch](../platform/godot/scripts/android-surface-lifecycle.patch)

Gradle uses NDK 29 for the templates and the
extension uses NDK 28. The script caches the rebuilt templates and records their
hashes. It creates
`out/grandleon-android-development` with an APK and build information. Choose a
new `--output` directory for subsequent builds. Use `--java-home` or `--godot`
if those tools are installed elsewhere. This is a development build, signed
with a local key kept under `build-android`; it is not an official release.
For an in-place upgrade of a previous development build, reuse its
`--build-dir` or copy its `debug.keystore` to the new build directory before
exporting.

Run the surface regression on an Android test guest with the path to a pinned
Godot source checkout, the SDK path and the guest's ADB serial. The test compiles
the render thread's Java source and runs it on Android without opening a game.

```sh
bash platform/godot/tests/android_surface_lifecycle/run.sh /path/to/godot /path/to/android-sdk emulator-5554
```

Install on a selected device with:

```sh
adb -s DEVICE_SERIAL install --no-incremental -r \
    out/grandleon-android-development/grandleon-android-development.apk
```

Incremental ADB installs of both the release candidate and the rebuilt APK caused a linker crash on the Android 15 emulator with 16 KiB pages. Both APKs cold-launched after the streamed install above. [Android install comparison](COMPONENT_BACKLOG.md#android-two-controller-replay)

A 64-bit Android 7.0 or newer device with OpenGL ES 3.0 is required. The APK includes all
built-in artwork and audio, so it is currently about 450 MB. Physical phone
and tablet testing remains on the [Android work list](../TODO.md#android-player-and-editor).

For emulator testing, use host graphics, or `-gpu swangle` on a headless
machine. Direct SwiftShader modes can fail to compile Godot canvas shaders.
Software emulation is useful for interaction checks; it does not measure
phone or tablet graphics performance.

To check startup for the normal preview, install the candidate APK on the
test phone, tablet or emulator and dismiss Android's first-use prompts. Run
the check with Python and Pillow installed. It verifies the installed APK's
digest, cold-launches the player, and saves its foreground framebuffer,
renderer log, device model, ABI and SDK. Use the serial shown by `adb devices`
for the target you want to test.

```sh
python3 platform/godot/scripts/check-android-player.py --serial emulator-5554 \
    --apk out/grandleon-android-development/grandleon-android-development.apk \
    --output out/android-startup-evidence
```

For a 16 KiB startup check, add `--page-size 16384` and disable Android's page
size compatibility mode during the test. This option verifies the page size
Android reports to userspace. To also require 16 KiB pages from an ARM64
kernel, add `--kernel-page-size 16384 --kernel-arch aarch64`. The checks stop
before launching the app if any requested value differs. [Android page size testing](https://developer.android.com/guide/practices/page-sizes#test)

To verify the APK uses its ARM64 libraries, add `--app-abi arm64-v8a`. The
check reads the installed package's primary ABI and records the device ABI
and native bridge separately. Use a physical ARM64 device for hardware
acceptance.

Tap to select units and destinations; drag to pan and pinch to zoom. Unit
actions appear after selection; secondary controls live in the game menu.
Same-device two-player games also have a player-switch button. Android Back cancels the
current action or opens the menu. Returning from the background leaves the
game paused until you resume it.

**Settings → Graphics** offers Auto, Low, Medium and High. Auto uses a
conservative hardware recommendation; a manual choice stays selected after
restarting. Changes apply immediately. Low reduces 3D
resolution and disables dynamic shadows; Medium keeps shadows at a lower 3D
resolution. Text, touch controls and campaign rules stay the same at every level.

In the map editor, choose terrain and drag across cells to paint. Switch on
**Pan map** when you want to move around instead; the zoom buttons change the
editing scale.

Use **Playable campaign** to export a `.grandleon.game.zip` that another
Android or PC installation can open with **Open campaign file**. Use
**Editable project** to keep a `.grandleon.zip` copy for further editing.
Android uses the system file picker, so no broad storage permission is needed.
If the Android 7 picker shows the ZIP contents, go back, press and hold the
archive, then tap **Open** to import the whole file.
N64 ROM and PS1 disc builds remain PC-only: transfer the editable project to
the PC editor when you need those exports.

For automated Android editor checks, build a separate test application with
`build-android.py --ui-test --output out/android-ui-checks`. It uses its own
package and storage, leaving the regular app's campaigns and saves alone.
With an Android emulator running, use:

```sh
python3 platform/godot/scripts/test-android-ui.py --serial emulator-5554 \
    --apk out/android-ui-checks/grandleon-android-development.apk \
    --profile compact-phone --output out/android-ui-results
```

The other profiles are `wide-phone` and `tablet`; `--cutout corner` also
checks an Android display cutout. The runner uses actual Android input and
system file pickers, writes screenshots and results, and needs a keyboard-free
emulator configuration to exercise the on-screen keyboard. The runner checks
that `adb -s emulator-5554 shell am get-config` reports `nokeys`; an AVD setting
alone is insufficient if its image still exposes an AT keyboard. Detach that
emulated keyboard or use another touch-only image before running the check.
Hardware keyboards, controllers, audio and graphics speed still need device testing. Do not share
the test APK as the player application.

### Campaign library in 0.6

The development branch adds **Browse Campaigns** to the Godot home menu. It
loads the [official catalogue](https://github.com/lfelipe/grandleon-campaigns)
automatically. Choose **Download**, then **Play**. Games offering a choice of
one or two players use the usual player selector. Installed campaigns remain
available offline and appear on the home screen too.

Newer versions offer **Update**. The player checks the downloaded package
before switching versions. Compatible updates keep your progress. If saves
are incompatible, choose **Keep installed version** to continue your game,
or **Update and start fresh**. Previous save files remain on your device.

To use a community catalogue, paste its public HTTPS JSON URL into the browser
and choose **Add catalogue**. No GitHub login is needed for public catalogues.
Each source has separate downloads and saves. The first packages rely on
built-in artwork and audio; packages requiring other asset packs are shown as
unavailable until that support is implemented. The published 0.5 application
does not include this browser yet.

### Linux development environment

On Ubuntu 26.04, install the host tools:

```sh
sudo apt-get update
sudo apt-get install -y --no-install-recommends \
    build-essential ca-certificates clang cmake git \
    libsdl2-dev nodejs npm python3 python3-venv xvfb
```

Then prepare the checkout and run the gate:

```sh
git clone <url> grandleon
cd grandleon
scripts/setup.sh
scripts/local-ci.sh
```

`scripts/setup.sh --check` reports missing dependencies without changing the
machine. The gate tests a clean clone of the current commit, so commit local
changes before running it.

The dev container is an optional equivalent environment. It runs
`scripts/setup.sh` when created; see [the dev-container notes](../.devcontainer/README.md).

## Console builds

To export from the editor, extract each optional builder into the `builders`
folder beside the desktop launcher. For example, the N64 manifest goes at
`builders/nintendo64/builder.json`. Linux uses Bubblewrap. On Windows, see
[Optional console builders on Windows](#optional-console-builders-on-windows).

To work on the console code, use the pinned containers. Install any Docker-compatible runtime,
then configure CMake with its command name if it is not `docker`:

```sh
cmake -S . -B build \
    -DGRANDLEON_BUILD_TESTS=ON \
    -DGRANDLEON_DOCKER=podman
```

The local gate runs console checks automatically when a container runtime is
available. These flags select them explicitly:

```sh
scripts/local-ci.sh --n64
scripts/local-ci.sh --playstation
scripts/local-ci.sh --consoles
scripts/local-ci.sh --no-consoles
```

The first console build takes longer because it obtains the pinned toolchain.
Run console targets from the host rather than from inside the dev container;
the host container daemon cannot resolve the checkout's container-only path.

See [Console renderer](CONSOLE_RENDERER.md) for the playable console experience,
exports, and current limits.

## Optional SDL2

Without `libsdl2-dev`, the terminal client still builds and plays. The SDL
window and its presentation test are the only pieces omitted. `ccache` is also
optional; CMake uses it automatically when available.

For build conventions and contribution checks, continue with
[Coding](../CODING.md).


## Checking LAN co-op

Use matching 0.6 development builds on the same network. Host a campaign on
one device and select it from **Join a LAN game** on the other. The host stores
shared saves; hosting that campaign again resumes both armies. Direct joining
also accepts `host-address:port` when needed. Internet matchmaking is not part
of the LAN build.

Run the real UDP discovery, ENet, campaign save/resume, guest-input and bell
movement regressions with:

```sh
platform/godot/scripts/smoke-lan.sh build-godot
```

Enable the UDP relay for the timeout check to drop traffic while both peers
keep their sockets open. The suite tests a brief outage and a longer outage
that lasts through the first automatic retry. When traffic returns, it checks
the restored seat, the shared battle and the host's pause state.

```sh
GRANDLEON_LAN_TEST_NATURAL_TIMEOUT=1 platform/godot/scripts/smoke-lan.sh build-godot
```

## Checking touch layouts

Run the local input, phone/tablet layout and touch-player checks with:

```sh
platform/godot/scripts/smoke-mobile.sh build-godot
```

The campaign checks include long chapter names, larger text, scrolling to the
last action, and reordering chapters in English and Portuguese. The suite also
creates equipment, story scenes and roles with accented names and compiles the
results. Desktop layout checks complement Android emulator and physical-device
testing.

## Checking interrupted local games

The Godot player keeps automatic recovery for local solo and same-device
co-op separately. Manual save slots remain between-battle checkpoints.
Run the native recovery, full-player pause/resume and forced-termination tests:

```sh
platform/godot/scripts/smoke-local-recovery.sh build-godot
```

These checks kill desktop Godot processes without shutdown callbacks. They
also exercise accented save paths, compatible campaign updates, interrupted
file replacement and damaged-file fallback. An Android 15 x86_64 emulator also restores solo and same-device co-op after
a force-stop through the normal menus, including across an in-place app update.
Physical-device termination and update checks remain on the release checklist.
