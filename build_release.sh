#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")"
docker build --platform linux/amd64 --file portable/Dockerfile --target release --output type=local,dest=dist .
(
    cd dist
    sha256sum --check GradeForecast.run.sha256
)
printf '%s\n' 'Готово. Для передачи достаточно файла dist/GradeForecast.run.'
