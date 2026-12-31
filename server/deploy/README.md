# The server's container

`Dockerfile` is the dedicated server's image, `ghcr.io/chupathingyce/server`,
which the game's CI builds (`build.yml`'s server-container job) and the
release pushes (`server-image.yml`). `docker-compose.yml` is the one hosts
start from ([docker.md](../docs/docker.md)).

The deploy scripts, the systemd units and the settings of our own servers
are in the server repository's
[`deploy/`](https://github.com/ChupathingyCE/chupathingy-server/tree/main/deploy)
folder.
