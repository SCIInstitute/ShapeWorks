#!/bin/bash
# Checks to run inside the ShapeWorks container.
#
#   docker run --rm shapeworks:6.8.1 bash /opt/shapeworks-test/test_container.sh [use_case]
#
# use_case is a RunUseCase.py name (default: ellipsoid), run with --tiny_test. It downloads a small
# dataset, so it needs network; pass "none" to skip it.
# Runs as any user and on a read-only image: everything is written under a temporary folder.
set -euo pipefail
SW=/opt/shapeworks
USE_CASE=${1:-ellipsoid}
XVFB=(xvfb-run -a -s "-screen 0 1920x1080x24")

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
cd "$WORK"

step() { echo; echo "=== $* ==="; }
fail() { echo "FAILED: $*"; exit 1; }

step "home folder is writable"
# Settings, caches and swpip installs (including PyTorch) go under $HOME.
echo "HOME=$HOME, running as $(id -u):$(id -g)"
for d in .config .cache .local/share; do
  mkdir -p "$HOME/$d" && probe=$(mktemp -p "$HOME/$d") && rm "$probe" || fail "cannot write to $HOME/$d"
done
echo "ok"

step "shapeworks --version"
shapeworks --version

step "bundled Python imports"
swpython -c "import shapeworks, shapeworks_py, vtk, numpy; print('ok')"

step "shared libraries of Studio and the Qt plugins"
for f in "$SW/bin/ShapeWorksStudio" $(find "$SW/plugins" -name '*.so'); do
  if ldd "$f" | grep "not found"; then fail "missing libraries for $f"; fi
done
echo "ok"

step "Studio starts under Xvfb (software OpenGL) and stays up for 15 s"
set +e
"${XVFB[@]}" timeout 15 ShapeWorksStudio > studio.log 2>&1
rc=$?
set -e
cat studio.log
# timeout exits 124 when it had to stop a Studio that was still running: that is the pass case
[ "$rc" -eq 124 ] || fail "Studio exited by itself with code $rc"
grep -q "ShapeWorks Studio Initialized" studio.log || fail "Studio did not finish starting"
echo "ok"

step "Studio renders a project (--screenshot)"
if grep -a -q -- "--screenshot" "$SW/bin/ShapeWorksStudio"; then
  cp -r "$SW/Examples/Studio/Ellipsoid" Ellipsoid
  cat > spec.json <<'SPEC'
{
  "description": "container test: Ellipsoid example in data mode",
  "project": "Ellipsoid/ellipsoid.xlsx",
  "mode": "data",
  "size": [800, 600]
}
SPEC
  "${XVFB[@]}" timeout 180 ShapeWorksStudio --screenshot spec.json --output shot.png
  # A blank render has one color; the nine shaded ellipsoids give hundreds.
  swpython - <<'PY'
import sys
import numpy as np
import vtk
from vtk.util.numpy_support import vtk_to_numpy

reader = vtk.vtkPNGReader()
reader.SetFileName("shot.png")
reader.Update()
pixels = vtk_to_numpy(reader.GetOutput().GetPointData().GetScalars())
colors = len(np.unique(pixels.reshape(len(pixels), -1), axis=0))
print(f"shot.png: {len(pixels)} pixels, {colors} colors")
sys.exit(0 if colors >= 50 else "FAILED: the screenshot is blank")
PY
  echo "ok"
else
  echo "skipped: this build of Studio has no --screenshot mode (added after 6.8.1)"
fi

step "use case: $USE_CASE --tiny_test"
if [ "$USE_CASE" = "none" ]; then
  echo "skipped"
else
  cp -r "$SW/Examples/Python" Python
  cd Python
  time swpython RunUseCase.py "$USE_CASE" --tiny_test
fi

echo
echo "=== ALL CONTAINER TESTS PASSED ==="
