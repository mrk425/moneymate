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

# PaddleOCR receipt scanner (paddle_ocr/). These layers come before `COPY . .` so
# C++ changes don't reinstall ~1-2 GB of Python packages. libgl1/libglib2.0-0 are
# needed by OpenCV (pulled in by paddlex); libgomp1 by paddlepaddle.
RUN apt-get update && apt-get install -y --no-install-recommends \
    python3-venv libgl1 libglib2.0-0 libgomp1 && rm -rf /var/lib/apt/lists/*
COPY paddle_ocr/requirements.txt /app/paddle_ocr/requirements.txt
RUN python3 -m venv /app/paddle_ocr/.venv_paddleocr && \
    /app/paddle_ocr/.venv_paddleocr/bin/pip install --no-cache-dir -r /app/paddle_ocr/requirements.txt
COPY paddle_ocr/ocr_receipt.py paddle_ocr/ocr_server.py /app/paddle_ocr/
# Download the models now, so the running container needs no internet access.
RUN cd /app/paddle_ocr && .venv_paddleocr/bin/python -c "from ocr_receipt import get_ocr; get_ocr()"
# Models are already cached; skip PaddleX's network check of model hosts at startup.
ENV PADDLE_PDX_DISABLE_MODEL_SOURCE_CHECK=True

WORKDIR /app
COPY . .
RUN cmake -S . -B build/docker -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE=/opt/vcpkg/scripts/buildsystems/vcpkg.cmake \
    -DBUILD_TESTING=OFF && \
    cmake --build build/docker --parallel 2

ENV MONEYMATE_DB_PATH=/data/moneymate.sqlite3
ENV MONEYMATE_UPLOAD_DIR=/data/uploads/receipts
ENV MONEYMATE_SCAN_DIR=/data/uploads/scans
ENV MONEYMATE_BIND_HOST=0.0.0.0
ENV MONEYMATE_PORT=8080
VOLUME ["/data"]
EXPOSE 8080
CMD ["/app/build/docker/moneymate_server"]
