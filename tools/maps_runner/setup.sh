#!/bin/bash
# SPDX-FileCopyrightText: 2026 Milenko x Horrible Dev
# SPDX-License-Identifier: GPL-3.0-or-later
#
# tools/maps_runner/setup.sh --maps <folder> [options]
#
# Sets up the self-hosted `maps` runner on a Debian or Ubuntu machine, as
# root, for the merge queue's campaign start (build.yml, campaign-start):
# a user of its own with no rights, the stock maps read-only, a firewall
# that lets it reach nothing but GitHub (through a local proxy that allows
# only GitHub's hosts), its work folder wiped before and after every job.
# See README.md beside this file for what each part is for and what to set
# on GitHub. Nothing here holds a secret: the runner's registration token
# is asked for when it runs and given only to the runner's config.sh.
#
#   --maps DIR       the stock Xbox maps (NTSC), read-only to the runner
#   --sdl-lib DIR    the folder of the machine's 64-bit libSDL3.so, when it
#                    is not where the linker looks (/usr/local/lib/x86_64-linux-gnu, say)
#   --group NAME     the runner group on GitHub (default: maps)
#   --name NAME      the runner's name (default: <this machine>-maps)
#   --check          only print what is set up and what is not
#   --remove         stop and remove all of it (asks for a removal token)
set -euo pipefail

# (an organization runner: only an organization's runner group can be held to
# one repository and one workflow; README.md)
ORGANIZATION=https://github.com/ChupathingyCE
# (the runner release, and its SHA-256 from the release's notes)
RUNNER_VERSION=2.338.2
RUNNER_SHA256=baebf204307bac6193480852732f0aba2ae97b6c5597c244f4d5558390147c40
RUNNER_USER=chupathingy-maps
PROXY_USER=chupathingy-maps-proxy
PROXY_PORT=3129
HOME_DIR=/var/lib/chupathingy-maps
RUNNER_DIR=$HOME_DIR/runner
MAPS_MOUNT=$HOME_DIR/maps
ETC=/etc/chupathingy-maps
UNIT_PREFIX=chupathingy-maps

maps="" sdl_lib="" group=maps name="$(hostname -s)-maps" mode=install
while [ $# -gt 0 ]; do
	case "$1" in
		--maps) maps=$2; shift 2 ;;
		--sdl-lib) sdl_lib=$2; shift 2 ;;
		--group) group=$2; shift 2 ;;
		--name) name=$2; shift 2 ;;
		--check) mode=check; shift ;;
		--remove) mode=remove; shift ;;
		*) echo "unknown option $1 (see the top of $0)" >&2; exit 2 ;;
	esac
done

say() { printf '== %s\n' "$*"; }
[ "$(id -u)" = 0 ] || { echo "run as root (sudo $0 ...)" >&2; exit 1; }

check() {
	local ok=0
	for what in "user $RUNNER_USER:id -u $RUNNER_USER" "user $PROXY_USER:id -u $PROXY_USER" \
		"maps read-only:findmnt -no OPTIONS $MAPS_MOUNT | grep -qw ro" \
		"firewall:nft list table inet chupathingy_maps" \
		"proxy:systemctl is-active --quiet $UNIT_PREFIX-proxy.service" \
		"runner:systemctl is-active --quiet $UNIT_PREFIX-runner.service"; do
		if sh -c "${what#*:}" > /dev/null 2>&1; then echo "ok      ${what%%:*}"; else echo "missing ${what%%:*}"; ok=1; fi
	done
	# (the runner's user reaches GitHub through the proxy, and nothing else)
	if id -u "$RUNNER_USER" > /dev/null 2>&1; then
		if runuser -u "$RUNNER_USER" -- env https_proxy="http://127.0.0.1:$PROXY_PORT" \
			curl -fsS -o /dev/null --max-time 15 https://api.github.com/zen; then
			echo "ok      GitHub through the proxy"
		else echo "missing GitHub through the proxy"; ok=1; fi
		if runuser -u "$RUNNER_USER" -- env https_proxy="http://127.0.0.1:$PROXY_PORT" \
			curl -fsS -o /dev/null --max-time 10 https://example.com 2> /dev/null; then
			echo "OPEN    another host through the proxy"; ok=1
		else echo "ok      other hosts refused by the proxy"; fi
		if runuser -u "$RUNNER_USER" -- curl -fsS -o /dev/null --max-time 10 https://api.github.com/zen 2> /dev/null; then
			echo "OPEN    the network without the proxy"; ok=1
		else echo "ok      no network without the proxy"; fi
		if runuser -u "$RUNNER_USER" -- sh -c "touch $MAPS_MOUNT/.write-test" 2> /dev/null; then
			rm -f "$MAPS_MOUNT/.write-test"; echo "OPEN    the maps are writable"; ok=1
		else echo "ok      the maps are read-only"; fi
	fi
	return $ok
}

