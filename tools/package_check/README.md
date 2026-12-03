# Package check

`grandleon_package_check` verifies a compiled `.gpk` container. Add
`--campaign` to check all playable campaign content or `--campaign=<key>`
to check the campaign selected for launch.

```sh
cmake --build build --target grandleon_package_check
./build/grandleon_package_check build/grandleon-demo.gpk
./build/grandleon_package_check --campaign build/grandleon-demo.gpk
./build/grandleon_package_check --campaign=demo_campaign build/grandleon-demo.gpk
```

```text
valid package: sections=11 revision=1024
```

| Exit code | Meaning |
|---|---|
| `0` | the requested checks passed |
| `64` | invalid arguments |
| `65` | a package or content check failed and printed a reason |
| `66` | the file cannot be opened |

## Container check

The default invocation checks the `GLPK` magic, the container version, header and
total sizes, the engine-version compatibility range, target-profile
compatibility, required feature bits, required and unsupported sections, section
schema versions, the directory, duplicate sections, section bounds, the envelope
and per-section checksums, record validity, and duplicate record identifiers.

The default uses the current core engine version, the desktop profile, no optional
feature bits, and the package loader's standard section and record limits.

## Campaign check

`--campaign` also decodes presentation records and validates every campaign
graph and battle, including optional branches. It builds each battle for the
player counts that campaign offers and checks dialogue referenced by the flow
and battle moments. A failure reports the campaign and, where applicable, the
node, record, player count, and reason. A successful run reports campaign,
battle, and player-configuration counts.

This mode recognizes map conversations, hidden items, and entry areas. It
checks authored content before play. Platform export budgets, downloadable
asset compatibility, and state-dependent playthroughs have their own checks.
The selected-campaign form also reports the compiled campaign and entry-node
IDs alongside the authored player mode.

## Where it fits

`grandleon_content_compile`, `grandleon_package_check`, and `grandleon_play`
install together with the SDK.
