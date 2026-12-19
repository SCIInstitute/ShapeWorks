# Studio screenshot (baseline image) tests. See README.md.
#
# Each Testing/data/studio_shots/<name>.json is a screenshot spec with its baseline image <name>.png.
# The test StudioShot.<name> renders the spec with ShapeWorksStudio --screenshot and compares.
# Baseline comparison happens only when SW_STUDIO_SHOT_PINNED=1 (the pinned Linux container);
# elsewhere the same tests are smoke tests, and with no display they are skipped.

if(NOT TARGET ShapeWorksStudio)
  return()
endif()

# Pixel results are only reproducible in the pinned Linux environment. On macOS and Windows the
# tests are off by default; turn this on to run them there as smoke tests.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(_shot_default ON)
else()
  set(_shot_default OFF)
endif()
option(STUDIO_SHOT_TESTS "Register the Studio screenshot tests" ${_shot_default})
if(NOT STUDIO_SHOT_TESTS)
  return()
endif()

set(STUDIO_SHOT_CHANNEL_THRESHOLD 16 CACHE STRING
  "Studio shot tests: a pixel differs if a channel differs by more than this (0-255)")
set(STUDIO_SHOT_MAX_FRACTION 0.001 CACHE STRING
  "Studio shot tests: fail if more than this fraction of pixels differ")

add_executable(StudioShotCompare StudioShotCompare.cpp)
target_link_libraries(StudioShotCompare Qt5::Core Qt5::Gui)

set(SHOT_DATA_DIR "${TEST_DATA_DIR}/studio_shots")
set(SHOT_OUTPUT_DIR "${CMAKE_BINARY_DIR}/Testing/studio_shots")

# What affects pixels, pinned for every run. QT_QPA_PLATFORM=xcb (not offscreen) because VTK needs a
# real OpenGL context; Xvfb supplies one through Mesa's llvmpipe.
set(SHOT_ENVIRONMENT "QT_SCALE_FACTOR=1")
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  list(APPEND SHOT_ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1" "LP_NUM_THREADS=4" "QT_QPA_PLATFORM=xcb")
endif()

file(GLOB SHOT_SPECS CONFIGURE_DEPENDS "${SHOT_DATA_DIR}/*.json")
foreach(spec ${SHOT_SPECS})
  get_filename_component(name ${spec} NAME_WE)
  add_test(NAME StudioShot.${name}
    COMMAND StudioShotCompare
      --studio $<TARGET_FILE:ShapeWorksStudio>
      --spec ${spec}
      --baseline ${SHOT_DATA_DIR}/${name}.png
      --output ${SHOT_OUTPUT_DIR}/${name}.png
      --working-dir ${CMAKE_SOURCE_DIR}
      --channel-threshold ${STUDIO_SHOT_CHANNEL_THRESHOLD}
      --max-fraction ${STUDIO_SHOT_MAX_FRACTION})
  set_tests_properties(StudioShot.${name} PROPERTIES
    LABELS StudioShot
    SKIP_RETURN_CODE 77
    ENVIRONMENT "${SHOT_ENVIRONMENT}"
    # each test is a whole Studio instance; running them in parallel only makes them compete for llvmpipe
    RUN_SERIAL TRUE
    TIMEOUT 240)
endforeach()

# Screenshot mode must fail cleanly, with the documented exit code, and never hang.
set(SHOT_ERROR_DIR "${CMAKE_CURRENT_SOURCE_DIR}/error_specs")
set(SHOT_ERRORS
  "invalid_json:3"
  "unknown_key:3"
  "unknown_mode:3"
  "unknown_preference:3"
  "missing_project:4"
  "mode_unavailable:4"
  "timeout:5")
foreach(entry ${SHOT_ERRORS})
  string(REPLACE ":" ";" parts ${entry})
  list(GET parts 0 name)
  list(GET parts 1 code)
  add_test(NAME StudioShot.error.${name}
    COMMAND StudioShotCompare
      --studio $<TARGET_FILE:ShapeWorksStudio>
      --spec ${SHOT_ERROR_DIR}/${name}.json
      --output ${SHOT_OUTPUT_DIR}/error_${name}.png
      --working-dir ${CMAKE_SOURCE_DIR}
      --expect-exit ${code})
  set_tests_properties(StudioShot.error.${name} PROPERTIES
    LABELS StudioShot
    SKIP_RETURN_CODE 77
    ENVIRONMENT "${SHOT_ENVIRONMENT}"
    RUN_SERIAL TRUE
    TIMEOUT 240)
endforeach()
