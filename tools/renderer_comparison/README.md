# Renderer capture references

The archived 10 November 2026 comparison records the same real **Steel and Cedar** opening on
Godot, Nintendo 64 and PlayStation. [bell-orchard.json](bell-orchard.json)
identifies the one-player map, units, move and expected combat result.

Each player shows the complete 8×6 Bell Orchard board and its five units.
Rowan walks from (1, 2) to (4, 1), attacks the swordsman at (5, 1), deals six
damage, receives one damage from the counterattack and returns to the board.
Record ordinary production controls and preserve each player's actual timing.
The clips show the same exchange; they are not synchronized or sped up.

The [documentation media guide](../../docs/screenshots/README.md) links the three original GIFs and describes the current Bell Orchard and Gate Village captures. Keep build hashes and probe logs with local release evidence so each clip can be traced to its build.

`scene.json` and `compose-renderer-comparison.sh` are an older isolated
cinematic fixture with fixed timing. They do not represent the campaign or
supply the current README captures.

[android-performance-06.json](android-performance-06.json) records 30-second
phone/tablet LAN samples at each graphics setting. These use the two-player
opening with eight units; they are separate from the one-player comparison.

### Console capture timing

For a hardware timing run, record lossless progressive video with one sample
per console retrace. Keep the same video mode, capture path and crop for the
reference and trial. Include a stationary interval and a little movement on
both sides of each timed phase. Choose a crop that contains the scrolling
board and excludes unrelated animated graphics. Record the console and image
details with the capture. [Physical device checklist](../../release/0.6.0/README.md#physical-device-acceptance)

Run the analyzer with FFmpeg and ffprobe installed. Use the reported video
mode's retrace rate. Replace the example ranges with zero-based capture frame
numbers from your recording. The end frame is exclusive. `--steady` checks
that the same crop stays pixel-identical in the stationary interval.

```sh
python3 tools/renderer_comparison/console_capture_timing.py three-courts.mkv \
  --rate 60000/1001 --crop 40 32 560 408 --steady 30 90 \
  --window horizontal 140 760 --window transition 760 810 \
  --window vertical 810 1300 > three-courts-timing.json
```

Keep the source video and JSON together. The JSON identifies the video and
reports the longest complete hold and the hold distribution for each phase.
It also reports the entry hold from the last image change before the phase
to the first image change inside it. The entry hold is separate from the
phase's cadence and is `null` when the recording lacks either boundary.
The analyzer checks recorded timestamps for missing samples and measures
changes in the decoded pixels. Identical images within the crop form one hold,
including when the game submits the same image twice. Capture converters can
also duplicate an image while supplying evenly spaced timestamps. Use a known
one-sample-per-retrace capture path for original-console timing.
[FFmpeg frame hashes](https://ffmpeg.org/ffmpeg-formats.html#framehash)

### Godot desktop graphics measurements

Run the profiling script against an imported Godot app with the native
extension. Start each quality preset in a fresh process and use the same GPK
and window size. This example uses the [Three Courts fixture](../../games/steel_and_cedar/prototypes/castle_expansion.py).

```sh
godot --path "$APP" --script "$PWD/tools/renderer_comparison/godot_board_profile.gd" -- \
  --source="$THREE_COURTS_GPK" --campaign=three_courts --players=2 \
  --quality=low --sustained=45 --output="$PWD/low.json" --capture="$PWD/low.png"
```

The sustained workload steps through five fixed camera poses with ambient
motion enabled. It records the selected render scale and shadows, complete
frame-time percentiles, the worst interval, and five ground-pick results.
Compare the package hash, covered-cell count, renderer and board viewport in
each report. Collect process peak working set and device temperature separately
where available. Leaving out `--sustained` runs the shorter idle, scroll,
ambient and cinematic samples with the player's five-second timing window.
[windows-performance-06.json](windows-performance-06.json) records the
three runs per preset on the Windows guest's software renderer.

[mipsync-followups-06.json](mipsync-followups-06.json) records the texture-safety
and projection follow-ups, matched PS1 frame comparisons and unchanged campaign
memory limits. Deepwood meets the strict frame-pacing gate; the heavier castle
scroll still has missed frames.

[ps1-compiler-06.json](ps1-compiler-06.json) compares renderer compiler settings
on the richer castle. `-O2` and `-Os` preserve the captures but run slower;
the production renderer keeps `-O3`.

For a PS1 movement review with measured display timing, run
`PSN00BSDK_ROOT=/path/to/sdk python3 tools/renderer_comparison/playstation_native_motion.py record BUILD OUTPUT`
against the two-player Bell Orchard probe build. It preserves the original
combat/audio checks, observes native display changes and records their timing.
The output includes a silent MP4, a 15 FPS GIF preview and capture provenance.
Add `--last-update 1000` to include the later ability and return; the default
window ends at update 480.
Original frame-pacing failures remain recorded; a valid movie is not a passed
performance gate. `encode CAPTURE OUTPUT` validates an existing trace before
encoding it. Current PS1 cadence and remaining misses are recorded in
[ps1-display-deadlines-06.json](ps1-display-deadlines-06.json). The N64 decoder
and its original movement capture are documented in
[n64-native-movement-06.json](n64-native-movement-06.json).

### Godot Android graphics measurements

Use a development APK and an explicit ADB serial. Enable the local review
inbox, then cold-launch the installed app with the
[Android startup check](../../docs/SETUP.md#android-development-build-for-06).
Set the desired graphics preset and open the same dense board on each run.

```sh
app=org.grandleon.app.dev
adb -s "$SERIAL" shell run-as "$app" mkdir -p files
adb -s "$SERIAL" shell run-as "$app" touch files/enable-automation
```

Advance opening dialogue before sampling. Publish the request as a temporary
file and rename it into the inbox. Once it appears in `processed`, pan the
board. Repeat the same touch path and duration across presets.

```sh
review=files/device-review
sample="pan-$(date +%s)-$$"
printf '%s\n' '{"op":"measure","seconds":45}' |
  adb -s "$SERIAL" shell -T "run-as $app sh -c 'cat > $review/inbox/$sample.tmp && mv $review/inbox/$sample.tmp $review/inbox/$sample.json'"
# After the sample completes
adb -s "$SERIAL" shell -T run-as "$app" cat "$review/results/$sample.json" > "$sample.json"
```

Use successful reports with `performance.source` set to `frame_post_draw`.
Capture thermal readings with `dumpsys thermalservice` before and after each
run, and record peak RSS from `VmHWM` in the app process's `/proc/<pid>/status`
where available. Outside the timed window, capture the board at native
resolution and verify that a tap on the same visible unit selects it at
each preset. Remove `files/enable-automation` with `run-as` and restart the
app when the session is finished. [Android emulator trial](../../docs/COMPONENT_BACKLOG.md#study-04-frame-pacing-measurement-check)

### Target readability at game resolution

The [Greywater targeting study](../../docs/COMPONENT_BACKLOG.md#study-06-greywater-targeting-trial)
compares the same pre-strike selection under day and late-sun lighting.
Keep the attacker, target, forecast, camera and motion setting matched
between lighting variants. Record the original dimensions and SHA-256
digest with each frame.

Use `native-shot:forecast.png` in the ares controller sequence to save the
core's video output before the host-window scaling. `view-shot:forecast-window.png`
saves the displayed emulator viewport as a separate sample. Use a fresh
output directory and require a successful controller sequence. For Greywater,
the ares scanout is 640×240 and the window capture is 768×576. Preserve both
originals and halve the scanout width for the 320×240 review copy. Use the 320×240 PCSX-Redux
frame directly and record the actual Godot render dimensions.

For a player session, assign day or dusk first in balanced order. Show the
first image at the intended size for the same time and ask which unit is
targeted. Score the first answer and record response time and confidence.
Use different layouts for later trials so a remembered tile does not answer
the question. Test motion and impact timing with separate clips at their
original cadence.

[greywater-motion-06.json](greywater-motion-06.json) indexes the matched day
clips for Godot at two window sizes, PlayStation and Nintendo 64. The clips
start at the forecast and hold through the board return. Godot cue timestamps
use the host clock. PlayStation samples the emulated CPU clock at each VSync.
Nintendo 64 uses the displayed ares window and a 320×240 review copy, with
the original 640×480 video preserved alongside it. Use the recorded time
base within each player when comparing its two motion settings.

[cedar-deepwood-motion-06.json](cedar-deepwood-motion-06.json) repeats the
motion comparison in a seven-unit wooded scene. It includes the original
PS1 close-up with the health panel overlap and a matched replay with the
higher fallback-floor camera, plus Godot motion clips at 480×320 and
1280×720.

### Offline observer kit

With the capture directories from the three study indexes available
locally and `ffprobe` on PATH, build a new ZIP from the repository root.

```sh
python3 tools/renderer_comparison/build_readability_kit.py build/grandleon-readability-observer.zip
```

Extract the ZIP and run `sha256sum -c SHA256SUMS` in the extracted
folder. Open `index.html` directly in a browser. Run each session using
the bundled [facilitator protocol](READABILITY_STUDY.md). Capture the
downloaded result before starting the next session.

Before scoring, verify the downloads against the observer ZIP used to make
them. The checker uses `ffprobe` on marked clips to confirm that impact marks
fall within the video. The report gives the kit hash, A–D counts for each
observed setup and the original answers and timing. Keep the report with the
session downloads and score first answers using the facilitator protocol.

```sh
python3 tools/renderer_comparison/check_readability_sessions.py \
    build/grandleon-readability-observer.zip sessions/*.json > session-review.json
```
