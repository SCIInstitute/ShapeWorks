#!/bin/bash
# Run the Studio screenshot tests in the pinned environment (see README.md).
#
#   run_shot_tests.sh <build_dir>            compare against the baselines
#   run_shot_tests.sh <build_dir> --update   regenerate the baselines in Testing/data/studio_shots
#
# Run it inside akenmorris/manylinux-build-box-sw67, with the shapeworks conda env active and the
# build's bin folder on the path (source ./devenv.sh <build_dir>/bin). Never on a desktop: baselines
# made anywhere else will not match CI.

set -e

BUILD_DIR=${1:?usage: $0 <build_dir> [--update]}
if [[ "$2" == "--update" ]]; then
  export SW_UPDATE_BASELINES=1
elif [[ -n "$2" ]]; then
  echo "unknown option: $2" >&2
  exit 2
fi

if [[ ! -f /etc/almalinux-release ]]; then
  echo "warning: this does not look like the pinned container (AlmaLinux 8); results will not match CI" >&2
fi
for tool in xvfb-run Xvfb; do
  if ! command -v $tool > /dev/null; then
    echo "$tool not found: dnf install -y xorg-x11-server-Xvfb xorg-x11-xauth mesa-dri-drivers dejavu-sans-fonts" >&2
    exit 1
  fi
done

# Everything that affects pixels. ctest also sets these per test; repeat them for clarity.
export SW_STUDIO_SHOT_PINNED=1
export LIBGL_ALWAYS_SOFTWARE=1
export LP_NUM_THREADS=4
export QT_QPA_PLATFORM=xcb
export QT_SCALE_FACTOR=1

cd "$BUILD_DIR"
xvfb-run --auto-servernum --server-args="-screen 0 1920x1080x24" \
  ctest -L StudioShot --output-on-failure
