# ShapeWorks container image

A runtime image for clusters and cloud machines: the `shapeworks` command, the bundled Python
(`swpython`, `swpip`) with the use cases, and Studio running headless. It is built from the same Linux
release tarball that users download, so the container runs the same binaries as a desktop install.

User documentation: [Running ShapeWorks in a container](../docs/users/container.md).

| File | What it is |
|---|---|
| `Dockerfile` | Ubuntu 24.04, the system libraries the release needs, Xvfb and Mesa software OpenGL, and the release unpacked to `/opt/shapeworks` |
| `test_container.sh` | Checks that run inside the image (also copied to `/opt/shapeworks-test/`) |
| `../.github/workflows/container.yml` | Builds and tests the image in CI |

This is not the CI build image. That one is `.github/workflows/Dockerfile`, which holds build tools
and no ShapeWorks.

## Build

On an x86_64 Linux machine (there is no arm64 Linux release):

```bash
docker build -t shapeworks:6.8.1 docker/
```

The build downloads the release tarball (1.4 GB), checks its sha256, and fails if the checksum is
wrong, if a bundled program or Qt plugin has an unresolved shared library, or if `shapeworks` or the
bundled Python doesn't start. It takes about 3 minutes; the image is about 5.5 GB.

### Another version

`SW_URL` and `SW_SHA256` choose the tarball; `SW_VERSION` only sets the image's version label.
For the current development build:

```bash
url=$(gh release view dev-linux --repo SCIInstitute/ShapeWorks --json assets \
        --jq '.assets[] | select(.name | endswith("-linux.tar.gz")) | .url')
sha256=$(curl -fsSL "$url" | sha256sum | cut -d' ' -f1)
docker build -t shapeworks:dev --build-arg SW_VERSION=dev \
  --build-arg SW_URL="$url" --build-arg SW_SHA256="$sha256" docker/
```

The development tarball's name changes with every build of `master`, so it has no fixed checksum.
For a release, change the three `ARG` defaults in the Dockerfile.

## Test

```bash
docker run --rm shapeworks:6.8.1 bash /opt/shapeworks-test/test_container.sh
```

The script checks, in order:

1. `$HOME` is writable by the current user.
2. `shapeworks --version`.
3. The bundled Python imports `shapeworks`, `shapeworks_py`, `vtk` and `numpy`.
4. Studio and every Qt plugin resolve all their shared libraries.
5. Studio starts under Xvfb with software OpenGL and is still running after 15 seconds.
6. Studio loads the Ellipsoid example and writes a screenshot that isn't blank. Skipped when the
   build has no `--screenshot` mode (6.8.1 and earlier).
7. `RunUseCase.py ellipsoid --tiny_test`, which downloads a small dataset. Pass another use case
   name as the first argument, or `none` to skip it when there is no network.

Run it the way users will, too: as a non-root user, and on a read-only root filesystem (which is how
Apptainer runs an image):

```bash
docker run --rm -u "$(id -u):$(id -g)" shapeworks:6.8.1 bash /opt/shapeworks-test/test_container.sh
docker run --rm -u "$(id -u):$(id -g)" --read-only --tmpfs /tmp:exec,mode=1777 \
  shapeworks:6.8.1 bash /opt/shapeworks-test/test_container.sh none
```

With Apptainer:

```bash
apptainer build shapeworks.sif docker-daemon://shapeworks:6.8.1
apptainer exec shapeworks.sif bash /opt/shapeworks-test/test_container.sh
```

## How the image is put together

- **System packages.** The release bundles Qt, VTK, ITK and Python. `Support/package.sh` removes
  `libxcb*`, `libX*` and `libfont*` from it, so X11, xcb, fontconfig and OpenGL come from Ubuntu. The
  package list in the Dockerfile is what the bundled binaries link to, plus `xvfb`, `xauth`,
  `libgl1-mesa-dri` (the llvmpipe software renderer) and a font for headless Studio, `libreadline`
  for an interactive `swpython`, and `curl` and `ca-certificates` for the download. When a new
  release needs another library, the build's `ldd` check names it.
- **Any user.** There is no `USER` line. `HOME` is `/tmp/home` and the working directory is `/work`;
  both are world-writable, so `docker run -u "$(id -u):$(id -g)" -v "$PWD":/work ...` works for any
  uid and writes files owned by the caller.
- **Nothing writes inside `/opt/shapeworks`.** Settings, caches and `swpip install` targets go under
  `$HOME`, so the image works read-only.
- **PyTorch is not included,** because the right build depends on the user's hardware. ShapeWorks
  installs it under `$HOME` the first time DeepSSM is used. Mount a volume at `/tmp/home` to keep
  it between runs.
- **`Documentation/` is left out** (a copy of the web site, about 200 MB). `Examples/` is kept.
- **Studio on 6.8.1.** Studio 6.8.1 starts under software OpenGL, but its viewers can render black:
  the fix (multisampling off on software renderers) came after 6.8.1.

## CI

`.github/workflows/container.yml` builds the image and runs the tests on pull requests that touch
`docker/`, on manual runs (with a version tag, tarball URL and checksum), and when a release is
published. Manual runs and releases push the image to the GitHub Container Registry as
`ghcr.io/sciinstitute/shapeworks:<version>`; a full release also moves `latest`. Pull requests push
nothing.
