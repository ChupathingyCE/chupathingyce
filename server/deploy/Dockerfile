# The ChupathingyCE Dedicated Server's container (server/docs/docker.md):
# the server, one static program (tools/server_build.py), on Alpine Linux,
# whose own files it needs none of but the certificates (its HTTPS to the
# game list) and a shell for whoever looks inside. The data folder (maps,
# playlists, saves) is mounted at /data.
#
# The same file builds every architecture: the context holds each
# architecture's server as bin/<Docker's name for it>/chupathingyce-server
# (bin/386, bin/amd64, bin/arm64), beside its LICENSE.txt and
# THIRD-PARTY-NOTICES.txt, and the platform built picks it. Nothing
# runs while it builds, so buildx makes all three on any machine:
#   docker buildx build --platform linux/386,linux/amd64,linux/arm64 .
# (the server repository's deploy/deploy.sh puts the one server it is
# given there, and builds for it)
FROM alpine:3.22
# (the release workflow, server-image.yml, gives the version and commit)
ARG VERSION=dev
ARG REVISION=
LABEL org.opencontainers.image.title="Chupathingy Dedicated Server" \
	org.opencontainers.image.description="The Chupathingy dedicated server for Halo: Combat Evolved. No game files: mount your maps at /data." \
	org.opencontainers.image.source="https://github.com/ChupathingyCE/chupathingyce" \
	org.opencontainers.image.url="https://github.com/ChupathingyCE/chupathingyce/blob/main/server/docs/docker.md" \
	org.opencontainers.image.licenses="GPL-3.0-or-later" \
	org.opencontainers.image.version="${VERSION}" \
	org.opencontainers.image.revision="${REVISION}"
# (BuildKit's, from the platform; Docker's legacy builder needs it given:
# --build-arg TARGETARCH=amd64, as the server repository's deploy.sh does)
ARG TARGETARCH

# (with its license and THIRD-PARTY-NOTICES.txt, which the server's zip
# carries and the builds put beside it: the whole folder)
COPY bin/${TARGETARCH}/ /opt/chupathingyce/
WORKDIR /data

# the data and saves in /data, the log in /data/logs (the data folder's
# logs/) and what the server can make again in /data/cache; the run's key in
# /tmp (it goes with the container); no settings file beside the program
# (the environment's); the control panel off until the operator sets
# HALO_DEDICATED_CONTROL (in a container, 127.0.0.1 is the container's own,
# or with the host's network, one port every server on the host would want)
ENV HALO_DATA_ROOT=/data \
	HALO_DEDICATED_CONTROL=off \
	HALO_SAVE_ROOT=/data/saves \
	HALO_CACHE_ROOT=/data/cache \
	XDG_RUNTIME_DIR=/tmp

# Not root: the server reads packets from anyone who joins. 1000 is the
# first user of most Linux systems, who usually owns the data folder; the
# services (halo-dedicated.service) say so too, and drop every capability
# and the means to gain privileges, and cap memory and processes.
USER 1000:1000

# (the server withdraws its listing and stops on SIGTERM)
STOPSIGNAL SIGTERM
ENTRYPOINT ["/opt/chupathingyce/chupathingyce-server"]
