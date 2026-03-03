FROM debian:bookworm-slim AS build
RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential cmake pkg-config \
    libgrpc++-dev protobuf-compiler protobuf-compiler-grpc libprotobuf-dev \
    librocksdb-dev
WORKDIR /src
COPY . .
RUN cmake -S . -B /build -DCMAKE_BUILD_TYPE=Release -DDOS_BUILD_TESTS=OFF \
    && cmake --build /build -j"$(nproc)" \
    && cmake --install /build --prefix /opt/dos

FROM debian:bookworm-slim
RUN apt-get update && apt-get install -y --no-install-recommends \
    libgrpc++1.51 libprotobuf32 librocksdb7.8 \
    && rm -rf /var/lib/apt/lists/* \
    && useradd --system --uid 10001 dos \
    && mkdir /data && chown dos /data
COPY --from=build /opt/dos/bin/ /usr/local/bin/
USER dos
EXPOSE 7000
ENV DOS_LISTEN=0.0.0.0:7000 DOS_DATA_DIR=/data
ENTRYPOINT ["dos-node"]
