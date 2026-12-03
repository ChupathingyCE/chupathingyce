# How CI works

| Workflow | When | What |
|---|---|---|
| PR (`pr.yml`) | every push to a pull request | the 32-bit Linux build and the tests against it, and the 64-bit Linux server with its start checks. `ci-ok` sums them up |
| Main build (`main-build.yml`) | every three hours, and by hand | starts Build on `main` when `main` has moved since its last full build |
| Build (`build.yml`) | `main`'s full build; the nightly, test builds and releases (started by the release workflows); pushes to release branches; any branch by hand | every platform: Linux 32- and 64-bit, Windows 32- and 64-bit, macOS, Android, FreeBSD, the servers (Linux x86, x64 and arm64, their container, Windows x64) |
| No runner (`rerun-unacquired.yml`) | when a Build run fails | runs its jobs again, once, when GitHub gave one no runner (macOS at busy hours), so nightlies, test builds, releases and `main`'s full build don't need a rerun by hand |
| Fuzz (`fuzz.yml`) | every night, and by hand | fuzzes the host's parsers, the Steam readers and the map loader |
| Server image (`server-image.yml`) | each release | pushes the server's container image |
| board status (`board-status.yml`) | issue and pull request events | keeps the Roadmap board's Status in step, and labels a pull request's areas (`.github/labeler.yml`) when it is opened or reopened (not on later pushes) |

## Pull requests

`main` requires `ci-ok`. A pull request's run uses GitHub's Linux runners only, so it never waits on a macOS, Windows or console runner, and `ci-ok` always reports (a failed or canceled job fails it). There is no merge queue: a reviewed pull request with a green `ci-ok` is merged directly. A newer push cancels the run still going.

A pull request isn't built for the other platforms. To build every platform for one before merging (a change to the build itself, say), start Build by hand on its branch: `gh workflow run build.yml --ref <branch>`.

GitHub doesn't run a pull request's checks while it has merge conflicts: merge `main` into it first.

## main

Pushes to `main` don't build. Every three hours, Main build checks whether `main` has moved since its last full build (a nightly, test build or release run that built `main`'s head counts; one of an older commit doesn't) and, if so, starts Build on `main`, release builds only. A newer full build cancels an older one still running, so `main` is built once for however many merges landed. To build `main` now: Actions, Main build, with force (or `gh workflow run main-build.yml -f force=true`). If `main`'s full build fails, the fix goes in as a new pull request. If it failed only because GitHub gave a job no runner (macOS's runners run short at busy hours), No runner runs those jobs again once.

A nightly, test build or release is built by its own Build run of that exact commit, with debug builds and symbols, and published only when every platform built and passed (ChupathingyCE/command checks each job).

## Which tests run

Only tests that have caught a real break run in CI, and the server start checks in the server jobs. The tests (`.github/actions/linux-tests`) run against the 32-bit Linux build, on every pull request and in every Build:

- `tools/test_console_gates.py`: the console builds calling only what they have;
- `tools/test_linux_port.py`: the network version guard and the platform layer's build checks;
- `tools/test_server_control.py`: the dedicated server's control API;
- `tools/test_delta_docs.py`: the Delta docs against the code;
- `tools/test_host_fuzz.py`: the host's fuzz targets, replaying their saved inputs only.
- `tools/test_port_config.py`: the settings' table and `config.toml` handling, for every kind of build (it stopped compiling once without anyone seeing).

A new test goes in only when it guards against a break that has really happened and could happen again. Fuzz looks for new crashes every night, on `main`, never on someone else's pull request.

## Shared steps and caches

- The steps the jobs share are composite actions in `.github/actions/`: the Linux toolchain (`apt`), the caches, the Windows toolchain, the server's start checks, the tests and the artifact uploads. Build takes them from its own commit, so a run that builds an older commit (a release branch's) still has them.
- Compile caches (ccache) and downloads are saved only by `main`'s full build. Pull requests and other runs only restore them, so every run starts from `main`'s newest. After each full build of `main`, the `cache-prune` job deletes `main`'s older cache generations (never the newest) and anything pull requests left behind, which keeps the repository under GitHub's 10 GB cache limit. A nightly's, test build's or release's run restores no cache and saves none.
- The Linux jobs' Ubuntu packages (clang 22 from apt.llvm.org, the cross compilers, the test tools) are cached the same way, per runner image. With `main`'s cache a job installs them without downloading anything. Without it, apt downloads first, each try with a time limit, and a try that fails starts the next from another Ubuntu mirror. apt.llvm.org's key is checked against the one pinned in `.github/actions/apt/install.sh`.
- Artifacts are kept for three days. A pull request's 32-bit Linux build and 64-bit Linux server can be downloaded from its run to test.
- Tags don't build: releases and nightlies are built before they're tagged.
