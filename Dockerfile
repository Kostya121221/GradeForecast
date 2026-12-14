FROM ubuntu:24.04 AS build
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends build-essential cmake qt6-base-dev libpq-dev libzip-dev && rm -rf /var/lib/apt/lists/*
WORKDIR /src
COPY CMakeLists.txt *.cpp *.h ./
RUN cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build --parallel 2 && ctest --test-dir build --output-on-failure

FROM ubuntu:24.04 AS runtime
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends libqt6widgets6t64 qt6-qpa-plugins libxcb-cursor0 libpq5 libzip4t64 fonts-dejavu-core && rm -rf /var/lib/apt/lists/*
WORKDIR /opt/gradeforecast
COPY --from=build /src/build/grade_forecast ./
COPY sql/queries ./sql/queries
USER 1000:1000
ENTRYPOINT ["./grade_forecast"]

FROM build AS smoke-build
RUN cmake --build build --target course_docker_check --parallel 2

FROM runtime AS smoke
COPY --from=smoke-build /src/build/course_docker_check ./
COPY --from=build /src/build/grade_forecast_checks ./
ENV QT_QPA_PLATFORM=offscreen
ENTRYPOINT ["./course_docker_check"]

FROM runtime AS app
