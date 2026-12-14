#!/usr/bin/env bash
set -euo pipefail

project_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$project_dir"

if ! command -v docker >/dev/null 2>&1 || ! docker compose version >/dev/null 2>&1; then
    printf '%s\n' 'Для запуска базы нужны Docker и Docker Compose.' >&2
    exit 1
fi

if ! command -v openssl >/dev/null 2>&1; then
    printf '%s\n' 'Для создания случайных паролей нужен OpenSSL.' >&2
    exit 1
fi

umask 077
mkdir -p secrets
chmod 700 secrets
exec 9>secrets/setup.lock
flock -x 9

if [ ! -s secrets/postgres_admin_password ]; then
    openssl rand -hex 32 > secrets/postgres_admin_password
fi
if [ ! -s secrets/app_database_password ]; then
    openssl rand -hex 32 > secrets/app_database_password
fi
chmod 600 secrets/postgres_admin_password secrets/app_database_password

password_file="${PGPASSFILE:-$project_dir/secrets/app.pgpass}"
password_directory="$(dirname "$password_file")"
mkdir -p "$password_directory"
if [[ -L "$password_file" || ( -e "$password_file" && ! -f "$password_file" ) ]]; then
    printf '%s\n' 'Путь к файлу пароля PostgreSQL должен указывать на обычный файл.' >&2
    exit 1
fi

temporary_file="$(mktemp "$password_directory/.gradeforecast.pgpass.XXXXXXXX")"
trap 'rm -f -- "$temporary_file"' EXIT
app_password="$(cat secrets/app_database_password)"
printf '127.0.0.1:5432:grade_forecast:grade_forecast_app:%s\n' "$app_password" > "$temporary_file"
unset app_password
if [[ -f "$password_file" ]]; then
    awk -F: '
        $1 == "127.0.0.1" && $2 == "5432" && $3 == "grade_forecast" && $4 == "grade_forecast_app" { next }
        { print }
    ' "$password_file" >> "$temporary_file"
fi
mv -fT -- "$temporary_file" "$password_file"

docker compose up -d --wait db

app_password="$(cat secrets/app_database_password)"
{
    printf '\\password grade_forecast_app\n%s\n%s\n' "$app_password" "$app_password"
} | docker compose exec -T db psql --no-psqlrc --set=ON_ERROR_STOP=1 --username grade_forecast_admin --dbname grade_forecast --file=-
unset app_password

docker compose exec -T db psql --no-psqlrc --set=ON_ERROR_STOP=1 \
    --username grade_forecast_admin --dbname grade_forecast --file=- < db/init/03-course-plans.sql

docker compose exec -T db psql --no-psqlrc --set=ON_ERROR_STOP=1 \
    --username grade_forecast_admin --dbname grade_forecast --file=- < db/init/04-accounts.sql

printf '%s\n' 'PostgreSQL запущена. Секреты сохранены локально и не добавляются в проект.'
