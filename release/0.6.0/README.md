# Grandleon 0.6.0 development preview

Grandleon lets you build and play tactical RPG campaigns. Version 0.6.0 brings
the Creator and player to Windows and Android, joins PC and Android players
over LAN, and expands the playable **Steel and Cedar** campaign.

## What’s new

- Build a first battle from named heroes, then add shops, loot and optional
  routes. Edit solo and two-player formations separately.
- Play **Steel and Cedar** solo or in co-op. Explore a castle room by room,
  take an optional escort mission and find evidence that can change the ending.
- Join a LAN game from PC or Android and resume together from the host's save.
  Install campaigns with **Browse Campaigns** and play them offline.

## Run a 0.6 build

Back up your editable projects before upgrading. The Creator opens 0.5 projects
and upgrades them directly from schema `1.4.0` to `1.5.0`.

| Build | How to start |
| --- | --- |
| Linux x86-64 | Extract and run `launch-pc.sh`. |
| Windows x64 | Extract and run `launch-pc.cmd`. |
| Android preview | Install the APK on a 64-bit Android 7 or newer device with OpenGL ES 3.0. |
| Console games | Open the N64 `.z64` or keep the PlayStation `.bin` and `.cue` together and open the `.cue`. |
| Optional console builders | Install the target’s builder beside the desktop launcher. |

The PlayStation disc has no Sony licence sector and needs a compatible
emulator or hardware setup. Both consoles target 30 FPS. Scrolling on large
PlayStation castle maps can drop below 30 FPS. The N64 preview targets NTSC
timing. The Android APK is a development-signed preview.

