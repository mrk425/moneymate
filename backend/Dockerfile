FROM ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential ca-certificates cmake curl git ninja-build pkg-config \
    python3 tar unzip zip && rm -rf /var/lib/apt/lists/*

ARG VCPKG_COMMIT=0bc1a55f422ceb190877234b3ba88c372f04c485
RUN git clone https://github.com/microsoft/vcpkg.git /opt/vcpkg && \
    git -C /opt/vcpkg checkout "$VCPKG_COMMIT" && \
    /opt/vcpkg/bootstrap-vcpkg.sh -disableMetrics

ENV VCPKG_ROOT=/opt/vcpkg
WORKDIR /app
COPY . .
RUN cmake -S . -B build/docker -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE=/opt/vcpkg/scripts/buildsystems/vcpkg.cmake \
    -DBUILD_TESTING=OFF && \
    cmake --build build/docker --parallel 2

ENV MONEYMATE_DB_PATH=/data/moneymate.sqlite3
ENV MONEYMATE_UPLOAD_DIR=/data/uploads/receipts
ENV MONEYMATE_BIND_HOST=0.0.0.0
ENV MONEYMATE_PORT=8080
VOLUME ["/data"]
EXPOSE 8080
CMD ["/app/build/docker/moneymate_server"]