if [ "$mode" = check ]; then check; exit $?; fi

if [ "$mode" = remove ]; then
	if [ -x "$RUNNER_DIR/config.sh" ]; then
		systemctl disable --now "$UNIT_PREFIX-runner.service" 2> /dev/null || true
		read -r -s -p "A removal token (the organization's Settings, Actions, Runners, the runner, Remove): " token; echo
		runuser -u "$RUNNER_USER" -- "$RUNNER_DIR/config.sh" remove --token "$token" || true
	fi
	for unit in runner proxy firewall; do systemctl disable --now "$UNIT_PREFIX-$unit.service" 2> /dev/null || true; done
	systemctl disable --now "$(systemd-escape -p --suffix=mount "$MAPS_MOUNT")" 2> /dev/null || true
	rm -f /etc/systemd/system/$UNIT_PREFIX-*.service "/etc/systemd/system/$(systemd-escape -p --suffix=mount "$MAPS_MOUNT")"
	systemctl daemon-reload
	nft delete table inet chupathingy_maps 2> /dev/null || true
	userdel -r "$RUNNER_USER" 2> /dev/null || true
	userdel "$PROXY_USER" 2> /dev/null || true
	rm -rf "$ETC" "$HOME_DIR"
	say "removed (the maps themselves were never touched)"
	exit 0
fi

[ -n "$maps" ] || { echo "--maps <folder of the stock Xbox maps> is needed" >&2; exit 2; }
maps=$(readlink -f "$maps")
[ -f "$maps/a10.map" ] && [ -f "$maps/ui.map" ] || { echo "$maps has no a10.map or ui.map" >&2; exit 1; }

say "packages"
DEBIAN_FRONTEND=noninteractive apt-get install -y -q --no-install-recommends \
	tinyproxy nftables curl ca-certificates git python3 ninja-build clang lld ccache cmake pkg-config > /dev/null
# (Debian starts its own tinyproxy, open to every local user: only ours runs)
systemctl disable --now tinyproxy.service 2> /dev/null || true

say "users: $RUNNER_USER (the runner, no rights) and $PROXY_USER (the proxy)"
id -u "$RUNNER_USER" > /dev/null 2>&1 || useradd --system --home-dir "$HOME_DIR" --create-home --shell /usr/sbin/nologin "$RUNNER_USER"
id -u "$PROXY_USER" > /dev/null 2>&1 || useradd --system --no-create-home --home-dir /nonexistent --shell /usr/sbin/nologin "$PROXY_USER"
chmod 0750 "$HOME_DIR"
# (no groups but its own: no sudo, docker, video or anything else)
usermod -G "" "$RUNNER_USER"

say "the maps, read-only at $MAPS_MOUNT (a bind mount; nothing is copied)"
mkdir -p "$MAPS_MOUNT"
mount_unit=$(systemd-escape -p --suffix=mount "$MAPS_MOUNT")
cat > "/etc/systemd/system/$mount_unit" <<EOF
[Unit]
Description=The stock maps, read-only, for the maps runner

