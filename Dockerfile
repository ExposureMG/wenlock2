# Stage 1: Build
FROM ubuntu:24.04 AS builder

# Install build dependencies
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y \
    build-essential \
    cmake \
    git \
    pkg-config \
    libssl-dev \
    libxml2-dev \
    sqlite3 \
    libsqlite3-dev \
    zlib1g-dev \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app
COPY . .

# Build the application
RUN cmake -B build -DCMAKE_BUILD_TYPE=Release && \
    cmake --build build --config Release -j8

# Stage 2: Runtime
FROM ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y \
    libssl3 \
    libxml2 \
    libsqlite3-0 \
    zlib1g \
    ca-certificates \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app
COPY --from=builder /app/build/wenlock /app/wenlock
COPY --from=builder /app/build/libcurl-impersonate.so.4.8.0 /app/libcurl-impersonate.so.4.8.0
RUN ln -sf libcurl-impersonate.so.4.8.0 /app/libcurl-impersonate.so.4 && \
    ln -sf libcurl-impersonate.so.4.8.0 /app/libcurl-impersonate.so
COPY --from=builder /app/.env* /app/

EXPOSE 80 443

CMD ["/app/wenlock"]
