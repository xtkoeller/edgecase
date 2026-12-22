FROM debian:bookworm-slim AS builder

RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential cmake ca-certificates && \
    rm -rf /var/lib/apt/lists/*

WORKDIR /src
COPY CMakeLists.txt ./
COPY sim ./sim
COPY net ./net
COPY server ./server
COPY tests ./tests
COPY app/dummy_driver.hpp app/dummy_driver.cpp app/session_controller.hpp app/session_controller.cpp ./app/

RUN cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DEDGECASE_BUILD_APP=OFF && \
    cmake --build build --target edgecase_server -j"$(nproc)" && \
    strip build/edgecase_server

FROM debian:bookworm-slim

RUN mkdir -p /data
COPY --from=builder /src/build/edgecase_server /usr/local/bin/edgecase_server

VOLUME ["/data"]
EXPOSE 7777/udp

ENTRYPOINT ["/usr/local/bin/edgecase_server"]
CMD ["--port", "7777", "--data-dir", "/data"]
