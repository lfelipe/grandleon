# Contributing to Grandleon

Contributions are welcome: engine and tooling changes, editor work, sample
games, and corrections to the documentation.

For a menu translation, use the short [translation contribution
guide](TRANSLATING.md). You do not need a full development setup to open a
translation pull request.

## Licence terms

**Everything contributed to this repository is accepted under the
[MIT Licence](LICENSE), the same terms the rest of it carries.** By opening a
pull request you confirm that you wrote what you are submitting, or that you
have the right to release it under those terms, and that you are releasing it
under them.

That applies to a sample project exactly as it applies to code: it is covered by
the same licence, and it must be your own work. Nothing traced from, derived
from, or built against another game's content can be accepted here.

## Proposing a change

1. **Open an issue first for anything that changes observable behaviour.** A
   rule the engine enforces, a package or save format, a schema, a module
   boundary. These are agreements that outlive one implementation, and it is
   cheaper to agree on them before the code exists. Typo fixes, test additions
   and self-contained bug fixes need no issue.
2. **Work on a branch and open a pull request.** Describe what the change does
   and how you know it works. One change per pull request.
3. **Read the module's README before changing it.** Every module under
   `engine/`, `platform/`, `tools/` and `games/` carries one, and it
   states the contract that module holds and the reasoning behind it. A change
   that contradicts a README needs to change the README in the same commit.

[CODING.md](CODING.md) is the contributor's guide: prerequisites, the build, the
reproducible console toolchains, and the specification workflow.
[docs/SETUP.md](docs/SETUP.md) takes a bare machine to a green gate.

For an editor usability session, follow one author as they make [The Last Ferry](platform/godot/tests/CREATOR_WALKTHROUGH.md).

## Commit authorship

Use the responsible contributor’s normal Git name and email for author and
committer metadata. Preserve the original author when applying or rebasing
another contributor’s work.

Verify commit metadata before pushing to Grandleon or upstream.

## Changing the source schema

Changes to `schemas/source/v1/` share the schema bump for their release.
Register one direct upgrade from the previous released schema and keep
upgrade routes for development versions already written to disk.
The schemas set `additionalProperties: false`, so optional fields can also
require an upgrade.

The version lives in `tools/source_schema/migration.mjs`, derived from the
chain: a version exists because a step arrives at it. Add the step there, and
move the schema's `const`, the native compiler's `supported_source_schema`, and
both `games/*/source/project.json` with it; `tools/source_schema/test.mjs`
fails until they agree.

Omitted, empty, defaulted, legacy and unsupported values mean different things
and must stay distinguishable: a validator or an editor never inserts a default
into an imported project merely by opening it.

Every step carries `changed`, one sentence a non-technical author can read:
*"turn order moved onto the Stage"*, not a field name. The editor lists those
sentences and asks before touching anything, so a step without one cannot be
registered.

## The gate

Nothing runs automatically on a pull request. One command decides whether a
change is ready, and you run it:

```sh
scripts/local-ci.sh
```

It clones `HEAD` into a temporary directory and runs the whole gate there, so
untracked files and stale generated output cannot make a change look ready.

The console checks run too, whenever a container runtime answers. They build
cross toolchains and emulators from source the first time, so the first run is
slow and later ones are not. Where no runtime is installed they are skipped, and
the run says so by name at the end rather than looking like a full one.

To skip them on purpose, or to run only one:

```sh
scripts/local-ci.sh --no-consoles
scripts/local-ci.sh --n64
```

Run `scripts/local-ci.sh --godot` to add the clean source Godot lane. It
builds and stages the native extension from the same clone, opens the player,
creates and launches a standalone export, and exercises local co-op, battle
recovery and a renderer switch. It uses the pinned Godot runtime and needs a
rendering display or Xvfb. Setting `GRANDLEON_GODOT_BINARY` selects a local
copy and enables the lane by default. The gate reports when the lane is skipped.

Run them from the repository root. From a subdirectory, `build` resolves
somewhere else and every console check silently does nothing.

### Local QA scratch space

Run disposable QA with `scripts/local-qa.sh command [argument ...]`. Put
temporary builds, VM overlays and extracted downloads under
`$GRANDLEON_QA_SCRATCH`. Store release assets and evidence in their intended
output directory before the command exits. The wrapper removes its workspace
on success, failure or interruption.

Start disposable Docker containers with `--rm` and a unique
`--cidfile "$GRANDLEON_QA_SCRATCH/containers/<name>.cid"` per container. Wait
for the test jobs before exiting. The wrapper uses the recorded IDs to remove
any of those containers that are still running.

A change is not complete until the behaviour it claims is demonstrably true, not
merely until it compiles. Never weaken an assertion to make a run pass; if one
stops making sense, replace it with one that pins the new truth just as tightly.

## Art

The replacement mechanism works and is checked. What it is not yet is a
published contract: `tools/placeholder_art/check_provided.py` states every rule
a submission is held to and refuses by name, and those rules are what a
submission has to satisfy today rather than a promise about what they will be.

## Style

Match what is already there. Commit messages are plain imperative sentences
describing what the commit does. Documentation states what is true and why,
never what it used to be. The prose here is for someone who has never seen the
repository's history.
