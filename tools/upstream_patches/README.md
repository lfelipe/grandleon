# Console engine patches

Grandleon builds Nintendo 64 games with Pyrite and PlayStation games with Mipsync. Each engine directory records the upstream repository and exact pinned revision in `upstream.env`, and its `series` file lists the local patches in application order.

The PlayStation build stages the Mipsync series in a disposable checkout and records the resulting Git tree ID in the build manifest. The Nintendo 64 build applies the Pyrite series to the engine source placed in the generated project. Game-specific code lives under `platform/`.

## Carried patch series

- **Pyrite (Nintendo 64)**: Carries the late-frame pacing improvement from Pyrite64 [PR #358](https://github.com/HailToDodongo/pyrite64/pull/358) on top of the pinned `v0.10.0` release.
- **Mipsync (PlayStation)**: Pinned to `1915d394` (which includes upstream PRs [#1](https://github.com/KasaBranca/Mipsync/pull/1), [#2](https://github.com/KasaBranca/Mipsync/pull/2), and texture compression from [#3](https://github.com/KasaBranca/Mipsync/pull/3)), carrying patches `0002`–`0026` (with `0002`–`0016` merged upstream in PRs [#10](https://github.com/KasaBranca/Mipsync/pull/10) and [#11](https://github.com/KasaBranca/Mipsync/pull/11)). The series reduces linked RAM usage and improves frame pacing on large boards via cache reservation reuse, compact 8-byte vertex records, packed GPU flat/Gouraud commands, visibility bitmasks, and scalar GTE projection reads.

## Verify the series

To check the PlayStation series against a local upstream checkout, run:

```sh
tools/upstream_patches/manage.sh verify mipsync
tools/upstream_patches/manage.sh check mipsync /path/to/Mipsync
```

Use `pyrite` for Nintendo 64. The check stages the series in a temporary checkout and leaves your local checkout intact. To create topic commits for upstream submission, use `manage.sh apply` in a separate clean checkout at the pin. See [Setting up](../../CODING.md) for the full build and test steps.
