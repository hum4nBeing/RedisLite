FROM alpine:3.18 AS builder
RUN apk add --no-cache build-base cmake linux-headers
WORKDIR /app

COPY CMakeLists.txt .
COPY src/ src/
COPY include/ include/

RUN cmake -B build -DCMAKE_BUILD_TYPE=Release . \
    && cmake --build build --config Release

FROM alpine:3.18
RUN apk add --no-cache libstdc++ libgcc
RUN addgroup -S redislite && adduser -S redislite -G redislite

WORKDIR /app
RUN mkdir -p /app/data && chown -R redislite:redislite /app/data
COPY --from=builder --chown=redislite:redislite /app/build/redislite /app/redislite

USER redislite
EXPOSE 6379

ENV BIND_ADDR=0.0.0.0
ENV PORT=6379
ENV WAL_PATH=/app/data/wal.log

CMD ["/app/redislite"]