[Mount]
What=$maps
Where=$MAPS_MOUNT
Type=none
Options=bind,ro,nosuid,nodev,noexec

[Install]
WantedBy=multi-user.target
EOF

say "the proxy: GitHub's hosts only, port $PROXY_PORT on 127.0.0.1"
mkdir -p "$ETC"
cat > "$ETC/allowed-hosts" <<'EOF'
^github\.com$
^api\.github\.com$
^codeload\.github\.com$
\.actions\.githubusercontent\.com$
^objects\.githubusercontent\.com$
^objects-origin\.githubusercontent\.com$
^release-assets\.githubusercontent\.com$
^github-releases\.githubusercontent\.com$
^productionresultssa[0-9]+\.blob\.core\.windows\.net$
EOF
cat > "$ETC/tinyproxy.conf" <<EOF
Port $PROXY_PORT
Listen 127.0.0.1
Allow 127.0.0.1
Timeout 600
MaxClients 50
Syslog On
LogLevel Notice
ConnectPort 443
Filter "$ETC/allowed-hosts"
FilterType ere
FilterURLs Off
FilterCaseSensitive Off
FilterDefaultDeny Yes
DisableViaHeader Yes
EOF
cat > "/etc/systemd/system/$UNIT_PREFIX-proxy.service" <<EOF
[Unit]
Description=The maps runner's proxy (GitHub's hosts only)
After=network-online.target $UNIT_PREFIX-firewall.service
Requires=$UNIT_PREFIX-firewall.service

[Service]
User=$PROXY_USER
ExecStart=/usr/bin/tinyproxy -d -c $ETC/tinyproxy.conf
Restart=on-failure
NoNewPrivileges=yes
ProtectSystem=strict
ProtectHome=yes
PrivateTmp=yes

[Install]
WantedBy=multi-user.target
EOF

say "the firewall: $RUNNER_USER reaches only the proxy and loopback UDP; $PROXY_USER only HTTPS and DNS"
cat > "$ETC/firewall.nft" <<EOF
table inet chupathingy_maps
delete table inet chupathingy_maps
table inet chupathingy_maps {
	chain output {
		type filter hook output priority 0; policy accept;
		# (the runner and every program a job starts: the proxy, and the
		# game's own sockets on loopback; no DNS, no other local service)
		meta skuid "$RUNNER_USER" oifname "lo" tcp dport $PROXY_PORT accept
		meta skuid "$RUNNER_USER" oifname "lo" udp dport != 53 accept
		meta skuid "$RUNNER_USER" counter reject
		# (the proxy: HTTPS out, DNS, and its answers on loopback)
		meta skuid "$PROXY_USER" oifname "lo" accept
		meta skuid "$PROXY_USER" udp dport 53 accept
		meta skuid "$PROXY_USER" tcp dport { 53, 443 } accept
		meta skuid "$PROXY_USER" counter reject
	}
}
EOF
cat > "/etc/systemd/system/$UNIT_PREFIX-firewall.service" <<EOF
[Unit]
Description=The maps runner's firewall (nftables table chupathingy_maps)
Before=network-pre.target
Wants=network-pre.target

[Service]
Type=oneshot
RemainAfterExit=yes
ExecStart=/usr/sbin/nft -f $ETC/firewall.nft
ExecStop=/usr/sbin/nft delete table inet chupathingy_maps

[Install]
WantedBy=multi-user.target
EOF

say "the runner $RUNNER_VERSION in $RUNNER_DIR"
mkdir -p "$RUNNER_DIR" "$HOME_DIR/ccache"
if [ ! -x "$RUNNER_DIR/config.sh" ]; then
	archive=$(mktemp)
	curl -fsSL -o "$archive" \
		"https://github.com/actions/runner/releases/download/v$RUNNER_VERSION/actions-runner-linux-x64-$RUNNER_VERSION.tar.gz"
	echo "$RUNNER_SHA256  $archive" | sha256sum -c - > /dev/null
	tar -xzf "$archive" -C "$RUNNER_DIR"
	rm -f "$archive"
	"$RUNNER_DIR/bin/installdependencies.sh" > /dev/null
