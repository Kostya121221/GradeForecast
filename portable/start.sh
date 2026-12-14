#!/usr/bin/env bash
set -euo pipefail
umask 077
ulimit -c 0
export PATH=/usr/bin:/bin
export LC_ALL=C.UTF-8
unset PGHOST PGHOSTADDR PGPORT PGDATABASE PGUSER PGPASSWORD PGOPTIONS PGSERVICE PGSERVICEFILE PGSSLROOTCERT PGSSLMODE PGPASSFILE PGDATA
unset LD_LIBRARY_PATH QT_PLUGIN_PATH QT_QPA_PLATFORM_PLUGIN_PATH QT_QPA_PLATFORMTHEME
app="$(cd "$(dirname "$0")" && pwd -P)"
pg="$app/usr/lib/postgresql/17/bin"
base="$HOME/.local/share/GradeForecast"
fail() {
    printf '%s\n' "$1" >&2
    if command -v zenity >/dev/null && [[ -n "${DISPLAY:-}" ]]; then
        zenity --error --title=GradeForecast --text="$1" || true
    fi
    exit 1
}
(( EUID != 0 )) || fail 'Запускайте GradeForecast без sudo.'
[[ -n "${DISPLAY:-}" ]] || fail 'Нужен графический сеанс X11 или XWayland.'
exec 9<"$app/.."
flock -n 9 || fail 'GradeForecast уже запущен или обновляется.'
[[ "$HOME" == /* && ! -L "$base" ]] || fail 'Проверьте домашнюю папку.'
mkdir -p "$base"
[[ -O "$base" ]] || fail 'Рабочая папка принадлежит другому пользователю.'
chmod 700 "$base"
export XDG_DATA_HOME="$base/client"
export GF_PRIVATE_EXPORTS="$base/exports"
for folder in "$XDG_DATA_HOME" "$GF_PRIVATE_EXPORTS"; do
    [[ ! -L "$folder" ]] || fail 'Папка пользователя не должна быть ссылкой.'
    mkdir -p "$folder"
    [[ -O "$folder" ]] || fail 'Чужая папка пользователя.'
    chmod 700 "$folder"
done
socket="$(mktemp -d /tmp/gradeforecast.XXXXXXXXXX)"
export DB_HOST="$socket" DB_PORT=5432 DB_NAME=grade_forecast
export PGHOST="$socket" PGPORT=5432
data="$base/store"
next=""
server=""
run_pg() {
    LD_LIBRARY_PATH="$app/lib" "$@" 9>&-
}
stop_db() {
    if [[ -n "$server" ]]; then
        run_pg "$pg/pg_ctl" -D "$server" -w -t 45 -m fast stop >/dev/null || return 1
        server=""
    fi
}
cleanup() {
    if stop_db; then
        rm -rf -- "$socket"
        if [[ -n "$next" ]]; then rm -rf -- "$next"; fi
    fi
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM
start_db() {
    server="$1"
    run_pg "$pg/pg_ctl" -D "$server" -l "$socket/server.log" -o "-k $socket" -w -t 45 start >/dev/null ||
        fail 'Не удалось запустить локальную базу. Проверьте место на диске и завершите предыдущий сеанс.'
}
secret() {
    od -An -N32 -tx1 /dev/urandom | tr -d ' \n'
}
if [[ ! -e "$data" && ! -L "$data" ]]; then
    next="$(mktemp -d "$base/.new.XXXXXXXX")"
    owner="$(secret)"
    client="$(secret)"
    [[ ${#owner} == 64 && ${#client} == 64 ]]
    printf '%s\n' "$owner" > "$socket/first"
    export PGPASSFILE="$socket/bootstrap"
    printf '*:5432:*:grade_forecast_admin:%s\n' "$owner" > "$PGPASSFILE"
    unset owner
    printf '%s\n' 'Подготовка локальной базы PostgreSQL.'
    run_pg "$pg/initdb" -D "$next/db" --username=grade_forecast_admin --pwfile="$socket/first" \
        --encoding=UTF8 --locale=C --auth-host=reject --auth-local=scram-sha-256 --no-instructions >/dev/null
    rm -f -- "$socket/first"
    cat >> "$next/db/postgresql.conf" <<'CONFIG'
listen_addresses = ''
unix_socket_permissions = 0700
password_encryption = 'scram-sha-256'
shared_buffers = '16MB'
max_connections = 12
jit = off
log_statement = 'none'
log_min_error_statement = 'panic'
log_parameter_max_length_on_error = 0
CONFIG
    start_db "$next/db"
    printf '%s\n' 'Создание структуры журнала.'
    psql() {
        run_pg setsid --wait "$pg/psql" --no-psqlrc --no-password -q -v ON_ERROR_STOP=1 -U grade_forecast_admin "$@"
    }
    psql -d postgres -c 'CREATE DATABASE grade_forecast'
    for sql in "$app"/db/init/*.sql; do
        psql -d grade_forecast -f "$sql" >/dev/null
    done
    printf '\\password grade_forecast_app\n%s\n%s\n' "$client" "$client" | psql -d grade_forecast -f -
    printf '*:5432:grade_forecast:grade_forecast_app:%s\n' "$client" > "$next/access"
    unset client
    stop_db
    printf '%s\n' 'Локальная база создана.'
    rm -f -- "$PGPASSFILE"
    printf '%s\n' 'local grade_forecast grade_forecast_app scram-sha-256' 'local all all reject' > "$next/db/pg_hba.conf"
    mv -T "$next" "$data"
    next=""
fi
for target in "$data" "$data/db" "$data/access"; do
    [[ ! -L "$target" && -O "$target" ]] || fail 'Проверьте владельца и расположение файлов базы.'
done
[[ -f "$data/access" && -f "$data/db/PG_VERSION" && "$(cat "$data/db/PG_VERSION")" == 17 ]] ||
    fail 'Существующее хранилище не подходит. Исходные данные сохранены.'
chmod 700 "$data" "$data/db"
chmod 600 "$data/access"
export PGPASSFILE="$data/access"
if run_pg "$pg/pg_ctl" -D "$data/db" status >/dev/null 2>&1; then
    server="$data/db"
    stop_db
fi
start_db "$data/db"
cd "$app"
printf '%s\n' 'Запуск окна GradeForecast.'
export QT_QPA_PLATFORM=xcb QT_X11_NO_MITSHM=1
LD_LIBRARY_PATH="$app/lib" ./grade_forecast
