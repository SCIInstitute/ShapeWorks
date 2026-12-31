# ShapeWorks runtime image, built from an official Linux release tarball.
# CPU only; PyTorch is not included (see README.md).
#
# Build (6.8.1 is the default):
#   docker build -t shapeworks:6.8.1 docker/
# Another build, e.g. the current dev-linux tarball (see README.md for the checksum):
#   docker build -t shapeworks:dev \
#     --build-arg SW_VERSION=dev \
#     --build-arg SW_URL=https://github.com/SCIInstitute/ShapeWorks/releases/download/dev-linux/<file>.tar.gz \
#     --build-arg SW_SHA256=<sha256> docker/
# Run:
#   docker run --rm shapeworks:6.8.1 shapeworks --version
#   docker run --rm -v "$PWD":/work -u "$(id -u):$(id -g)" shapeworks:6.8.1 shapeworks optimize --name project.swproj

FROM ubuntu:24.04

ARG SW_VERSION=6.8.1
ARG SW_URL=https://github.com/SCIInstitute/ShapeWorks/releases/download/v${SW_VERSION}/ShapeWorks-v${SW_VERSION}-linux.tar.gz
# sha256 of the tarball. The default is v6.8.1.
ARG SW_SHA256=7cfd978a97cd3457adc39ad7c2f5301c43f3f5c79b0c7156cc893644af567a88

LABEL org.opencontainers.image.title="ShapeWorks" \
      org.opencontainers.image.source="https://github.com/SCIInstitute/ShapeWorks" \
      org.opencontainers.image.url="https://sciinstitute.github.io/ShapeWorks/" \
      org.opencontainers.image.version="${SW_VERSION}"

ARG DEBIAN_FRONTEND=noninteractive

# The release bundles Qt, VTK, ITK and Python, but Support/package.sh removes libxcb*, libX* and
# libfont* from it, so those and OpenGL come from the system. This list is what the bundled binaries
# and Qt plugins link to; the ldd check below fails the build if one is missing.
# Xvfb and the Mesa software renderer (libgl1-mesa-dri) let Studio run with no display or GPU.
# libreadline is for line editing in an interactive swpython.
RUN apt-get update && apt-get install -y --no-install-recommends \
        ca-certificates curl \
        libgl1 libegl1 libopengl0 libglu1-mesa libglx-mesa0 libgl1-mesa-dri \
        libfontconfig1 fonts-dejavu-core \
        libx11-6 libx11-xcb1 libxext6 \
        libxcb1 libxcb-glx0 libxcb-icccm4 libxcb-image0 libxcb-keysyms1 libxcb-randr0 \
        libxcb-render0 libxcb-render-util0 libxcb-shape0 libxcb-shm0 libxcb-sync1 \
        libxcb-xfixes0 libxcb-xinerama0 libxcb-xinput0 libxcb-xkb1 \
        libreadline8t64 \
        xvfb xauth \
    && rm -rf /var/lib/apt/lists/*

# Download, verify, unpack to /opt/shapeworks. One layer, so the 1.4 GB tarball isn't kept.
# The tarball has a single top-level folder; --strip-components drops it. Documentation/ (a copy of
# the web site, about 200 MB) is left out.
RUN set -eux; \
    curl -fL --retry 3 -o /tmp/sw.tar.gz "${SW_URL}"; \
    echo "${SW_SHA256}  /tmp/sw.tar.gz" | sha256sum -c -; \
    mkdir -p /opt/shapeworks; \
    tar xzf /tmp/sw.tar.gz -C /opt/shapeworks --strip-components=1 --exclude='*/Documentation'; \
    rm /tmp/sw.tar.gz; \
    test -x /opt/shapeworks/bin/shapeworks

ENV PATH=/opt/shapeworks/bin:${PATH} \
    HOME=/tmp/home
# HOME is world-writable so the image works under any -u uid (settings, and PyTorch on first
# DeepSSM use, go under $HOME). Mount a volume there to keep them between runs.
RUN mkdir -p /tmp/home /work && chmod 1777 /tmp/home /work

# Build-time checks: no unresolved shared libraries in the programs or the Qt plugins (which load at
# run time, so a missing library there would otherwise only show when Studio starts), and the CLI
# and bundled Python start. HOME is a throwaway folder here: anything root left in the real one
# (matplotlib creates .config and .cache) would not be writable by the user at run time.
# (The folder has its own variable name because the build log prints $HOME as /tmp/home.)
RUN set -eu; \
    CHECK_HOME=$(mktemp -d); \
    export HOME="$CHECK_HOME"; \
    for f in /opt/shapeworks/bin/shapeworks /opt/shapeworks/bin/ShapeWorksStudio \
             $(find /opt/shapeworks/plugins -name '*.so'); do \
        if ldd "$f" | grep "not found"; then echo "missing libraries for $f"; exit 1; fi; \
    done; \
    shapeworks --version; \
    swpython -c "import shapeworks, shapeworks_py, readline; print('python ok')"; \
    rm -rf "$CHECK_HOME"; \
    test -d /tmp/home; \
    test -z "$(ls -A /tmp/home)"

COPY test_container.sh /opt/shapeworks-test/test_container.sh

WORKDIR /work
CMD ["shapeworks", "--help"]