The console field kit includes games, test saves and hardware instructions.
Physical console and Android checks are still open for this preview.
[Downloads and checksums](https://github.com/lfelipe/grandleon/releases/tag/v0.6.0) · [Setup](../../docs/SETUP.md) · [Creating a game](../../docs/CREATING_A_GAME.md) · [Console controls](../../docs/CONSOLE_RENDERER.md)

## Release handoff

Stage the Linux, Windows and Android downloads, the console field kit and both
optional builders. Upload them alongside `release-evidence.json` and its
companion ZIP. The manifest records the exact build revision for each download
and the checks still open. Verify the staged files, upload to a GitHub draft,
and read back the files before publishing. [Download verification](#github-releases-readback)

## Candidate evidence

Run the evidence generator from the checkout used for the release builds.
If the generator is in a separate checkout, pass the build's checkout root
with `--source-root`.
Supply each downloadable file, including both files in a PlayStation disc
pair, the shipped notices, and the toolchain version or pinned revision.
Attach logs for the checks that ran and name any scenarios still unverified.
The manifest records exact file hashes, the release version and whether the
source checkout had local changes. Ship it alongside the candidate downloads.
[Evidence generator](../../scripts/write-release-evidence.py)

If a candidate pairs an existing download with a rebuilt builder, use
`--artifact-source NAME=CHECKOUT` for the rebuilt archive. Each checkout must
declare the same release version. The override records the named artifact's
Git revision and dirty status. Check the archive's embedded build revision
against that checkout when you audit the package. Bind the desktop download,
builder archive and output bytes together in the console export report.

Verify the staged downloads and notices before uploading the manifest.
The verifier checks filenames beside the manifest and directly inside each
`--search-root` directory. Keep one copy of each recorded filename across
those directories. Add `--with-logs` and the log directories to verify the
bytes behind the recorded verdicts, including any failed checks.

Use `--relative-paths` when staging a complete candidate in one directory
tree. Put the manifest at the root and keep each console export in its
own subdirectory. This preserves the filenames inside each BIN/CUE pair
when separate exports both produce `game.bin` and `game.cue`. Verify
these manifests with `--verify` and `--with-logs`. The verifier resolves
each file from the manifest's directory, so the whole candidate tree
can move together.

To check a download with only the manifest and the downloaded file, use its
key under `artifacts` and the file's local path. Repeat `--verify-artifact`
for each download, including both files of a distributed PlayStation disc
pair. This mode compares the selected files' sizes and SHA-256 hashes.

```bash
python3 scripts/write-release-evidence.py --verify release-evidence.json \
    --verify-artifact windows=grandleon-0.6.0-windows-x64.zip
```

Run desktop launcher acceptance with `check-pc-acceptance.py --archive`
against the Linux tar.gz and Windows ZIP you plan to distribute. For Windows, name the
download with `--artifact windows=staging/downloads/windows.zip` and bind the
result with `--passed windows-launcher=out/windows-acceptance/result.json`
and `--artifact-check windows-launcher=windows`. The generator checks the
report's tested byte count and SHA-256. Verification with `--with-logs`
checks that binding again.

For a check that covers several files together, such as a boot test for a
PlayStation BIN/CUE pair, put the named identities in the report's
`tested_artifacts` object. Use one `--artifact-check CHECK=ARTIFACT` option per
file. The verifier checks every identity against the same report. Reports
that cover a single file can keep using `tested_artifact`.

For the Android rendered-startup check, bind its `startup.json` to the named
APK in the same way. The result covers the recorded emulator and renderer.
[Android startup checkpoint](../../docs/SETUP.md#android-development-build-for-06)

```bash
python3 scripts/write-release-evidence.py --verify staging/release-evidence.json \
    --search-root staging/downloads --search-root staging/notices
```

### GitHub Releases readback

GitHub Releases uses a flat list of named assets. Upload the files under
`downloads/` as individual assets, including the console field kit. Include
the same `release-evidence.json` as a standalone asset and in a companion ZIP
with the remaining files recorded in the manifest. The ZIP preserves their
paths and keeps each WSL disc pair together.
[GitHub release assets](https://docs.github.com/en/rest/releases/assets#upload-a-release-asset)

From a repository checkout, verify the relative-path candidate and create
the companion ZIP in a fresh staging directory. The packager checks that
the manifest, companion ZIP and individual downloads have distinct filenames
in the flat asset list.

```bash
asset_stage=$(mktemp -d)
python3 scripts/write-release-evidence.py --verify staging/release-evidence.json \
    --support-zip "$asset_stage/grandleon-0.6.0-release-evidence.zip"
```

After publication, download the asset set into a fresh directory. Use the
retained staging manifest as the expected candidate. The verifier reports
missing and unexpected assets, matches both downloaded manifest copies
against it, and checks the individual downloads, companion ZIP files and
acceptance reports directly. [GitHub CLI download command](https://cli.github.com/manual/gh_release_download)

```bash
asset_readback=$(mktemp -d)
gh release download v0.6.0 --repo lfelipe/grandleon --dir "$asset_readback"
python3 scripts/write-release-evidence.py \
    --verify staging/release-evidence.json \
    --readback "$asset_readback" grandleon-0.6.0-release-evidence.zip
```

### Physical device acceptance

Use the downloads recorded in the candidate evidence. Record the hashes of
the N64 ROM and both files of the PlayStation disc pair. On PlayStation,
record the boot method as part of the setup, since the BIN/CUE image lacks a
Sony licence sector. On N64, record the cartridge or loader, the save type
and whether the console has the Expansion Pak. Record the video mode, both
controller models and the save media for each console. [Console setup](../../docs/CONSOLE_RENDERER.md#start-a-game)

| Console run | Evidence to record |
| --- | --- |
| Steel and Cedar cold launch | The title and player chooser, a completed battle with an attack and counter, the camera returning to the active board, and independent music and effects adjustments. |
| Cold resume | The checkpoint, player mode and settings before turning off the console and after choosing Resume. |
| Two-controller interruptions | For deployment, menus, combat and aftermath, record which controller disconnects, whether the other seat retains control, and which input first takes effect after reconnecting. Include a held button and an off-center stick. |
| Dense-board fixture | The closed room, doorway reveal and each scrolling axis, with the scene and display mode for any measured holds. For the PlayStation scheduler comparison, use the same controller, video mode and route for both discs. Record the longest horizontal and vertical holds separately, including the transition between axes. [Three Courts timing kit](../../docs/COMPONENT_BACKLOG.md#three-courts-timing-with-packed-clip-flags) · [Steel and Cedar opening timing](../../docs/COMPONENT_BACKLOG.md#steel-and-cedar-timing-with-packed-clip-flags) |
| PlayStation short presses | In Three Courts, have Rowan enter the guardhouse and choose Wait. Scroll right from the doorway. During a redraw, tap a different direction, release it, then repeat the first direction. Repeat in each player mode, alternating seats in co-op. Record the press order and the resulting cursor movements. [Current emulator runs](../../docs/COMPONENT_BACKLOG.md#three-courts-timing-with-packed-clip-flags) |
| Nintendo 64 short presses | On the first co-op board in Market Ford, move the free cursors in different directions. With a timed adapter, pair one- and two-retrace presses, together and one retrace apart. Start at offsets of zero through three retraces after a settled board frame. Record which seat moved, by how many tiles, and when. The published ROM missed some one-retrace presses in ares. [Controller timing evidence](../../docs/COMPONENT_BACKLOG.md#controller-reconnection-verification) |
| Save capacity and recovery | With disposable test saves, record what happens at full capacity. Check card replacement and reinsertion during checkpoint and settings writes on PS1, and interrupted cartridge SRAM writes on N64. Record whether the last valid checkpoint loads or the player reports damage and refuses to replace the data. |
| PlayStation replacement sectors | With the disposable Market Ford card images, buy the tonic on the normal and remapped cards, then cold-resume. Keep a raw card dump after the remapped run and record the changed frames. [Spare-sector fixture](../../docs/COMPONENT_BACKLOG.md#ps1-card-spare-sectors) |

For reconnection, unplug each seat in turn on the two-player Steel and Cedar
board and move the other seat's cursor. Reconnect with Confirm held and the
stick off center. Release Confirm first, then center the stick. Check that
neither of those releases moves the cursor or selects a unit and that the
next deliberate press works. Have player two open and close pause. On the
first results screen, use player one's fresh Confirm to continue. Use the
two-battle Market Ford handoff fixture for the separate check on a board
with deployment. [Controller test evidence](../../docs/COMPONENT_BACKLOG.md#controller-reconnection-verification)

For save recovery, take a raw dump before the operation, immediately after the
operation or interruption, and again after the cold recovery attempt. Keep the
JSON comparison with the console's Continue or Save Data Damaged outcome.
Use 128 KiB raw card dumps on PS1 and 32 KiB raw SRAM dumps on N64. The report
records hashes and zero-based byte ranges and gives physical frame numbers for
PS1 card writes. Choose the reference from the same starting fixture and
operation. A mix of original and completed bytes shows which values reached
the medium. The cold run establishes whether the game can resume that image.
[Save comparison tool](../../scripts/compare-console-saves.py)

```bash
field_kit=/path/to/extracted-console-kit
python3 scripts/compare-console-saves.py ps1 \
    "$field_kit/PlayStation/Market-Ford/remapped-before-purchase.mcd" captured.mcd \
    --completed-reference "$field_kit/PlayStation/Market-Ford/remapped-after-purchase-reference.mcd" \
    --after-recovery recovered.mcd > card-comparison.json
```

For a Market Ford SRAM run, use `n64` with `before-purchase.ram` and
`after-purchase-reference.ram` from `Nintendo64/Market-Ford/`. For a full-medium
refusal or swap to a different PS1 card, compare that medium's own before and
after dumps. Include `--after-recovery` when you take a third dump.

For a dense-board video capture, record the scaler or capture adapter and the
video mode. Keep the raw clip with the per-phase hold report. The console
capture analyzer measures complete visible holds from a lossless recording
and reports holds at the start of each phase.
[Capture timing procedure](../../tools/renderer_comparison/README.md#console-capture-timing)

With a timed input adapter, replay 21 horizontal steps and then 18 vertical
steps in Three Courts. Test one- and two-retrace presses, with 14 retraces from
one press to the start of the next. Start at offsets of zero through three
retraces after a settled presentation. Record the first missed or repeated
step, if any, using zero-based board coordinates. The earlier co-op emulator
miss from `(15, 5)` to `(16, 5)` is one comparison point. Without an adapter,
capture the controller and display together and record the observed press
duration and resulting cursor movements. [Earlier emulator reproduction](../../docs/COMPONENT_BACKLOG.md#three-courts-timing-and-single-retrace-input)

For Android, record the ARM64 phone or tablet model, Android version, renderer
and APK digest. Carry a two-player save and settings through a same-signer
upgrade, then cold-resume it through the normal app. Record touch and
controller input, cutout layout and whether the LAN guest keeps its seat and
returns to the right phase after an app suspension. Use the rendered-startup
report for each device and keep the remaining observations with it. [Android startup checkpoint](../../docs/SETUP.md#android-development-build-for-06)

Record the outcome and any video or save capture for each row. Add skipped
rows to the candidate manifest's unverified scenarios. [Backlog acceptance gates](../../docs/COMPONENT_BACKLOG.md#release-builds-and-verification)
