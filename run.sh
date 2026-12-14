#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$(readlink -f "$0")")"
export PGPASSFILE="${PGPASSFILE:-$PWD/secrets/app.pgpass}"
bash scripts/setup_local_database.sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
exec ./build/grade_forecast
