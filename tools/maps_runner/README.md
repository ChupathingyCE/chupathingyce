# The maps runner

A self-hosted GitHub Actions runner, labeled `maps`, on a Linux machine that keeps the stock Xbox maps. The merge queue uses it to start the campaign's first levels (`campaign-start` in `.github/workflows/build.yml`): a change that breaks loading a level or compiling its scripts fails in the queue, before it merges. The maps never leave the machine.

Code from the merge queue runs on this machine, so the runner is boxed in:

| What | How |
|---|---|
| Its own user, no rights | `chupathingy-maps`: a system user with no login shell, no groups (no sudo), its home in `/var/lib/chupathingy-maps`. The service runs with `NoNewPrivileges`, a read-only system (`ProtectSystem=strict`), no access to `/home` and a private `/tmp`. |
| Only the merge queue | The job runs only on `merge_group` events in this repository, never on a pull request or a fork's. The runner is an organization runner in a group of its own, open to this repository only (see "On GitHub"). |
| The maps read-only | A read-only bind mount of the maps folder at `/var/lib/chupathingy-maps/maps`. Nothing is copied, and the job uploads no artifact and saves no cache. |
| Only GitHub on the network | An nftables table (`chupathingy_maps`) lets the runner's user reach only loopback: a local proxy (tinyproxy, as its own user `chupathingy-maps-proxy`) and the game's own UDP sockets. No DNS, no other local service. The proxy allows only GitHub's hosts (`/etc/chupathingy-maps/allowed-hosts`). The game itself runs with its network settings off and no proxy, so it can't reach a game list, Delta or any server. |
| A clean folder every time | The runner's job hooks wipe its whole work folder before and after each job, and the job removes its own run folders at the end. |
| A time limit | The job has 30 minutes, and each level 3. |

## Setting it up

On the machine (Debian or Ubuntu, x86-64), as root, from a checkout of this repository:

```
sudo tools/maps_runner/setup.sh --maps /path/to/the/stock/xbox/maps
```

Add `--sdl-lib /usr/local/lib/x86_64-linux-gnu` (or wherever the 64-bit `libSDL3.so` is) when the machine's SDL 3 isn't where the linker looks. The build uses the machine's own clang, ninja and SDL 3 (the Linux build's tools: `port/linux/README.md`).

The script installs the packages, makes the two users, the mount, the firewall, the proxy and the runner as systemd units (`chupathingy-maps-*`), and then asks for a registration token. The token goes only to the runner's `config.sh`; nothing keeps it.

`sudo tools/maps_runner/setup.sh --check` prints what is set up and tests the box: GitHub through the proxy works, another host through the proxy doesn't, the network without the proxy doesn't, and the maps can't be written. `--remove` takes all of it away again (it asks for a removal token). The maps themselves are never touched.

## On GitHub

These need the organization's and the repository's admin rights:

1. Organization settings, Actions, Runner groups, New runner group: `maps`. Repository access: only `chupathingyce`. Allow public repositories (the repository is public). Under workflow access, choose selected workflows and give `ChupathingyCE/chupathingyce/.github/workflows/build.yml@refs/heads/gh-readonly-queue/main/*` (the merge queue's branches), so that no other workflow, and no pull request's copy of one, can use the group. To let the maps nightly use it too, add `ChupathingyCE/chupathingyce/.github/workflows/maps-tests.yml@refs/heads/main`.
2. Organization settings, Actions, Runners, New runner: copy the token from the config step and give it to `setup.sh` when it asks.
3. Repository settings, Actions, General: "Require approval for all external contributors" for workflows from forks.
4. Repository settings, Secrets and variables, Actions, Variables: `MAPS_RUNNER` = `true`. From then on the merge queue's `ci-ok` needs `campaign-start` to pass.

If the machine is down, set `MAPS_RUNNER` to `false`: the queue skips the job and goes on without it.

The proxy logs to the system log (`journalctl -u chupathingy-maps-proxy`). If GitHub moves something the runner needs to a new host, its refusal shows there; add the host to `allowed-hosts` and restart the proxy.
