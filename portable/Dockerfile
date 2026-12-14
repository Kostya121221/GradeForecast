FROM ubuntu:24.04 AS build
SHELL ["/bin/bash", "-o", "pipefail", "-c"]
ARG DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends build-essential qt6-base-dev cmake libxcb-cursor0 libzip-dev makeself ca-certificates curl gpg gzip xz-utils && \
    curl -fsSL --retry 3 https://www.postgresql.org/media/keys/ACCC4CF8.asc -o /usr/share/keyrings/pgdg.asc && \
    test "$(gpg --show-keys --with-colons /usr/share/keyrings/pgdg.asc | awk -F: '$1=="fpr" { print $10; exit }')" = "B97B0AFCAA1A47F044F244A07FCC7D46ACCC4CF8" && \
    echo 'deb [signed-by=/usr/share/keyrings/pgdg.asc] https://apt.postgresql.org/pub/repos/apt noble-pgdg main' > /etc/apt/sources.list.d/pgdg.list && \
    apt-get update && apt-get install -y --no-install-recommends postgresql-common && \
    echo 'create_main_cluster = false' >> /etc/postgresql-common/createcluster.conf && \
    apt-get install -y --no-install-recommends postgresql-17 postgresql-client-17 libpq-dev && \
    rm -rf /var/lib/apt/lists/*
WORKDIR /src
COPY CMakeLists.txt *.cpp *.h ./
RUN cmake -S . -B /build -DCMAKE_BUILD_TYPE=Release && cmake --build /build --parallel 3 && ctest --test-dir /build --output-on-failure
COPY db/init db/init
COPY sql/queries sql/queries
COPY portable portable
RUN bash portable/bundle.sh

FROM scratch AS release
COPY --from=build /dist/ /

FROM build AS checks
RUN cmake --build /build --target course_docker_check --parallel 3
FROM scratch AS diagnostics
COPY --from=checks /build/course_docker_check /
