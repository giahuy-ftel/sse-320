# Build and Run with Docker

This project includes a Docker setup for a local development container.

## Prerequisites

1. Docker Engine
2. Docker Compose plugin (`docker compose` command)

Quick check:

```bash
docker --version
docker compose version
```

## Files

- `docker/Dockerfile`
- `docker/docker-compose.yml`
- `scripts/host-docker-dev.sh`

## Mounted Workspace Path

Your project folder is mounted into the container at:

```bash
/home/${USER}/workspace/sse-320
```

The container user is created from your host `USER`, `UID`, and `GID` to avoid permission issues on mounted files.

## Usage

Run commands from the project root (`/home/<your-user>/workspace/sse-320`).

### 1) Build image only

```bash
./scripts/host-docker-dev.sh build
```

### 2) Build (if needed) and run container

```bash
./scripts/host-docker-dev.sh up
```

(`run` is still supported, `up` is recommended)

```bash
./scripts/host-docker-dev.sh run
```

### 3) Open shell inside container

```bash
./scripts/host-docker-dev.sh shell
```

The shell starts at:

```bash
/home/$USER/workspace
```

Your repo is mounted at:

```bash
/home/$USER/workspace/sse-320
```

So move into the repo first:

```bash
cd /home/$USER/workspace/sse-320
```

### 4) Follow container logs

```bash
./scripts/host-docker-dev.sh logs
```

### 5) Stop and remove container

```bash
./scripts/host-docker-dev.sh down
```

## Expected Container Name

```bash
sse-320-dev
```

## Troubleshooting

### `docker: command not found`

Docker is not installed. Install Docker Engine + Docker Compose plugin, then retry.

### Permission denied when running Docker

Add your user to the docker group and re-login:

```bash
sudo usermod -aG docker $USER
newgrp docker
```

### Check effective compose config

```bash
docker compose -f docker/docker-compose.yml config
```