fi
# (the work folder wiped before and after every job: the hooks below)
cat > "$ETC/wipe-work.sh" <<EOF
#!/bin/sh
# (the runner's work folder, all of it: checkouts, builds, the game's runs)
find "$RUNNER_DIR/_work" -mindepth 1 -maxdepth 1 -exec rm -rf {} + 2> /dev/null || true
exit 0
EOF
chmod 0755 "$ETC/wipe-work.sh"
{
	echo "HALO_MAPS=$MAPS_MOUNT"
	echo "CCACHE_DIR=$HOME_DIR/ccache"
	echo "CCACHE_MAXSIZE=5G"
	[ -n "$sdl_lib" ] && echo "LIBRARY_PATH=$sdl_lib"
	echo "https_proxy=http://127.0.0.1:$PROXY_PORT"
	echo "http_proxy=http://127.0.0.1:$PROXY_PORT"
	echo "no_proxy=localhost,127.0.0.1"
	echo "ACTIONS_RUNNER_HOOK_JOB_STARTED=$ETC/wipe-work.sh"
	echo "ACTIONS_RUNNER_HOOK_JOB_COMPLETED=$ETC/wipe-work.sh"
} > "$RUNNER_DIR/.env"
chown -R "$RUNNER_USER:$RUNNER_USER" "$HOME_DIR"
chown root:root "$MAPS_MOUNT"

cat > "/etc/systemd/system/$UNIT_PREFIX-runner.service" <<EOF
[Unit]
Description=The maps runner (GitHub Actions, label maps)
After=network-online.target $UNIT_PREFIX-proxy.service $UNIT_PREFIX-firewall.service $mount_unit
Requires=$UNIT_PREFIX-proxy.service $UNIT_PREFIX-firewall.service $mount_unit

[Service]
User=$RUNNER_USER
WorkingDirectory=$RUNNER_DIR
ExecStart=$RUNNER_DIR/runsvc.sh
Restart=always
KillMode=process
KillSignal=SIGTERM
TimeoutStopSec=5min
NoNewPrivileges=yes
ProtectSystem=strict
ProtectHome=yes
ReadWritePaths=$HOME_DIR
PrivateTmp=yes
RestrictSUIDSGID=yes
ProtectKernelTunables=yes
ProtectKernelModules=yes
ProtectControlGroups=yes

[Install]
WantedBy=multi-user.target
EOF
cp "$RUNNER_DIR/bin/runsvc.sh" "$RUNNER_DIR/runsvc.sh" 2> /dev/null || true
chown "$RUNNER_USER:$RUNNER_USER" "$RUNNER_DIR/runsvc.sh" 2> /dev/null || true

systemctl daemon-reload
systemctl enable --now "$UNIT_PREFIX-firewall.service" "$mount_unit" "$UNIT_PREFIX-proxy.service"

if [ ! -f "$RUNNER_DIR/.runner" ]; then
	say "registering: label maps, group $group, name $name"
	echo "A registration token: the organization's Settings, Actions, Runners, New runner, New self-hosted runner (Linux x64), the --token in its config step."
	read -r -s -p "Token: " token; echo
	runuser -u "$RUNNER_USER" -- env https_proxy="http://127.0.0.1:$PROXY_PORT" "$RUNNER_DIR/config.sh" \
		--unattended --url "$ORGANIZATION" --token "$token" --name "$name" --runnergroup "$group" \
		--labels maps --no-default-labels --work _work --replace
	unset token
fi
systemctl enable --now "$UNIT_PREFIX-runner.service"

say "check"
check
