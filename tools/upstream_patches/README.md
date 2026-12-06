# Console engine patches

Grandleon builds Nintendo 64 games with Pyrite and PlayStation games with
Mipsync. Each engine directory records the upstream repository and exact
revision in `upstream.env`. Its `series` file lists the patches in application
order.

The PlayStation build stages the Mipsync series in a disposable checkout
and records the resulting Git tree ID in the build manifest. This works
without a Git identity. The Nintendo 64 build applies the Pyrite series to
the engine source that the pinned CLI puts in the generated game project.
Game-specific code lives under `platform/`.

## Release 0.6 patch status

Pyrite64 [PR #358](https://github.com/HailToDodongo/pyrite64/pull/358) merged
after the pinned v0.10.0 release. The local patch preserves the measured
late-frame pacing improvement on that release. The release scene uses plain
resampling, so we retired the VI divot and default RDP patch from
[PR #360](https://github.com/HailToDodongo/pyrite64/pull/360) after the 4 MiB
[Bell Orchard and Twin Gate comparison](../../docs/COMPONENT_BACKLOG.md#pyrite64-filter-patch-trial).

The current Mipsync pin `1915d394` includes PRs
[#1](https://github.com/KasaBranca/Mipsync/pull/1) and
[#2](https://github.com/KasaBranca/Mipsync/pull/2), plus the texture
compression commit from [PR #3](https://github.com/KasaBranca/Mipsync/pull/3).
The published 0.6 builder used `58dfc4db` with patches `0001` through `0025`.
The current checkout uses `0002` through `0026`. Applying those 25 patches
to `1915d394` produces the same source tree as applying all 26 to `58dfc4db`.

Patches `0002` through `0010` merged in
[Mipsync PR #10](https://github.com/KasaBranca/Mipsync/pull/10) and patches
`0011` through `0016` merged in the stacked
[Mipsync PR #11](https://github.com/KasaBranca/Mipsync/pull/11). The rebase
preserves upstream's closed-form rotation and authored depth bias. The
merged revision was checked with `0017` through `0026`. Patch `0018` was
refreshed for the upstream ordering-table offset. That build had a longer
co-op room hold in PCSX-Redux and a longer co-op Twin Gate hold in
SwanStation. Qualification of the merged renderer remains open.
[Pin comparison](../../docs/COMPONENT_BACKLOG.md#mipsync-renderer-rebase)

Patch `0011` lets campaign exports reuse
disabled entity cache reservations that fit, reducing long redraws in the
[dense-board replay](../../docs/COMPONENT_BACKLOG.md#study-02-result).
Patch `0012` lets the exporter compile the visibility pass for speed on
larger baked-scroll stages. The exporter checks linked RAM and keeps the
smaller pass for stages close to the budget.
Patch `0013` adds a separate speed option for drawing cached flat meshes
and emitting fogged triangles. The exporter checks the combined link and
retries with the smaller drawing code if it exceeds available RAM.
Patch `0014` stores cached screen depth in the GTE's unsigned 16-bit
format and keeps camera-space clipping coordinates at full width.
Patch `0015` keeps cached screen position, depth and fog in a single
eight-byte vertex record. The Three Courts and Bell Orchard exports each
freed 2,048 linked RAM bytes. [Projection layout replay](../../docs/COMPONENT_BACKLOG.md#playstation-projection-layout-and-presentation-queue)

Patch `0016` adds packed GPU commands for cached faces, direct floor-depth
sorting and branchless seam expansion. The exporter tries it with fast
cached drawing and checks the linked RAM budget before retaining it.
[Packed face measurements](../../docs/COMPONENT_BACKLOG.md#packed-cached-playstation-faces)

Patch `0017` inlines Gouraud triangle emission in the fast cached drawing
pass. The packet writer can reuse the face's positions and colors in
registers. This patch is carried locally.
[Renderer measurements](../../docs/COMPONENT_BACKLOG.md#cached-triangle-inlining-and-early-packet-construction)

Patch `0018` reuses corner projections and shared fog calculations when
drawing cached quads. Patch `0019` computes the clean viewport and depth
bounds once per static mesh. Both patches are carried locally.
[Quad measurements](../../docs/COMPONENT_BACKLOG.md#cached-playstation-quad-drawing) ·
[Projection measurements](../../docs/COMPONENT_BACKLOG.md#precomputed-playstation-projection-bounds)

Patch `0020` stores each temporary visibility vertex stamp in one byte.
Large arenas clear the stamps before reusing a value. The normal Three
Courts export freed 1,024 bytes of linked RAM.
[Visibility stamp verification](../../docs/COMPONENT_BACKLOG.md#playstation-visibility-stamps-and-exported-topology)

Patch `0021` stores the software clipping flag in the visible triangle
index for standard cache sizes. Larger caches retain the separate flags
and full index range. This patch is carried locally. [Clipping flag measurements](../../docs/COMPONENT_BACKLOG.md#playstation-visible-triangle-clip-flags)

Patch `0022` extends the packed GPU command writer to cached flat triangles
with and without textures. The normal Three Courts export freed 2,048 bytes
of linked RAM. This patch is carried locally. [Flat triangle measurements](../../docs/COMPONENT_BACKLOG.md#packed-playstation-flat-triangle-commands)

Patch `0023` recovers full-width camera coordinates when winding or clipping
needs them. The normal Three Courts export freed 49,632 linked RAM bytes.
This patch is carried locally. [Camera-coordinate measurements](../../docs/COMPONENT_BACKLOG.md#playstation-camera-coordinate-storage)

Patch `0024` packs visible vertices into bitmasks, checks the cached
topology slot against the mesh, and reduces clipping and packet construction
work. Together with the Grandleon display update, it raised Three Courts
horizontal cadence by 10.14% solo and 12.66% with two players in PCSX-Redux.
This patch is carried locally. [Normal export verification](../../docs/COMPONENT_BACKLOG.md#playstation-renderer-verification-through-the-normal-export)

Patch `0025` reads scalar GTE projection values through CPU registers.
Patch `0026` clamps both texture coordinates together when writing a
packed GPU command. Both patches are carried locally.
[Scalar projection measurements](../../docs/COMPONENT_BACKLOG.md#playstation-twin-gate-deadline-costs) ·
[Texture coordinate measurements](../../docs/COMPONENT_BACKLOG.md#playstation-texture-coordinate-saturation)

## Verify the series

To check the PlayStation series against a local upstream checkout, run:

```sh
tools/upstream_patches/manage.sh verify mipsync
tools/upstream_patches/manage.sh check mipsync /path/to/Mipsync
```

Use `pyrite` for Nintendo 64. The check stages the series in a temporary
checkout and leaves the supplied checkout intact. To create topic commits
for upstream review, use `manage.sh apply` in a separate clean checkout
at the pin with your normal Git identity. See
[Setting up](../../docs/SETUP.md#console-builds) for the full build and test
commands.
