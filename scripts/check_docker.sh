#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")/.."

if [[ "$(uname -s)" != Linux ]] || ! docker info >/dev/null 2>&1 || ! docker compose version >/dev/null 2>&1; then
    printf '%s\n' 'Проверке нужна отдельная Linux-среда с работающим Docker Engine и Docker Compose.' >&2
    exit 1
fi

umask 077
database_image="$(docker compose -f compose.yaml config --images)"
tag="gradeforecast-check-$(openssl rand -hex 8)"
scratch="$(mktemp -d)"
db=""
cleanup() {
    if [[ -n "$db" ]]; then
        docker rm -fv "$db" >/dev/null || true
    fi
    docker image rm "$tag" >/dev/null 2>&1 || true
    rm -f -- "$scratch/admin_password" "$scratch/app.pgpass" "$scratch/database.dump"
    rmdir -- "$scratch"
}
trap cleanup EXIT

openssl rand -hex 32 > "$scratch/admin_password"
docker build --target smoke --tag "$tag" .

db="$(docker create --name "$tag" --network none \
    --env POSTGRES_DB=grade_forecast --env POSTGRES_USER=grade_forecast_admin \
    --env POSTGRES_PASSWORD_FILE=/run/secrets/postgres_admin_password \
    --env POSTGRES_INITDB_ARGS=--auth-host=scram-sha-256 \
    --volume "$scratch/admin_password:/run/secrets/postgres_admin_password:ro" \
    --volume "$PWD/db/init:/docker-entrypoint-initdb.d:ro" "$database_image")"

wait_for_database() {
    local attempt
    for ((attempt = 0; attempt < 60; attempt++)); do
        if docker exec "$db" pg_isready -h 127.0.0.1 -U grade_forecast_admin -d grade_forecast >/dev/null 2>&1; then
            return
        fi
        sleep 1
    done
    docker logs --tail 30 "$db" >&2
    return 1
}

docker start "$db" >/dev/null
wait_for_database

app_password="$(openssl rand -hex 32)"
printf '127.0.0.1:5432:grade_forecast:grade_forecast_app:%s\n' "$app_password" > "$scratch/app.pgpass"
printf '\\password grade_forecast_app\n%s\n%s\n' "$app_password" "$app_password" |
    docker exec -i "$db" psql --no-psqlrc --set=ON_ERROR_STOP=1 -U grade_forecast_admin -d grade_forecast --file=-
unset app_password
docker exec -i "$db" psql --no-psqlrc --set=ON_ERROR_STOP=1 -U grade_forecast_admin -d grade_forecast --file=- \
    < db/init/03-course-plans.sql

docker exec -i "$db" psql --no-psqlrc --set=ON_ERROR_STOP=1 -U grade_forecast_admin -d grade_forecast --file=- \
    < db/init/04-accounts.sql
export GF_TEST_PASSWORD="$(openssl rand -hex 18)"

check_app() {
    local executable="$1"
    shift
    local -a exports=()
    if [[ -n "${GF_CHECK_DIR:-}" && "$executable" == ./course_docker_check ]]; then
        local destination="$GF_CHECK_DIR/$1"
        mkdir -p "$destination"
        exports=(--env GF_CHECK_DIR=/checks --volume "$destination:/checks")
    fi
    docker run --rm "${exports[@]}" --network "container:$db" --user "$(id -u):$(id -g)" \
        --read-only --tmpfs /tmp --tmpfs /exports:mode=1777 --cap-drop ALL --security-opt no-new-privileges \
        --env GF_TEST_PASSWORD --env HOME=/tmp --env PGPASSFILE=/run/app.pgpass \
        --volume "$scratch/app.pgpass:/run/app.pgpass:ro" --entrypoint "$executable" "$tag" "$@"
}

check_app ./course_docker_check seed
docker restart "$db" >/dev/null
wait_for_database
check_app ./course_docker_check verify
docker exec -i --env "GF_TEST_PASSWORD=$GF_TEST_PASSWORD" "$db" psql --no-psqlrc --set=ON_ERROR_STOP=1 \
    -U grade_forecast_admin -d grade_forecast --file=- < scripts/check_permissions.sql

docker exec "$db" pg_dump -U grade_forecast_admin -d grade_forecast --exclude-table-data=grade_forecast.sessions -Fc > "$scratch/database.dump"
contents="$(docker exec -i "$db" pg_restore --list < "$scratch/database.dump")"
for table in students academic_records course_plans course_works work_scores accounts assignments audit_log; do
    if ! grep -Fq "TABLE DATA grade_forecast $table " <<< "$contents"; then
        printf 'В полной копии отсутствуют данные таблицы %s.\n' "$table" >&2
        exit 1
    fi
done
docker exec "$db" createdb -U grade_forecast_admin -T template0 grade_forecast_restore
docker exec -i "$db" pg_restore --exit-on-error --single-transaction \
    -U grade_forecast_admin -d grade_forecast_restore < "$scratch/database.dump"
table_rows() {
    docker exec "$db" psql --no-psqlrc --set=ON_ERROR_STOP=1 \
        -U grade_forecast_admin -d "$1" -At \
        -c "SELECT row_to_json(entry)::text FROM grade_forecast.$2 AS entry ORDER BY row_to_json(entry)::text COLLATE \"C\""
}
for table in students academic_records course_plans course_works work_scores accounts assignments audit_log; do
    original="$(table_rows grade_forecast "$table")"
    restored="$(table_rows grade_forecast_restore "$table")"
    if [[ -z "$original" || "$original" != "$restored" ]]; then
        printf 'После восстановления таблица %s не совпала с исходной копией.\n' "$table" >&2
        exit 1
    fi
    printf 'Восстановление %s: совпало строк %s\n' "$table" "$(printf '%s\n' "$restored" | wc -l)"
done
test -z "$(table_rows grade_forecast_restore sessions)"
printf '%s\n' 'Возобновляемые сеансы в копию не попали.'
check_app ./grade_forecast_checks --postgres-isolated sql/queries
printf '%s\n' 'Проверены план, баллы, обе вкладки отчёта, TSV, конфликты правок и восстановление полной копии.'
