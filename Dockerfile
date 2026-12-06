FROM node:24-bookworm-slim AS frontend
WORKDIR /web
COPY web/package.json web/package-lock.json ./
RUN npm ci
COPY web/ ./
RUN npm run build

FROM ubuntu:24.04 AS backend
RUN apt-get update && apt-get install -y --no-install-recommends \
    ca-certificates g++ git ninja-build python3-venv \
    libc-ares-dev libjsoncpp-dev libssl-dev uuid-dev zlib1g-dev \
    && rm -rf /var/lib/apt/lists/*
RUN python3 -m venv /opt/cmake && /opt/cmake/bin/pip install --no-cache-dir cmake==4.2.3
ENV PATH="/opt/cmake/bin:${PATH}"
WORKDIR /source
COPY CMakeLists.txt main.cpp ./
COPY examples/ examples/
COPY src/ src/
COPY server/ server/
COPY --from=frontend /web/dist/ web/dist/
RUN cmake -S . -B /build -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DBUILD_TESTING=OFF -DTRADING_LAB_BUILD_SERVER=ON \
    && cmake --build /build --target trading_lab_server --parallel 2 \
    && cmake --install /build --prefix /package --component demo

FROM ubuntu:24.04
RUN apt-get update && apt-get install -y --no-install-recommends \
    libc-ares2 libjsoncpp25 libssl3t64 libstdc++6 libuuid1 zlib1g \
    && rm -rf /var/lib/apt/lists/* \
    && install -d -o 65532 -g 65532 /app/uploads
WORKDIR /app
COPY --from=backend /package/ ./
USER 65532:65532
ENV PORT=10000 TRADING_LAB_LISTEN_ADDRESS=0.0.0.0
EXPOSE 10000
CMD ["./trading_lab_server"]
