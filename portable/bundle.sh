#!/usr/bin/env bash
set -euo pipefail
dir=/bundle
pg=usr/lib/postgresql/17
qt=/usr/lib/x86_64-linux-gnu/qt6/plugins
mkdir -p "$dir"/{lib,plugins/platforms,usr/share/postgresql,licenses} "$dir/$pg"/{bin,lib} /dist
install -m 755 /build/grade_forecast "$dir/grade_forecast"
mkdir -p "$dir/db/init" "$dir/sql/queries"
install -m 644 db/init/{01-create-app-role,02-schema,03-course-plans,04-accounts}.sql "$dir/db/init/"
grep -oE '"[a-z0-9_]+\.sql"' student_repository.cpp | tr -d '"' | sort -u > /tmp/queries
while IFS= read -r query; do
    install -m 644 "sql/queries/$query" "$dir/sql/queries/"
done < /tmp/queries
cp portable/{install.sh,start.sh,README.md} "$dir/"
cp "$qt"/platforms/{libqxcb.so,libqoffscreen.so} "$dir/plugins/platforms/"
printf '[Paths]\nPlugins=plugins\n' > "$dir/qt.conf"
cp "/$pg"/bin/{postgres,pg_ctl,initdb,psql,pg_isready,pg_dump,pg_restore} "$dir/$pg/bin/"
cp "/$pg"/lib/*.so "$dir/$pg/lib/"
rm -f -- "$dir/$pg/lib/llvmjit.so" "$dir/$pg/lib/llvmjit_types.so"
cp -R /usr/share/postgresql/17 "$dir/usr/share/postgresql/"
{
    for exe in "$dir/grade_forecast" "$dir"/plugins/platforms/*.so "$dir/$pg"/bin/* "$dir/$pg"/lib/{pgcrypto,plpgsql,dict_snowball}.so /usr/lib/x86_64-linux-gnu/libxcb-cursor.so.0; do
        ldd "$exe" | awk '$2 == "=>" && $3 ~ /^\// {print $3}'
    done
    printf '%s\n' /usr/lib/x86_64-linux-gnu/libxcb-cursor.so.0
} | sort -u > /tmp/linked
while read -r lib; do
    case "$(basename "$lib")" in
        libc.so.*|libpthread.so.*|librt.so.*|libdl.so.*|libm.so.*|libresolv.so.*|libmvec.so.*|libutil.so.*) continue ;;
    esac
    cp -L "$lib" "$dir/lib/"
done < /tmp/linked
for license in /usr/share/doc/*/copyright; do
    [[ -f "$license" ]] || continue
    name="$(basename "$(dirname "$license")")"
    cp -L "$license" "$dir/licenses/$name"
done
cp -R /usr/share/common-licenses "$dir/licenses/"
(
    cd "$dir"
    find . -type f -print0 | sort -z | xargs -0 sha256sum > /tmp/CONTENTS
    mv /tmp/CONTENTS .
)
makeself --gzip --sha256 --nomd5 --nocrc --nox11 --noprogress --nowait "$dir" /dist/GradeForecast.run 'GradeForecast для Ubuntu x86-64' /bin/bash ./install.sh
cd /dist
sha256sum GradeForecast.run > GradeForecast.run.sha256
