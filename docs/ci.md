# How CI works

The Build workflow (`.github/workflows/build.yml`) checks every change in tiers. The `plan` job picks the tier, and `ci-ok` is green when every job that tier needs passed.

| Tier | When | Jobs |
|---|---|---|
| A | every push to a pull request | `linux`, `linux-tests`, `server` (x64), whatever files it changes |
| C | every push to a release branch | every job: also `linux64`, `windows`, `windows64`, `macos`, `android64`, `freebsd64`, the x86 and arm64 servers, `server-windows`, `server-container` |
| D | runs started by hand: `main`'s full build, and the release workflows (nightly, test builds, releases) | every job; the release workflows' runs add debug builds and symbols |

`main` requires `ci-ok`, from the pull request's run. There is no merge queue: a reviewed pull request with a green `ci-ok` is merged directly. Pushes to `main` don't build.

`main` gets one full build at a time instead. Every three hours, `.github/workflows/main-build.yml` (Main build) checks whether `main` has moved since its last full build, and if so starts Build on `main` (tier D, no debug builds). A newer full build cancels an older one still running, so `main` is built once for however many merges landed. A nightly, test build or release run of `main`'s head counts as its full build. To build `main` now, start Main build from the Actions tab (or `gh workflow run main-build.yml -f force=true`). If `main`'s full build fails, the fix goes in as a new pull request.

To build every platform for a pull request before merging it (a change to the build itself, say), start Build by hand on its branch: `gh workflow run build.yml --ref <branch>`.

## Which tests run

Only tests that have caught a real break run in CI, and the server start checks in the server jobs. `linux-tests` runs the same short list on every run, against the `linux` job's build:

- `tools/test_console_gates.py`: the console builds calling only what they have;
- `tools/test_linux_port.py`: the network version guard and the platform layer's build checks;
- `tools/test_server_control.py`: the dedicated server's control API;
- `tools/test_delta_docs.py`: the Delta docs against the code;
- `tools/test_host_fuzz.py`: the host's fuzz targets, replaying their saved inputs only.

A new test goes in only when it guards against a break that has really happened and could happen again.

A nightly, test build or release is published only from a tier D run of that exact commit where every platform built and passed.

## Runs and caches

- A newer push to a pull request or a release branch cancels that branch's run still going, and a newer full build of `main` cancels the older one. Runs started with a commit or a version (nightlies, test builds, releases) are never canceled.
- Tags don't build: releases and nightlies are built before they're tagged.
- Compile caches (ccache) and downloads are saved only by `main`'s full build. Pull requests only restore them, so every run starts from `main`'s newest. After each full build of `main`, the `cache-prune` job deletes `main`'s older cache generations (never the newest) and anything pull requests left behind, which keeps the repository under GitHub's 10 GB cache limit.
- The Linux jobs' Ubuntu packages (clang 22 from apt.llvm.org, the cross compilers, the test tools) are cached the same way, per runner image. With `main`'s cache a job installs them without downloading anything. Without it, apt downloads first, each try with a time limit, and a try that fails starts the next from another Ubuntu mirror. apt.llvm.org's key is checked against the one pinned in the workflow.
- When GitHub gives a job no runner (macOS's Apple silicon runners run short at busy hours, and such a job is canceled after 15 to 20 minutes in the queue), `.github/workflows/rerun-unacquired.yml` runs that Build's failed jobs again, once. Pull requests never wait on those runners: their runs have only the Linux jobs.
- Artifacts are kept for three days. A pull request's builds can be downloaded from its run to test.

## Nightly

`fuzz.yml` (Fuzz) runs every night on GitHub's Linux runner, and can be started by hand from the Actions tab. It fuzzes the host's parsers, the Steam readers and the map loader; a crash it finds fails there, on `main`, never on someone else's pull request.
