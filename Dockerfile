# syntax=docker/dockerfile:1
# The inkcast server with the web viewer embedded, for a home server or any Linux host.
#   docker build -t inkcast .
#   docker run -p 8686:8686 -e ANTHROPIC_API_KEY -v inkcast-data:/data inkcast
# Builds natively for the host's architecture (linux/amd64 or linux/arm64).

FROM node:24-trixie-slim AS web
WORKDIR /src/web
RUN corepack enable
COPY web/package.json web/pnpm-lock.yaml web/pnpm-workspace.yaml ./
RUN pnpm install --frozen-lockfile
COPY web/ ./
RUN pnpm build

FROM debian:trixie AS server
RUN apt-get update \
 && apt-get install -y --no-install-recommends \
      build-essential ca-certificates cmake curl git ninja-build pkg-config tar unzip zip \
 && rm -rf /var/lib/apt/lists/*
# vcpkg on arm64 Linux has to use the system cmake and ninja.
ENV VCPKG_ROOT=/opt/vcpkg VCPKG_FORCE_SYSTEM_BINARIES=1
RUN git clone https://github.com/microsoft/vcpkg "$VCPKG_ROOT" \
 && "$VCPKG_ROOT/bootstrap-vcpkg.sh" -disableMetrics
WORKDIR /src
# Dependencies first, in a layer keyed on vcpkg.json alone, so code changes reuse it from the layer cache.
COPY server/vcpkg.json server/
RUN --mount=type=cache,target=/root/.cache/vcpkg \
    triplet=$([ "$(uname -m)" = aarch64 ] && echo arm64-linux || echo x64-linux) \
 && "$VCPKG_ROOT/vcpkg" install --x-manifest-root=server --x-install-root=/opt/vcpkg_installed --triplet "$triplet"
COPY LICENSE ./
COPY server/ server/
COPY --from=web /src/web/dist web/dist
RUN preset=$([ "$(uname -m)" = aarch64 ] && echo linux-arm64 || echo linux) \
 && cd server \
 && cmake --preset "$preset" -DVCPKG_INSTALLED_DIR=/opt/vcpkg_installed \
 && cmake --build --preset "$preset" --target inkcast \
 && install -D -s "build/$preset/inkcast" /out/inkcast

FROM debian:trixie-slim
COPY --from=server /out/inkcast /usr/local/bin/inkcast
COPY LICENSE /usr/share/doc/inkcast/LICENSE
COPY --from=server /src/server/third_party/shape_cnn/LICENSE /usr/share/doc/inkcast/LICENSE.shape_cnn
# Root certificates for the HTTPS calls to the Claude API.
RUN apt-get update \
 && apt-get install -y --no-install-recommends ca-certificates \
 && rm -rf /var/lib/apt/lists/*
# HOME is the /data volume, so the server's state (~/.inkcast) outlives the container.
RUN useradd --system --uid 10001 --home-dir /data --create-home inkcast
ENV HOME=/data
VOLUME /data
USER inkcast
EXPOSE 8686
# The model provider and its API key (ANTHROPIC_API_KEY, OPENAI_API_KEY, INKCAST_PROVIDER...) come from the
# environment at run time; they are never baked into the image.
# No curl in the image: bash's /dev/tcp asks /health.
HEALTHCHECK --interval=30s --timeout=3s --start-period=5s \
  CMD ["bash", "-c", "exec 3<>/dev/tcp/127.0.0.1/8686 && printf 'GET /health HTTP/1.0\\r\\n\\r\\n' >&3 && grep -q '\"ok\"' <&3"]
ENTRYPOINT ["inkcast", "--host", "0.0.0.0"]
