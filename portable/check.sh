#!/usr/bin/env bash
set -euo pipefail
export LC_ALL=C.UTF-8
test "$(id -u)" -ne 0
umask 077
export DISPLAY=:77 XAUTHORITY=/tmp/gf-check-xauth
touch "$XAUTHORITY"
xauth add "$DISPLAY" . "$(od -An -N16 -tx1 /dev/urandom | tr -d ' \n')"
Xvfb "$DISPLAY" -auth "$XAUTHORITY" -noreset -screen 0 1600x1000x24 -nolisten tcp &
screen=$!
trap 'printf "Проверка прервана на строке %d.\n" "$LINENO" >&2' ERR
trap 'kill "$screen" 2>/dev/null || true' EXIT
for i in {1..50}; do
    if xdotool getdisplaygeometry 2>/dev/null; then break; fi
    sleep 0.1
done
xdotool getdisplaygeometry
for cmd in docker postgres initdb psql qmake gcc; do
    if command -v "$cmd"; then exit 1; fi
done
if ldconfig -p | grep -q 'libQt6Widgets'; then exit 1; fi
(cd /media && sha256sum --check GradeForecast.run.sha256)
base="$HOME/.local/share/GradeForecast"
install="$HOME/.local/opt/GradeForecast/app"
entry="$HOME/.local/share/applications/GradeForecast.desktop"
window() {
    local title="$1" id caption attempt
    for ((attempt=0;attempt<75;attempt++)); do
        if (( attempt % 15 == 10 )); then
            printf 'Ждём окно %s.\n' "$title" >&2
            xdotool search --onlyvisible --name . getwindowname %@ >&2 || true
        fi
        while IFS= read -r id; do
            [[ -n "$id" ]] || continue
            caption="$(timeout 3 xdotool getwindowname "$id" 2>/dev/null)" || continue
            if [[ "$caption" == "$title"* ]]; then
                printf 'Открыто окно «%s».\n' "$caption" >&2
                timeout 4 xdotool windowfocus "$id"
                return
            fi
        done < <(xdotool search --onlyvisible --name . 2>/dev/null || true)
        kill -0 "$pid" 2>/dev/null || { wait "$pid"; return 1; }
        sleep 0.3
    done
    xdotool search --onlyvisible --name . getwindowname %@ >&2 || true
    return 1
}
secret="$(od -An -N16 -tx1 /dev/urandom | tr -d ' \n')"
for attempt in first second update; do
    if [[ "$attempt" == second ]]; then
        bash "$install/start.sh" &
    else
        script --quiet --return --command "bash /media/GradeForecast.run" /dev/null < /dev/null &
    fi
    pid=$!
    printf 'Проверка запуска %s.\n' "$attempt"
    if [[ "$attempt" == first ]]; then window 'Первый запуск'; else window 'Вход —'; fi
    printf '%s\n' 'Проверяем ярлык.'
    desktop-file-validate "$entry"
    if [[ "$attempt" == first ]]; then
        test ! -e "$install/secrets"
        test ! -e "$install/exports"
        test ! -e "$install/db/init/dump.sql"
        test ! -e "$install/sql/queries/extra.sql"
        if grep -R -Fq 'gf-privacy-sentinel' "$install"; then exit 1; fi
        printf '%s\n' 'Посторонние SQL, выгрузки и локальные секреты исключены из установщика.'
    fi
    printf '%s\n' 'Ввод учётной записи.'
    xdotool type --delay 25 "demo_admin"
    xdotool key Tab
    printf '%s' "$secret" | xdotool type --delay 25 --file -
    if [[ "$attempt" == first ]]; then
        xdotool key Tab
        printf '%s' "$secret" | xdotool type --delay 25 --file -
    fi
    xdotool key Return
    window 'Управление доступом'
    printf '%s\n' 'Проверяем права.'
    for dir in "$base" "$base/store" "$base/store/db" "$base/exports"; do test "$(stat -c %a "$dir")" = 700; done
    test "$(stat -c %a "$base/store/access")" = 600
    if awk 'NR > 1 && $4 == "0A" {found=1} END{exit !found}' /proc/net/tcp /proc/net/tcp6; then exit 1; fi
    grep -q '\.s.PGSQL.5432' /proc/net/unix
    if [[ "$attempt" == first ]]; then
        printf '%s\n' 'Проверка прав' > "$base/exports/sample.tsv"
        touch /tmp/gf-check-access
        for i in {1..100}; do
            [[ ! -e /tmp/gf-continue ]] || break
            sleep 1
        done
        test -f /tmp/gf-continue
    fi
    if bash "$install/start.sh"; then exit 1; fi
    xdotool key ctrl+q
    printf '%s\n' 'Отправлена команда выхода.'
    wait "$pid"
    test ! -f "$base/store/db/postmaster.pid"
    echo "Проверка $attempt пройдена. Портов TCP нет, права каталогов 0700, файл подключения 0600."
done
export GF_TEST_PASSWORD="$secret"
for operation in seed verify; do
    export HOME=/home/ubuntu/lab
    mkdir -p "$HOME/.local/opt/GradeForecast"
    test_app="$HOME/.local/opt/GradeForecast/app"
    if [[ "$operation" == seed ]]; then
        cp -R "$install" "$test_app"
        install -m 700 /checks/course_docker_check "$test_app/course_docker_check"
        sed -i 's|^LD_LIBRARY_PATH="\$app/lib" \./grade_forecast$|LD_LIBRARY_PATH="$app/lib" QT_QPA_PLATFORM=offscreen ./course_docker_check "$GF_CHECK_STEP"|' "$test_app/start.sh"
        grep -q '^LD_LIBRARY_PATH=.*course_docker_check' "$test_app/start.sh"
    fi
    GF_CHECK_STEP="$operation" bash "$test_app/start.sh"
    reports="$HOME/.local/share/GradeForecast/exports"
    if [[ "$operation" == seed ]]; then
        mv -T "$reports" "$HOME/seed-exports"
    else
        for table in report.tsv report.tsv.works.tsv; do
            cmp "$HOME/seed-exports/$table" "$reports/$table"
        done
    fi
done
test -s "$HOME/.local/share/GradeForecast/exports/journal.zip"
printf '%s\n' 'План, баллы, защищённые отчёты и повторный вход проверены с локальным PostgreSQL.'
