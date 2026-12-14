#!/usr/bin/env bash
set -euo pipefail
umask 077
export PATH=/usr/bin:/bin
if (( EUID == 0 )) || [[ "$(uname -m)" != x86_64 || -z "${DISPLAY:-}" || "$HOME" != /* ]]; then
    printf '%s\n' 'Запустите установку от своего пользователя в графическом сеансе Ubuntu x86-64 с X11 или XWayland.' >&2
    exit 1
fi
root="$HOME/.local/opt/GradeForecast"
menu="$HOME/.local/share/applications"
[[ ! -L "$root" && ! -L "$menu" ]]
mkdir -p "$root" "$menu"
[[ -O "$root" && -O "$menu" ]]
chmod 700 "$root"
exec 8<"$root"
flock -n 8 || { printf '%s\n' 'Сначала закройте GradeForecast.' >&2; exit 1; }
stage="$(mktemp -d "$root/.install.XXXXXXXX")"
trap 'rm -rf -- "$stage"' EXIT
printf '%s\n' 'Установка GradeForecast в домашнюю папку.'
cp -R . "$stage/"
(
    cd "$stage"
    sha256sum --check --quiet CONTENTS
)
if [[ -d "$root/app" ]]; then
    previous="$(mktemp -d "$root/.previous.XXXXXXXX")"
    mv -T "$root/app" "$previous/app"
fi
if ! mv -T "$stage" "$root/app"; then
    if [[ -n "${previous:-}" ]]; then mv -T "$previous/app" "$root/app"; fi
    exit 1
fi
trap - EXIT
if [[ -n "${previous:-}" ]]; then rm -rf -- "$previous"; fi
entry="$(mktemp "$menu/.GradeForecast.XXXXXXXX")"
cat > "$entry" <<'DESKTOP'
[Desktop Entry]
Type=Application
Name=GradeForecast
Comment=Журнал и прогноз успеваемости
Icon=accessories-calculator
Terminal=false
Categories=Education;
DESKTOP
case "$root" in
    *['%"$\`']*) printf '%s\n' 'Путь к папке для ярлыка содержит недопустимые знаки.' >&2; exit 1 ;;
esac
printf 'Exec=/bin/bash "%s/app/start.sh"\n' "$root" >> "$entry"
mv -fT "$entry" "$menu/GradeForecast.desktop"
exec 8<&-
printf '%s\n' 'GradeForecast установлен. Повторный запуск доступен в меню приложений.'
exec /bin/bash "$root/app/start.sh"
