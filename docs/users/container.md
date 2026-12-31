# Running ShapeWorks in a container

The ShapeWorks container image runs the `shapeworks` command, the Python use cases and ShapeWorks
Studio (headless) on a cluster or cloud machine with nothing to install. It contains the same Linux
release that you would [download and extract](install.md#installing-shapeworks-on-linux).

- x86_64 Linux only. CPU only.
- `shapeworks`, `swpython`, `swpip` and `ShapeWorksStudio` are on the `PATH`.
- The examples are in `/opt/shapeworks/Examples`.

!!! note "Image name"
    The commands below use `ghcr.io/sciinstitute/shapeworks`. Images are published starting with
    ShapeWorks 6.9. For another version, or before then, build the image yourself: see
    [`docker/README.md`](https://github.com/SCIInstitute/ShapeWorks/blob/master/docker/README.md).

## Docker

Pull the image. Use a version tag rather than `latest` when you need results to be repeatable.

```bash
docker pull ghcr.io/sciinstitute/shapeworks:latest
docker run --rm ghcr.io/sciinstitute/shapeworks:latest shapeworks --version
```

### Run a command on your data

Mount your data folder at `/work`, the container's working directory, and run as yourself so that
the output files belong to you:

```bash
cd /path/to/my/project
docker run --rm -u "$(id -u):$(id -g)" -v "$PWD":/work \
  ghcr.io/sciinstitute/shapeworks:latest \
  shapeworks optimize --name project.swproj
```

Python scripts work the same way:

```bash
docker run --rm -u "$(id -u):$(id -g)" -v "$PWD":/work \
  ghcr.io/sciinstitute/shapeworks:latest \
  swpython my_script.py
```

### Run a use case

The use cases write their output next to the scripts, so copy the examples into your folder first:

```bash
docker run --rm -u "$(id -u):$(id -g)" -v "$PWD":/work \
  ghcr.io/sciinstitute/shapeworks:latest \
  bash -c "cp -r /opt/shapeworks/Examples/Python . && cd Python && swpython RunUseCase.py ellipsoid"
```

The output is in `Python/Output/ellipsoid` in your folder. More about the use cases is
[here](../use-cases/use-cases.md#running-the-use-cases).

### Run Studio with no display

The image includes Xvfb and a software OpenGL renderer, so Studio runs without a display or a GPU.
Start it with `xvfb-run -a`. For example, to render a project to an image with Studio's screenshot
mode (ShapeWorks 6.9 and later):

```bash
docker run --rm -u "$(id -u):$(id -g)" -v "$PWD":/work \
  ghcr.io/sciinstitute/shapeworks:latest \
  xvfb-run -a ShapeWorksStudio --screenshot spec.json --output shot.png
```

where `spec.json` names the project and the view:

```json
{
  "project": "project.swproj",
  "mode": "analysis",
  "size": [800, 600]
}
```

### DeepSSM and PyTorch

PyTorch is not in the image, because the right build depends on your hardware. As on a desktop,
ShapeWorks downloads and installs it the first time you run a DeepSSM use case, into the home folder, which in the container is
`/tmp/home`. That folder is lost when the container exits. To install PyTorch only once, keep the
home folder in a Docker volume:

```bash
docker run --rm -u "$(id -u):$(id -g)" -v "$PWD":/work -v shapeworks-home:/tmp/home \
  ghcr.io/sciinstitute/shapeworks:latest \
  bash -c "cp -r /opt/shapeworks/Examples/Python . && cd Python && swpython RunUseCase.py deep_ssm --tiny_test"
```

The same volume keeps packages that you add with `swpip install`. With no GPU visible in the container, PyTorch installs its CPU build (about 850 MB).

## Apptainer

Clusters usually provide [Apptainer](https://apptainer.org) (formerly Singularity) instead of Docker.
Convert the image to a `.sif` file once, then run commands from it:

```bash
apptainer pull shapeworks.sif docker://ghcr.io/sciinstitute/shapeworks:latest
apptainer exec shapeworks.sif shapeworks --version

cd /path/to/my/project
apptainer exec shapeworks.sif shapeworks optimize --name project.swproj
apptainer exec shapeworks.sif xvfb-run -a ShapeWorksStudio --screenshot spec.json --output shot.png
```

Apptainer runs as you, starts in the current folder, and makes your home folder available inside
the container, so there is nothing to mount for data under your home folder, and output files
belong to you. Use `--bind /path/to/data` for data stored elsewhere. PyTorch and `swpip` packages
are installed in your own home folder (`~/.local/share/ShapeWorks/<version>/site-packages/`), so
they are kept between runs.
