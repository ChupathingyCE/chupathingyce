#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# netcode_rig.sh: one measured Halo 1 network game on this Linux machine, in
# a network namespace of its own, so nothing reaches any real network and no
# port of the machine's is taken:
#
#     unshare -rn tools/netcode_rig.sh
#
# A host (its player a scripted bot, BOTS server bots with it) and CLIENTS
# joining copies (scripted bots), the host on 127.0.0.2 and client N on
# 127.0.0.(10+N), as tools/h2_loopback_match.py runs them. tc netem delays
# every packet DELAY ms each way (the round trip is twice it) and drops LOSS
# percent; iptables counts what the host sends each client over a minute of
# the game. Each copy writes the netcode trace (HALO_NET_TRACE); read the run
# with tools/netcode_measure.py OUT. NETCODE.md, "Where the numbers come
# from", has what it measured.
#
# env: GAME (the build) MAPS (a maps folder, linked, never copied) OUT (the
# run's folder) MAP=bloodgulch VARIANT=slayer BOTS=12 CLIENTS=3 DELAY=40
# LOSS=1 SECONDS_=170 PERIOD= (every other player sent at that period alone:
# HALO_NET_TEST_PERIOD) OBJECT_PERIOD= (every moving object:
# HALO_NET_TEST_OBJECT_PERIOD) EXTRA= (more of the copies' environment)
set -u
export PATH=$PATH:/usr/sbin:/sbin
: "${GAME:?the build}" "${MAPS:?a maps folder}" "${OUT:?a folder for the run}"
MAP=${MAP:-bloodgulch}; VARIANT=${VARIANT:-slayer}; BOTS=${BOTS:-12}; CLIENTS=${CLIENTS:-3}
DELAY=${DELAY:-40}; LOSS=${LOSS:-1}; SECS=${SECONDS_:-170}; PERIOD=${PERIOD:-}; OBJECT_PERIOD=${OBJECT_PERIOD:-}
EXTRA=${EXTRA:-}
[ "$(ip -o link show | wc -l)" -le 1 ] || { echo "run it in a namespace of its own: unshare -rn $0" >&2; exit 1; }
# (a run's folder is replaced, and nothing else: one with no run in it is left alone)
if [ -e "$OUT" ] && [ -n "$(ls -A "$OUT")" ] && [ ! -f "$OUT/netem.txt" ]; then
	echo "$OUT has something other than a run in it" >&2; exit 1
fi
rm -rf "$OUT"; mkdir -p "$OUT"
ip link set lo up
broadcast=127.0.0.1,127.0.0.2
for i in $(seq 1 "$CLIENTS"); do
	ip addr add 127.0.0.$((10 + i))/8 dev lo 2>/dev/null
	broadcast=$broadcast,127.0.0.$((10 + i))
	iptables -A OUTPUT -s 127.0.0.2 -d 127.0.0.$((10 + i)) -m comment --comment client$i
done
tc qdisc add dev lo root netem delay "${DELAY}ms" 2ms loss "${LOSS}%"
tc qdisc show dev lo > "$OUT/netem.txt"
# copy NAME ADDRESS BROADCAST: a copy's folders, and its environment
copy() {
	local folder=$OUT/$1
	mkdir -p "$folder/home" "$folder/data" "$folder/saves"
	ln -s "$MAPS" "$folder/data/maps"
	echo "PATH=$PATH HOME=$folder/home HALO_DATA_ROOT=$folder/data HALO_SAVE_ROOT=$folder/saves" \
		"HALO_CONFIG_PATH=$folder/saves/config.toml HALO_UPDATE_AUTO=false HALO_DISCORD_APPLICATION=" \
		"HALO_CRASH_REPORTS=no HALO_NET_ONLINE=false HALO_NET_LIST_GAMES=false HALO_NET_REPORT_GAMES=false" \
		"HALO_NET_BROWSER= HALO_NET_JOIN_FROM_CLIPBOARD=false HALO_NET_ALLOW_UPNP=false HALO_NET_MAPS_URL=" \
		"HALO_NET_ADDRESS=$2 HALO_NET_BROADCAST=$3 HALO_DEDICATED_PUBLIC=false SDL_VIDEO_DRIVER=dummy" \
		"SDL_AUDIO_DRIVER=dummy HALO_NO_AUDIO=1 HALO_NET_TRACE=$folder/trace.txt HALO_EXIT_AFTER=$SECS" \
		${PERIOD:+HALO_NET_TEST_PERIOD=$PERIOD} ${OBJECT_PERIOD:+HALO_NET_TEST_OBJECT_PERIOD=$OBJECT_PERIOD} $EXTRA
}
# (word splitting of copy's output is meant: one variable a word)
# shellcheck disable=SC2046
env -i $(copy host 127.0.0.2 "$broadcast") HALO_NETWORK_TEST=host:"$MAP":"$VARIANT" HALO_NETWORK_TEST_START=35 \
	HALO_MPBOTS_COUNT="$BOTS" HALO_TEST_INPUT=bot:7 "$GAME" > "$OUT/host/out.log" 2>&1 &
pids=$!
for _ in $(seq 1 60); do grep -aq "network test: hosting" "$OUT/host/out.log" 2>/dev/null && break; sleep 1; done
for i in $(seq 1 "$CLIENTS"); do
	# shellcheck disable=SC2046
	env -i $(copy client$i 127.0.0.$((10 + i)) 127.0.0.2) HALO_NETWORK_TEST=join HALO_NETWORK_TEST_ADDRESS=127.0.0.2 \
		HALO_NETWORK_TEST_NAME=Bot$i HALO_TEST_INPUT=bot:$((20 + i)) "$GAME" > "$OUT/client$i/out.log" 2>&1 &
	pids="$pids $!"
	sleep 5
done
# (a minute counted, once every copy is in the game)
sleep 40
iptables -Z OUTPUT; date +%s > "$OUT/count-start.txt"
sleep 60
iptables -L OUTPUT -v -n -x > "$OUT/bytes.txt"; date +%s > "$OUT/count-end.txt"
sleep $((SECS > 100 ? SECS - 100 : 0))
# (the copies stopped by their own ids)
# shellcheck disable=SC2086
kill $pids 2>/dev/null; sleep 5
# shellcheck disable=SC2086
kill -9 $pids 2>/dev/null
wait
