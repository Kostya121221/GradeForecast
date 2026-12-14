#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")"
if [[ -z "${DISPLAY:-}" || ! -d /tmp/.X11-unix ]] || ! command -v xauth >/dev/null; then
    printf '%s\n' 'Запустите из терминала графического сеанса Ubuntu с X11 или XWayland и установленным xauth.' >&2
    exit 1
fi
if [[ $# -gt 1 || ( $# -eq 1 && "$1" != --offline ) ]]; then
    printf '%s\n' 'Использование: bash run_container.sh [--offline]' >&2
    exit 2
fi
if [[ "${1:-}" == --offline ]]; then
    export GF_DATABASE_IMAGE=gradeforecast-db:2.1-amd64 GF_DATABASE_PULL=never
    export GF_APP_IMAGE=gradeforecast:2.1-amd64
    if ! docker image inspect "$GF_APP_IMAGE" "$GF_DATABASE_IMAGE" >/dev/null 2>&1; then
        printf '%s\n' 'Для запуска без сети сначала загрузите образы командой docker load -i gradeforecast-images.tar.gz' >&2
        exit 1
    fi
else
    unset GF_DATABASE_IMAGE GF_DATABASE_PULL GF_APP_IMAGE
fi
umask 077
session_dir="$(mktemp -d)"
trap 'rm -f -- "$session_dir/gui.auth" "$session_dir/app.pgpass"; rmdir -- "$session_dir"' EXIT
export GF_XAUTH="$session_dir/gui.auth" GF_PGPASS="$session_dir/app.pgpass"
touch "$GF_XAUTH"
if ! xauth nlist "$DISPLAY" | sed 's/^..../ffff/' | xauth -f "$GF_XAUTH" nmerge - || [[ ! -s "$GF_XAUTH" ]]; then
    printf '%s\n' 'Не удалось получить разрешение графического сеанса X11.' >&2
    exit 1
fi
export GF_UID="$(id -u)" GF_GID="$(id -g)"
export GF_DATA="${XDG_DATA_HOME:-$HOME/.local/share}/NSTU/grade_forecast"
export GF_EXPORT="$PWD/exports"
mkdir -p "$GF_DATA" "$GF_EXPORT"
PGPASSFILE="$GF_PGPASS" bash scripts/setup_local_database.sh
if [[ "${1:-}" != --offline ]]; then
    docker compose -f compose.yaml -f compose.desktop.yaml build app
fi
docker compose -f compose.yaml -f compose.desktop.yaml run --rm --no-deps app
