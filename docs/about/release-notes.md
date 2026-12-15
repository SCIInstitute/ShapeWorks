# Release Notes


## ShapeWorks 6.9.0

### What is new?

  * **ShapeWorks Back-end**
    * `shapeworks analyze` holds one shape's meshes at a time, so its peak memory no longer grows with the number of shapes (#2741)
    * `shapeworks analyze --skip_reconstructed_samples` skips writing a reconstructed mesh for every subject, which dominates the output size for large numbers of subjects (#2741)
    * `correspondence-quality` reports mean, median, 99th percentile and max distance per subject; p99 measures the worst part of a surface without following a single stray vertex the way max does. Distances are measured in both directions — pull, from the reconstruction to the groomed surface, and push, from the groomed surface to the reconstruction — and combined into an area-weighted disagreement on the groomed mesh, so tears and missing surface that pull alone cannot see are caught; the original pull statistics are still reported (#2612)

  * **ShapeWorks Front-end**
    * New *Correspondence Quality* panel in the Analyze pane: scores every sample by reconstructing it from its local particles through Studio's own mesh warper — the same reconstruction shown in the viewer, using your chosen template and warp method — and measuring how far that reconstruction and the sample's groomed mesh disagree in both directions, then ranking by and coloring the groomed surface with that disagreement
    * *Show distance on surface* colors each sample's surface and particles by the per-vertex distance, so a bad region can be located and not just detected
    * Samples can be sorted by mean, median, p99 or max distance, or by how localized the error is, which surfaces swapped-correspondence cases whose mean distance still looks healthy; *Sort samples in view* applies the same ranking to the All Samples grid so the challenging shapes come up first, and clicking a row shows that sample on its own, or returns to all samples if it is already showing
    * The quality chart plots the ranked metric together with the tail of the distribution on a log axis, with median and p95 marked, so a small badly reconstructed patch stays visible even when it barely moves the mean
    * Network analysis has a one-sample option that tests whether one group's feature differs from zero, for features that are already a change within each subject, such as a signed wear rate (#2738)
    * Result tables can be right-clicked to copy their contents to the clipboard as CSV, with the header row and proper quoting of values containing a comma or a quote
    * New error dialog: errors and warnings are shown as plain text in a resizable dialog with *Copy* and *Show Log*, messages that arrive while it is open are added to it rather than opening more dialogs, and grooming lists every subject that failed instead of only the first (#2756)

### Fixes
  * Fix the Particle Area Analysis and Shape/Scalar Correlation progress bars never moving: the job's fractional progress was truncated to an integer before being scaled to a percentage
  * Fix box plots showing an auto-assigned palette color rather than the color they were given, which made the plot color appear to change between runs
  * Fix the lightbox not refitting its shared camera when the tile layout changes, which left samples small and off-centre after switching to the All Samples view until *Autoview* was pressed
  * Fix `shapeworks analyze` failing to write its output when `--output` is an absolute path
  * Fix a crash when grooming a mesh file that contains only points, which is now reported as an error (#2755)
  * Fix "Show this message again" in the error dialog hiding every later error, rather than just that message; only individual warnings can now be hidden (#2756)
  * Fix reconstruction errors being reported as warnings, after which reconstruction carried on (#2756)
  * Fix grooming opening small holes in closed meshes: zero-area triangles are now resolved by joining up their neighbors rather than deleted, and a mesh that touches itself at a point is no longer cut open there. Grooming warns if a closed input still comes out open (#2743)

### Platform Updates
  * JKQTPlotter is pinned to a tag rather than a moving branch, and updated to skip minor tick labels that would collide with a neighbouring label on a log axis


## ShapeWorks 6.8.1

Patch release with fixes for network analysis, Analyze, and grooming.

### Fixed

  * **Network Analysis**
    * Network analysis no longer needs open3d, which was missing from the bundled Python (#2716)
    * Fixed the failure on features with zero values, and report subjects that are missing the selected feature (#2709)
    * Clear messages for a project with no particles, too few subjects, an unknown group, or a feature with no variation (#2720, #2722)
    * Fixed the crash with a p-value threshold other than 0.05, and use only the two selected group values (#2724)
  * **Analyze**
    * Fixed a crash on projects with no particles (#2718)
    * Fixed a crash when there are more shapes than particle coordinates (#2703)
  * **Groom**
    * Fixed remesh failures and crashes on closed meshes, and a remesh memory leak (#2688, #2690). Some remeshed surfaces may differ slightly from 6.8.0.
  * **Python**
    * `swpip` now installs into the per-user package directory (#2716)

## ShapeWorks 6.8.0

![](../img/about/release6.8.png)

### What is new?

  * **Bundled Python**
    * ShapeWorks now ships with a complete Python 3.12 environment built in — no conda setup required. Studio, the `shapeworks` CLI, and Python use cases all work directly out of the installer on macOS, Windows, and Linux.
    * New `swpython` and `swpip` wrappers run scripts against the bundled Python and install additional packages into a persistent per-user site-packages directory. Windows installs add a **ShapeWorks Prompt** Start Menu shortcut that puts these on `PATH`.
    * PyTorch installs on demand the first time DeepSSM runs (~3 GB, one-time) via `light-the-torch`, into a per-user directory that survives reinstalls.

  * **Platform support**
    * macOS 14 (Sonoma) or later is now required (6.7 supported macOS 12). The installer, Studio, the `shapeworks` CLI and `swpython` refuse older macOS with a clear message.
    * DeepSSM is not supported on Intel Macs: PyTorch no longer publishes Intel macOS builds compatible with the bundled Python. Studio, the CLI and `ensure_torch()` say so instead of failing partway through.

  * **ShapeWorks Back-end**
    * Registration-based particle initialization as an alternative to particle splitting: particles are spread over a single reference shape and carried onto every other shape by deformable registration (rigid → affine → SyN over distance transforms), so each shape starts optimization already holding a full set of corresponding particles (#2374)
    * New `correspondence-quality` command and Python API that scores each subject by reconstructing its surface from its local particles and measuring distance back to the groomed mesh, normalized by bounding-box diagonal for comparison across anatomies (#2612)
    * Large-cohort optimization speedups: the per-iteration correspondence update drops an O(P·N²) identity multiply during initialization and uses a symmetric eigensolver instead of a single-threaded general SVD, restoring multi-core use on large cohorts with no change to the result (#2574)
    * Geodesic remeshing fixes: `geodesic_remesh_percent` is now interpreted correctly as a percentage, geodesics are actually enabled on the remeshed surface (previously it silently fell back to Euclidean distances), and per-particle face lookups are cached against the query point (#2556)
    * Contours are detected by cell type rather than by inspecting the first cell, and polyline cells with more than two points are split into segments, so single-polyline contours load and optimize instead of crashing (#2377, #2457)
    * Fixed-domain projects now verify that each fixed subject's particle count matches `number_of_particles` and fail with a clear message instead of silently producing a broken model (#2192)
    * Optimizing a project with no optimize parameters now warns instead of silently applying built-in defaults (#1677)
    * `Image::isolate()` takes a `minimum_size` option to keep every connected component above a voxel threshold, useful for cleaning noisy segmentations (#2324)
    * `Image.getDICOMSeriesUIDs()` queries the DICOM series present in a directory (#2317)
    * `Mesh.distance()` also stores its result as a `distance` point field so heat maps can be written without a separate `setField()` call, and `setField()`'s type argument defaults to Point (#1939)
    * `Analyze.get_median_shape_points()` / `get_median_shape()` added to the Python API, mirroring the existing mean-shape pair (#2320)
    * All-blank spreadsheet columns are ignored when loading a project, so an orphaned header no longer creates a phantom domain (#1985)

  * **ShapeWorks Front-end**
    * New Regression tab in the Analyze pane: fits shape against a numeric per-subject explanatory variable and previews the predicted shape with a slider and animation (#1654)
    * Snap-to-axis views in the 3D viewer, via a Views dropdown and keyboard shortcuts, labeled anatomically or by axis depending on the orientation-marker preference (#1953)
    * Optional world-coordinate scale bar so the physical size of the data is readable directly in the 3D view (#2259)
    * Optional shape bounding box display (#2257)
    * File → Export → Export All Meshes writes the reconstructed mesh for every subject in the project (#2281)
    * The glyph-size slider and auto-sizing now scale to the shape's largest dimension instead of a fixed world-unit range, so very small or very large shapes get usable glyph sizes (#2459)
    * Cutting-plane table edits to center and normal now take effect (#2567)

### Fixes
  * Fix DeepSSM jobs reporting success after failing: a job that died during training logged "Training complete", chained into testing, and exited zero. Failures now stop the run and exit non-zero, and the CLI no longer hangs waiting on a failed job (#2621)
  * Fix mesh warp failure on patches joined to the surface at a single vertex; `repair_mesh` now does an edge-connected extraction after removing zero-area triangles, and a failed warp is no longer regenerated for every queued mesh (#2619)
  * Fix mesh warp template index when shapes are excluded, which left warped and reconstructed surfaces unavailable for the whole session — most visibly with DeepSSM, which marks the test split excluded (#2616)
  * Fix groom segfault in `Mesh::computeNormals` on degenerate zero-area triangles produced by remesh/smooth (#2605)
  * Fix crash when skipping the distance transform and converting to mesh (#2456)
  * Report an error for corrupt mesh files instead of crashing (#2048)
  * Fix particle and time estimates being wrong when initial landmarks are used (#2275)
  * Fix initial landmarks and cutting-plane points rendering at near-zero size before optimization (#2276, #2595)
  * Clear particle filenames when optimization fails, so saving the project no longer persists paths to files that were never written and the project reloads cleanly (#2455)
  * Fix an intermittent race condition in debug instrumentation (#2530)

### Platform Updates
  * Bundled Python 3.12 (see above); VTK 9.5.0, ITK 5.4.4 and Qt 5.15.4 are unchanged from 6.7.0
  * GitHub Actions updated to Node 20 runtimes (#1909)



## ShapeWorks 6.7.0

![](../img/about/release6.7.png)

### What is new?

  * **DeepSSM**
    * DeepSSM CLI: `shapeworks deepssm` command for headless/batch workflows on HPC clusters
    * TL-DeepSSM support from CLI via `--tl_net` flag
    * Streaming data loaders to reduce memory usage during training
    * Config schema validation before running
    * Improved error handling in data loaders

  * **ShapeWorks Back-end**
    * Fixed domain optimization speedups: shape space precomputation, Procrustes caching, and batch particle loading
    * PCA projection correspondence for fixed domain optimization (`use_pca_projection` parameter)
    * Geodesic walk for particle splitting on meshes, keeping particles on-surface
    * Laplacian mesh warping as alternative to biharmonic, reducing thinning artifacts on sparse regions
    * Replaced VNL eigensystem with Eigen SVD for PCA computation, fixing eigenvector sign ambiguity
    * Parallel mesh loading with TBB and progress reporting
    * Automatic mesh repair in grooming pipeline (replaces manual Extract Largest Component step)
    * Auto ICP alignment subset size defaults to 30 shapes for faster grooming on large datasets
    * Support for multiple shared boundaries between domains
    * Sampling gradient scaling based on surface area normalization for multi-domain models
    * Early stopping via morphological deviation score for optimization convergence detection
    * Built-in performance profiling and Chrome trace output via `SW_TIME_PROFILE` and `SW_TIME_TRACE` environment variables (see [developer docs](../dev/build.md#performance-profiling))

  * **ShapeWorks Front-end**
    * DWD (Distance Weighted Discrimination) group analysis method alongside LDA
    * Redesigned Optimize panel with reorganized parameter groups
    * Sampling scale UI for multi-domain particle density control
    * Export clipped meshes
    * Warp method selector (Biharmonic/Laplacian) in Analysis panel

  * **Platform Updates**
    * Python 3.12
    * VTK 9.5.0
    * ITK 5.4.4
    * PyTorch 2.8.0 (2.2.2 on Intel Mac)
    * Linux builds use manylinux_2_28 (GLIBC 2.28, compatible with RHEL 8+, Ubuntu 20.04+)

### Fixes
  * Fix cross-domain p-value bleed in multi-domain models where neighboring domain particles corrupted KD-tree interpolation near anatomically close regions
  * Fix multi-domain overlap when pre-aligned data skips grooming alignment (#2514)
  * Fix reflection being applied twice in global multi-domain ICP alignment
  * Fix PPCA noise variance dilution and null-space leakage in MorphologicalDeviationScore (#2495)
  * Fix fillHoles creating zero-area triangles
  * Fix crash when geodesic distance from landmarks is enabled without landmarks
  * Fix DeepSSM crash when training split is set to 0% (#2398)
  * Fix crash when mesh contains no cells during grooming


## ShapeWorks 6.6.1 - 2025-05

### Fixes
  * Fix loading of non-binary segmentations
  * Add padding for visualization of segmentation surfaces
  * Add Blue/Red color map for scalar visualization
  * Fix PCA/Group sliders when switching projects
  * Fix stats being reloaded when groups are changed
  * Fix a crash that can happen when changing projects while mesh warping
  * Turn off group animate checkbox when deactivating analysis module
  * Disallow network analysis when there are no scalar features
  * Auto adjust network analysis alpha when necessary
  * Add logging of groom and optimize parameters to file log
  * Fix itk image factory registration for network analysis with image based features
  * Added warning about inconsistent number of values in particle vector
  * Fix libomp.dylib install problem on mac arm64 
  * Update URL for UpdateChecker

## ShapeWorks 6.6.0 - 2025-05

![](../img/about/release6.6.png)

### What is new?
  * **ShapeWorks Back-end**
    * Improved support for varied image sizes in DeepSSM (#2218)
    * Faster and more robust neighborhood computation code in the optimizer (#2314)
    * Added Java bindings for ShapeWorks
    * Added Matlab bindings for ShapeWorks
    * Improve mesh domain memory usage (#2353)

  * **ShapeWorks Front-end**
    * Added new MONAI Label tool in Studio
    * Added basic segmentation tools in Studio
    * Modeling Shared Boundaries is now fully supported in Studio
    * Added ability to close a project
    * Added evaluation metrics and graphs for shape+scalar analysis (#2218)
    * Added feature to evaluate generalization and specificity using particle to surface distance (#2212)
    * Added ability to limit number of threads for grooming/optimization in Studio
    * Added ability to manually choose reference template mesh for mesh warping (#1085)


### Fixes
  * Fix bug in Studio where parameters are lost switching modules (#2263)
  * Fix problem where VTK DLL was being marked as a virus (#2308)
  * Fix problem loading certain kinds of NIFTI files (#2294)
  * Placing landmarks on very zoomed in anatomy, causes landmarks to be misplaced (#2346)
  * Studio crash when removing all shapes (#2354)
  * Fix Crash on exporting mesh from computed shape (#2335)
  * 



## ShapeWorks 6.5.1 - 2024-08

### Fixes
   * Fix VTK Python version for windows (#2308)
   * Fix some alignment issues in grooming
   * Fix crash during ICP alignment with multiple domains


## ShapeWorks 6.5.0 - 2024-03

![](../img/about/release6.5.png)

### What is new?
  * **ShapeWorks Back-end**
    * DeepSSM variants and losses (TL network and other options) (#1881)
    * Ability to use mesh scalar fields as correspondence attribute (#2081)
    * Tool to compute cortical thickness using surface and CT (#2103)
    * Tool to compute geodesic fields from landmarks (#2102) and use as a correspondence attribute
    * Ability to run geodesic distance on a decimated mesh to improve speed

  * **ShapeWorks Front-end**
    * Shape and Scalar Correlation / Prediction (2 Block PLS) (#985)
    * Particle Area Analysis (#2140)
      * Compute the mean and standard deviation of the area associated with each particle
    * Studio can now run models with fixed domains support
    * Studio can now exclude subjects from grooming/optimization
    * Free form constraints can now be applied from one shape to others
    * Improved Brightness and Contrast control for slice viewer
    * Cortical thickness values can be displayed as an inner contour for QA on slices (#2177)
    * Network and SPM1D Analysis
      * Statistically analyze feature map data using the relative size of the network of connected particles
    * DeepSSM Enhancements in Studio
      * Validation and Testing shapes/images are now held out from training grooming/optimization
      * Image registration is used to align Validation and Testing
      * Validation shapes have correspondence generated using fixed domains
      * Inference on new images can now be performed using an existing model

  * **User's Support**
    * macOS Silicon (arm64) support

### Fixes
  * Bug fix for very large covariance matrices (#2118)
  * Fix windows python multiprocessing
  * Fix bug when saving project after defining only 2 points of a plane (#2091)
  * Improved data augmentation API (#2072)


## ShapeWorks 6.4.2 - 2023-07-05

### Fixes

  * Fix python module versions preventing python import from working (#2104)

## ShapeWorks 6.4.1 - 2023-05-10

### Fixes

  * Fix grooming crash when there are free form constraints in an untitled/unsaved project (#2078)
  * Fix update checker potentially crashing (#2079)


## ShapeWorks 6.4.0 - 2023-05-05

![](../img/about/release6.4.png)

### What is new?
  * **ShapeWorks Back-end**
    * New shapeworks 'analyze' command for offline analysis of shape models
    * Improved free form constraints that now support doubly connected areas (e.g. donut-like)
    * Data Portal migrated to new ShapeWorks Cloud and swcc (ShapeWorks Cloud Client) tool
    * ShapeWorks can now be used as a 3rd party library ([details here](../dev/shapeworks-library.md))
    * Added support for 'save_init_splits' and 'checkpointing_interval' parameters in the project spreadsheet formats
    * Added new JSON based file format for storing ShapeWorks projects (swproj)
    * Added a unified logging library for ShapeWorks (spdlog)
    * Uniform numerical computation of specificity across platforms
    * Updated dependencies.  Python now at 3.9, PyTorch 1.11.0, VTK 9.1, ITK 5.2.1
  * **ShapeWorks Front-end**
    * Studio can now automatically check for updates and prompt the user to download them
    * Improved progress bar in Studio is more representative and also estimates time remaining
    * Added ability to arbitrarily scale difference arrows in Studio
    * Added file association support for swproj file extension on Windows and Mac
    * New multi-level analysis feature in Studio ([details here](../studio/studio-analyze.md#multi-level-pca))
    * Added ability to hide/show particles per domain
  * **User's Support**
    * Hip Use Case: The use case uses the hip joint to demonstrate the capability of ShapeWorks 
      to capture inter-domain correlations and interactions directly on triangular surface meshes. 
      The use case showcases calculating the alignment options available for multiple organ anatomies.
      ([details here](../use-cases/mesh-based/hip.md))
    * Added options to the incremental use case when run in --interactive mode, including sorting method, 
      initial model size, and incremental batch size. The sorting method determines how the shapes are sorted 
      to be added incrementally. There are three options: random, median, distribution.
      ([details here](../use-cases/multistep/incremental_supershapes.md))
    * [Python API documentation](../python/python-api.md) has been added to the ShapeWorks documentation site

### Fixes
  * Fix Studio python problem causing crash on group differences (#1781)
  * Fix Studio slow/hanging on certain free form constraints (#1817, #1801)
  * Fix crashes on certain projects (#1800, #1815)
  * Fix procrustes with multi-domain models (#1755)
  * Fixed crashes in groom due to multi-threading (#1944)

## ShapeWorks 6.3.2 - 2022-10-04
### Fixes

  * Fix install_shapeworks.sh on Linux (#1883)


## ShapeWorks 6.3.1 - 2022-07-22

### Fixes
  * Fix Studio python problem causing crash on group differences (#1781)
  * Fix Studio slow/hanging on certain free form constraints (#1817, #1801)
  * Fix crashes on certain projects (#1800, #1815)


---
## ShapeWorks 6.3.0 - 2022-06-09


![](../img/about/release6.3.png)

### What is new?
  * **ShapeWorks Back-end**
    * Added constraints functionality for the mesh domain both clipping and augmented lagrangian together with a flag to flip between the two options.
    * Group Difference Statistics in Python can now perform LDA.  The use case also demonstrates Linear Discrimination of Variation (LDA) for analyzing shape variation between the subgroups.
  * **ShapeWorks Front-end**
    * New selectable and configurable colormap support
    * Added new support for showing the difference to the mean for any given mesh (subjects or generated PCA mode positions)
    * Added new support for displaying multiple image types (e.g. original vs groomed) with individual opacity settings. Also ability to show surface to surface distance.
    * The multiple domains groom section has been upgraded to its own panel for better UI consistency. A new checkbox for applying grooming steps to all domains has been added to assist when many domains are in use
    * A new image export dialog as been added with various export options
    * PCA Montage and Fringe plot export.  Building on the image export dialog, the PCA Montage exporter allows you to create a multi-image montage across PCA modes.
    * Export scalar values: Addition export options have been added to export mesh scalars, particle scalars, and all subjects particle scalars.
    * Image volume support: New support has been added for displaying 2D slices from image volumes (e.g. CT/MRI)
    * Landmark placement UI in Studio, landmark registration, landmarks as initializers
    * Cutting planes UI in Studio: Added new support for defining and manipulating cutting planes
    * Free form constraints UI in Studio: Added new support for defining free form constraints
    * Procrustes scaling only mode: New support for running procrustes in a scaling-only mode has been added.
    * Good/bad particle display: The Particles Panel enabled the display of "good/bad particles" in ShapeWorks Studio.
    * Group LDA chart in Studio: Support for the group LDA chart has been added in Studio
  * **User's Support**
    * Added grooming steps to mesh-based use cases using the mesh Python API
    * Alignment transforms are now passed to the optimizer and used in optimization instead of being applied before optimization. This results in local particles in the original data's coordinate system, allowing for easier subsequent analysis
    * The use cases now use project spreadsheets in optimizations instead of XML files. This format is more interpretable and allows of better integration with Studio. The project sheets support multiple domains, fixed domains, constraints
    * The femur use case has been refactored into a single use case where alignment transforms and cutting plane constraints are passed in optimization.
    * Grooming added for multiple domain use cases. The pipeline demonstrates alignment w.r.t domain 1 ellipsoids.
    * DeepSSM Use Case:
        * The DeepSSM use case has been updated to demonstrate the full pipeline, including training data generation instead of relying on the femur use case to create a training shape model.
        * The use case now demonstrates how to optimize validation particles via fixed domain optimization where the training particles are unchanged.
        * Image-to-image registration tools have been added to prepare DeepSSM input images without requiring corresponding segmentations or meshes. This allows for true inference with DeepSSM.
    * Incremental Use Case:
        * A new use case has been added, demonstrating how a shape model can be optimized incrementally on 3D supershapes. This approach is beneficial when the cohort of shapes is very large, and single optimization would be slow, and when the dataset is small but contains a large amount of shape variation.
        * Functionality has been added to select the order of shape optimization based on the distance of each shape to all others in the cohort. This allows for particles to be fit to inlier shapes first, then outliers.
        * Documentation has been added that explains the use case and quantitatively demonstrates the benefit of incremental optimization.
    * Added a Studio use case for constraints and a pseudo-tutorial for it in the documentation.

### Fixes
  * Studio: TabWidget rendering on MacOS 11/12 fixed
  * Mesh::toDistanceTransform fixed
  * Studio: Fixed optimization abort not always aborting
  * Optimize: Fixed particle splitting for use with input transforms
  * Studio: Fix clamping of glyph size
  * Studio: Fix bug when groom output path is blank

  
---
## ShapeWorks 6.2.1 - 2022-01-07

### What is new?
  * **ShapeWorks Back-end**
    * Added new `isolate` functionality that isolates the largest object in a segmentation
    * Added remeshing using ACVD library
    * Added option to save mesh file as binary (default is ASCII)
    * Uniform transform interface added: ITK transforms can be applied to meshes and VTK transforms can be applied to images. 
  * **ShapeWorks Front-end**
    * Studio: Added convert to mesh pipeline for segmentation inputs (can run both image and mesh pipelines)
    * Studio: Added reflection, remeshing, image cropping, image resampling to grooming
    * Studio: New UI for grooming
  * **User's Support**
    * Updated `ellipsoid_mesh` use case to demonstrate mesh grooming
    * Combined the functionality of the three femur use cases - `femur`,`femur_mesh`,`femur_cut` into one use case. The `femur_cut` use case now demonstrates the process of grooming meshes and the associated images , optimization on meshes with a single cutting plane as a constraint.
### Fixes
  * Studio: Fixed display names in the corner (removing long paths)
  * Studio: Fixed recomputation of shape statistics upon re-running shape model and removing shapes


---
## ShapeWorks 6.2 - 2021-11-16

![](../img/about/release6.2.png)

### What is new?

#### ShapeWorks Back-end

* **New `Mesh` grooming tools:**  
The following grooming tools are supported from all three different interfaces - command line, C++ and Python:  
    - `curvature`: computes curvature (types include principal, gaussian, and mean curvature) of a given triangular mesh and returns a field that contains a scalar value for each mesh vertex. See [mesh-curvature]( ../tools/ShapeWorksCommands.md#mesh-curvature) to know about function parameters. 
    - `fixElement`: fixes element winding of a given triangular mesh as a quality control step for preparing meshes for shape modeling. See [fix-element](../tools/ShapeWorksCommands.md#fix-element) to know about function parameters.  
    - `geodesicDistance`: the computation of geodesic distances enables feature-based correspondences. Read this [paper](https://link.springer.com/content/pdf/10.1007/978-3-642-40763-5_3.pdf) for more details. Below are exemplar usage scenarios.    
        - `geodesicDistance (pointA, pointB)`: computes geodesic distance between 2 points on a triangular mesh. See [geodesic-distance](../tools/ShapeWorksCommands.md#geodesic-distance) to know about function parameters.  
        - `geodesicDistance (landmark)`: computes geodesic distances between all points on a triangular mesh to a given point (landmark). See [geodesic-distance-landmark](../tools/ShapeWorksCommands.md#geodesic-distance-landmark) to know about function parameters.   
        - `geodesicDistance (curve)`: computes geodesic distances between all points on mesh and set of points (curve)   
    `computeMeanNormals`: computes the average surface normal for each mesh vertex in a given set of triangular meshes with vertex-wise correspondences and returns a field containing a normal vector for each mesh vertex. See [mean-normals](../tools/ShapeWorksCommands.md#mean-normals) to know about function parameters. 

* **New `Mesh` query/operator tools:**  
The following tools are supported from all three different interfaces - command line, C++ and Python:    
    - `operator+=`: appends a mesh to an existing mesh. The result of this operator is a single mesh with a single vertex and face lists.
    - `closestPoint`: returns the closest point on a face in the mesh to a given point in space. See [closest-point](../tools/ShapeWorksCommands.md#closest-point) to know about function parameters. 
    - `closestPointId`: returns closest point id in the mesh to a given point in space   
    - `points`: returns matrix with number of points with (x,y,z) coordinates of each point   
    - `faces`: returns matrix with number of faces with indices of the three points from which each face is composed   
    - `getFace`: return indices of the three points with which the face at the given index is composed   

* **`Mesh` fields:** Added support for passing multi-valued fields in addition to scalar fields. Previously field operations such as `getField`, `setField` supported only single-value components. Now, these operations can be used for multi-valued components as well. This is useful for associated surface meshes with positional (i.e., spatially varying) features, e.g., application-specific features such as cortical thickness and bone density, and computationally driven features such as geodesics to anatomical landmarks, curvatures, and surface normals.   

* **Free-form constraints (FFCs):** FFCs support has been added. Added a unit test for FFCs, a typical sphere unit test with a constraint that cuts the sphere like a tennis ball grove. Also added a unit test with two domains, both spheres in different locations. The first sphere has one cutting plane and 25 sphere constraints, and the second sphere has one cutting plane and one free form constraint. See [Free-Form Constraints](../new/free-form-constraints.md) for more details.

#### ShapeWorks Front-end

* **Multiple domains in Studio:** Support for multiple alignment strategies is now present in Studio. It allows analysis with and without articulation with a choice of reference domain or global alignment. See [Multiple Domain Alignments](../studio/multiple-domains.md#multiple-domain-alignments)

* **New analysis features in Studio:** Shape evaluation charts for compactness, specificity, and generalization have been added. See for [Metrics Panel](../studio/getting-started-with-studio.md#metrics-panel) more details.

* **Usability features in Studio:** New usability features such as group p-value display, feature map scalar control, surface opacity controls on a per doamin basis, message history window, suppressible error dialog, narrow band optimization parameter, multiple domain expore options (combined and support) and allow initial landmark points. See [New in ShapeWorks Studio 6.2](../new/new-studio.md#usability-features) for more details.

#### User's Support

* **Shape cohort generation:** Added segmentation and image generation for 2D contour supershapes. See this [Jupyter Notebook](../notebooks/getting-started-with-data-augmentation.ipynb) for more details.

* **Analyzing the group differences:** A new use case has been added, demonstrating the functionality of shape statistics tools to perform hypothesis testing of group shape differences. See [Femur: Group Difference Statistics in Python](../use-cases/stats-based/femur-pvalues.md) for more details.   

* **Sub-sampling for multiple domains:** We can now perform subsampling for multiple domains data by combining the individual shapes from all the domains and generating combined shapes. We perform a clustering-based subset selection on the combined shapes so that the subset is representative of the entire dataset and all domains. The representative subset of the specified sample size will be helpful to run through the SSM pipeline so that the use case runs faster and uses less memory.

* **API reference in Documentation:** Information about different classes (e.g Image), functions (e.g Image::antialias), function parameters, function return types in C++ API has been added. Check out [Groups](http://sciinstitute.github.io/ShapeWorks/api/Modules/index_groups.html), [Classes](http://sciinstitute.github.io/ShapeWorks/api/Classes/index_classes.html), [Namespaces](http://sciinstitute.github.io/ShapeWorks/api/Namespaces/index_namespaces.html), [Files](http://sciinstitute.github.io/ShapeWorks/api/Files/index_files.html) for more details.

#### Deep Learning

* **DeepSSM in Studio:** The ability to run DeepSSM has been added to Studio. See [DeepSSM in Studio](../studio/deepssm-in-studio.md) for more details.

### Improvements

#### ShapeWorks Back-end

* **Safe construction of `Image` instances in Python:** Images can now be safely constructed without copying and passed without copying from/to Python. In particular, passing Images for rendering using `pyvista` is now transparent and copy-free (note: copying is still supported if necessary). A [Jupyter Notebook](../notebooks/array-passing-without-copying.ipynb) was added to demonstrate `Image` initialization and passing.

* **Efficient data sharing between Python and C++:** Added efficient sharing of large data between Python and C++ (for both `Mesh` fields and `Image` data) that enables Python tools which access `Mesh` fields or `Image` data for visualization and analysis, or wish to create an Image or add fields from NumPy to a `Mesh`, to do so with optimal efficiency without fear of memory leak due to mishandled transfers. 

* **Improved Python APIs:** `Coordsys` of images in Python can now be set using `setCoordsys`. Fixed Python bindings and improved interactive help where necessary. More efficient conversion of shapeworks `Mesh` in Python to vtk mesh by creating a `PolyData` instead of performing IO operations.

* **Transforms in `Image` and `Mesh` API:** Separate transforms such as center of mass, rigid registration and thin plate spiline can be created. They are passed efficiently and transparently between Python and C++. These transform functions create and accept numpy arrays instead of using proprietary transform type in the Python API. A jupyter notebook was to demonstrate this for [images](../notebooks/create-and-apply-image-transforms.ipynb) and [meshes](../notebooks/create-and-apply-mesh-transforms.ipynb). 

* **Optimizer exports alignment transforms:** Write individual procrustes transforms. The ShapeWorks `Optimizer` can now export individual procrustes transform files if requested. Use the xml tag `<write_transform_files> 1 </write_transform_files>` to enable it. Additionally, for project spreadsheets (e.g., Studio), individual procrustes transforms will be added as additional columns in the data sheet. See [Optimize](../workflow/optimize.md) for more details.

* **Improved testing:** More robust testing of Python tests was achieved by adding code to ensure that all tests are performed for all functions, whereas before the test failure was reported immediately without testing if any related functions failed. Concrete seeding of random number generators (only for testing) is utilized to ensure objective comparison of results across all platforms. Improved verification of use case testing by comparing shape statistics compactness, generalization, and specificity against a good shape model instead of checking for a file. A log file (`verify.log`) is written that contains the use case outputs and summary.

#### User's Support

* **Use cases:** Added `--mesh_mode` option to image-based use cases. When running in mesh mode, after grooming segmentations, distance transforms are converted to meshes, and optimization is done directly on meshes, saving memory footprint and allowing the usage of geodesic distances for particle repulsion. This enables improved modeling for thin structures and high curvature regions. See [Use Case Documentation](../use-cases/use-cases.md#use-cases-arguments) for more details. 

* **Improved use cases documentation:** Restructured use cases documentation to reduce repetition and better highlight the focus and differences of each demonstration. Added relevant documentation links for every step and parameter in use case descriptions. Reorganized use case documentation based on category (i.e., mesh-based, constraint-based, etc.). See [Getting Started with Use Cases](../use-cases/use-cases.md) for information on running use cases and [Examples](../getting-started/examples.md) for an overview of released use cases. More explanation of interpreting modes of variation in [Shapes. What & From Where?](../getting-started/shapes.md).

* **Restructured `ellipsoid_evaluate` use case:** The computation time for calculating specificity, compactness, and generalization metrics have been dramatically reduced. A 50X speedup was experienced when calculating evaluation metrics for all modes for a dataset with 75 shapes, each with 1024 particles. We can now calculate the evaluation metrics for all the modes or query the values for a specified mode. The use case has been modified to demonstrate these functionalities. See [Ellipsoid: Shape Evaluation in Python](../use-cases/stats-based/ellipsoid-evaluate.md) for more details.


### Fixes

#### ShapeWorks Back-end

* **Memory leak:** Fixed memory leak issues in `FEMesh` operations

#### ShapeWorks Front-end

* **Fix processing of all orientation images:** We have fixed ShapeWorks to handle all orientations of images. Previously, only a subset (such as RAI) was fully compatible with all tools. 

---
## ShapeWorks 6.1 - 2021-06-28

![](../img/about/release6.1.png)


### What is new?


#### ShapeWorks Back-end

* **Improved shape models for convoluted structures:** Geodesic distance-based repulsion is now supported for mesh domains. This improves results on structures with thin and/or convoluted features at the cost of increased memory and runtime. Refer to the `thin_cavity_bean` use case for an example.
* **Optimizing shape models on contours:** N-dimensional contour domains are now supported in ShapeWorks. Refer to the `supershapes_1mode_contour` use case for an example.
* **Robust and scalable primitive-based constrained surface sampling:** Constraints are now implemented by turning the problem into an unconstrained optimization using the augmented lagrangian inequality formulation. The new implementation supports both cutting planes and spheres. It also supports multiple constraints per domain/shape with different types.
* **Consolidated library for shape statistics:** The `shapeworks` computational library is updated to include refactored code for shape statistics, including functions to read particle files and compute eigenvectors, eigenvalues, and PCA loadings. 


#### ShapeWorks Front-end

* **Grooming support for meshes in Studio:** Multiple grooming features for mesh domains are added to Studio, including two methods for mesh smoothing, hole filling, mesh centering, and iterative closest point for rigid pre-alignment with automated reference shape selection.
* **Multiple domains support in Studio:** Multiple domains are added to Studio where shape models are optimized in the given domains' shared/joint shape spaces to capture inter-domains correlations and interactions. The way multiple domains are implemented allows for an arbitrary number of domains as long as all shape samples in a given cohort have the same domains. Furthermore, the multiple domain support enables modeling scenarios with mixed-type domains (e.g., meshes and contours).
* **Python APIs for shape statistics:** Python APIs for principal component analysis (PCA) are added for shape statistics. These APIs include reading particle files and computing eigenvectors, eigenvalues, and PCA loadings. See `ellipsoid_pca` for a demonstrating example.


<!--#### Deep Learning & Shape Modeling-->


#### User's Support

* **Multi-domain shape cohort generation:** Ellipsoid joint generation is added to ShapeWorks' cohort generator python module. Shape cohorts with multiple domains can be generated with options to control the distance separating the domains and modes of variations (size/rotation). These cohorts can be used for troubleshooting multiple domain shape modeling workflows.

* **New use cases:** A new use case (`ellipsoid_pca`) demonstrating the usage of the new PCA tools is added. The `thin_cavity_bean` use case is added to demonstrate geodesic distance-based particle-to-particle interactions to demonstrate improved shape statistics and surface sampling for thin and convoluted structures. The `supershapes_1mode_contour` use case is added to demonstrate shape modeling using contour domains. Another two new use cases, `ellipsoid_multiple_domain` and `ellipsoid_multiple_domain_mesh`, are added to demonstrate a typical shape modeling workflow for multiple domains using binary segmentations and surface meshes, respectively.


### Improvements


#### ShapeWorks Back-end

* **Particle splitting is agnostic to constraints:** Particle splitting and constraints will no longer require that no particle violates constraints. It will work even if a particle violates a constraint. Multiple unit tests are added.
* **Mesh reconstruction for multiple meshes:** The warp-mesh command is extended to work with multiple meshes at the same time with the same reference mesh and points.
* **Improvements to the `Image` and `Mesh` libraries:** Exact specification of crop regions and clip plane for both images and meshes are enabled.
* Better error detection and handling.
* More robust automated testing to ensure improvements do not break existing functionality.

 
#### ShapeWorks Front-end

* **Multiple domain support:** `OptimizeUtils` and `AnalyzeUtils` are updated to handle multiple domain datasets.
* **Restructured use cases:** Depreciated `GroomUtils`, `CommonUtils`, and `EvaluationUtils`. All use cases are restructured to make the grooming steps more transparent and demonstrate the usage of Python APIs with inline documentation. 
* **Improved ShapeWorks Python module library coverage:** The entire ShapeWorks library framework now accessible via Python bindings. 
* **Python types support in ShapeWorks Python module:** ShapeWorks Python module uses generic Python types (e.g., numpy, arrays, lists) rather than opaque wrappers for parameters to/from ShapeWorks objects. It is now possible to instantiate shapeworks.Image from a numpy array. One can now request raw image data as a numpy array. 
* **Safe dot-chain operations in ShapeWorks Python module:**  The “dot chain” operations are now safely enabled (e.g., `img.translate([tx, ty, tz]).rotate(45, shapeworks::Z).scale([sx, sy, sz))`)
* **`RunUseCase` improvements:** `RunUseCase` no longer requires `--use_case` before the use case name. This makes it simpler to use since omitting a use case name immediately prints help, which itself shows the list of use cases as a required argument rather than listing them with the other optional args. `RunUseCase` no longer accepts paths to shapeworks executables or Python modules. All of these are in the user's conda environment, or set using the `devenv` for testing by developers.


#### Deep Learning & Shape Modeling

* **Refactored DeepSSM:** Defined a config file for DeepSSM parameters that are used in training and testing. This will be helpful for parameter tuning, model comparison, and adding additional functionality and parameters to DeepSSM.
* **DeepSSM with fine-tuning:** A fine-tuning option has been added to DeepSSM. This allows the model to learn the mapping between the PCA space to the correspondence point space, improving accuracy.
* **Improved DeepSSM evaluation:** DeepSSM evaluation has been adapted to use ShapeWorks mesh warp function and Python binding mesh distance function.
* **DeepSSM on both GPU and CPU:** The DeepSSM use case has been adapted to run on both GPU and CPU. It is considerably faster on GPU but no longer exits when running on CPU.


#### User's Support

* **Improved documentation:** More clear documentation both from Python, the command line, and online are added.
* **Improved notebooks:** Notebooks are significantly simplified by moving helper functions into the ShapeWorks Python module, reducing redundant information, and using only the PyVista library for visualization. 
* **Improved installation:** Users no longer are required to modify PATHs or pass parameters to find executables or import the ShapeWorks Python module. Installation works even if non-standard installation directories are used and it works on all platforms.
* **New shapeworks environments can now be created using `install_shapeworks [name]`:** This supports multiple installations on the same platform, where users can change installation just by activating a different conda environment.
* **Clean installation for ShapeWorks Python module:** ShapeWorks Python module is now seamlessly installed as part of ShapeWorks suite installation on all platforms. The Python module no longer requires any special path modifications to import. 

### Fixes

#### ShapeWorks Back-end

* **Image to Array:** ShapeWorks image functionality is fixed such that an image can be successfully converted to a numpy array and back to a ShapeWorks image. 

#### ShapeWorks Front-end

* **Notebook visualization:** Volume renderings using ITK Widgets were causing notebooks to crash on some platforms. The notebooks are now updated to no longer use ITK Widgets for visualization and instead use the more robust and stable PyVista library. 
* **Use case file writing:** RunUseCase.py has been updated to check that the current folder is writable before proceeding so that use case output can be saved. 

#### Deep Learning & Shape Modeling

* **DeepSSM evaluation:** The DeepSSM evaluation step in the use case is updated to use ShapeWorks mesh distance rather than the deprecated SurfaceToSurfaceDistance command. 

---
## ShapeWorks 6.0 - 2021-03-30

![](../img/about/release6.0.png)

### What's New

#### User's Support

* **New discussion forum:** We started an online discussion forum ([shapeworks.discourse.group](https://shapeworks.discourse.group/)). This forum is a place for ShapeWorks users to discuss how to customize shape modeling workflows for their own use cases, troubleshoot issues end-users facing when using ShapeWorks, keep track of suggestions to improve the software and documentation, and ensure awareness of the latest ShapeWorks tools within the research community. 
* **Tiny tests for use cases:** All use cases now have a tiny test that can be run using the `--tiny_test` option. When the tiny test is run, only the data necessary for the test is downloaded rather than all of the data.
* **Running use cases on subsets:** All of the use cases (mesh or segmentation based) can now be run on a subset of the data using the `--use_subsample` option. Note that the entire dataset is downloaded in this case so that a subset that is representative of the entire dataset can be selected.
* **Generating shape cohorts:** Example shape cohorts with analytic correspondences can now be generated using the ShapeWorks package `GenerateShapeCohort`. Currently, cohorts of parameterized ellipsoids or supershapes can be generated. Options are available to specify the degree to which the cohort is groomed (i.e., a cohort can be generated to be in alignment or misaligned in various ways). These cohorts can help with troubleshooting the shape modeling workflow.
* **Notebook demonstrating cohort generation:** A [Jupyter notebook](http://sciinstitute.github.io/ShapeWorks/notebooks/tutorials/getting-started-with-shape-cohort-generation.ipynb) was added that demonstrates how to use GenerateShapeCohort.

<!--* **Interactive Jupyter notebooks:** We developed a set of Jupyter notebooks to interactively demonstrate the usage of ShapeWorks Python APIs. These notebooks enable users to explore their data before just throwing it all in a huge batch job. We also added notebooks that reflect the thought process to learn about shapeworks classes/functions. See [ShapeWorks in Python](http://sciinstitute.github.io/ShapeWorks/new/shapeworks-python) for more details. -->


#### ShapeWorks Back-end

* **Support for use_normals with meshes:** Added support for surface normals when optimizing directly on meshes. This results in improved shape models on thin domains. See [ShapeWorks Directly on Meshes](http://sciinstitute.github.io/ShapeWorks/new/sw-meshes) for more details.

* **Consolidation of mesh-based grooming tools:** Updated the `shapeworks` API to include mesh-based grooming tools (smooth, decimate, invert normals, reflect, alignment, fill holes, probe volume at mesh vertices, clip, translate, scale, bounding box, quality control, surface to surface distance, to image and to distance transform). Added mesh-based query tools (center, center of mass, number of points, number of faces, get field names, set field, get field, set field value, get field value, get field range, get field mean, get field std and comparison). This includes a full complement of unit tests.

<!-- * **New Python ShapeWorks API:** In addition to the command line and C++ interface, there is a Python interface for existing image-based, segmentation-based, and mesh-based grooming tools and query tools. This includes a full complement of unit tests. -->


#### All-in-one Studio Front-end

* **Mesh support in Studio:** Added support for mesh inputs with minimal grooming. See [New in ShapeWorks Studio](http://sciinstitute.github.io/ShapeWorks/new/new-studio#mesh-support) for more details.
* **New and faster surface reconstruction:** Added a new surface reconstruction method with support for both mesh or image inputs. This method is much faster and is the new default. See [New in ShapeWorks Studio](http://sciinstitute.github.io/ShapeWorks/new/new-studio#mesh-support) for more details.
* **Feature maps support for meshes:** Added support for loading and displaying scalar values from mesh inputs. See [New in ShapeWorks Studio](http://sciinstitute.github.io/ShapeWorks/new/new-studio#mesh-support) for more details.
* **User help in Studio:** Added user interface tooltips and Help->Keyboard shortcuts.
* **Detailed optimization progress:** Added particle count, initialization/optimization phase, and iteration count on the status bar in addition to the progress bar. (user feature request)
* **Enabled aborting grooming:** Added ability to abort grooming step.


#### Deep Learning & Shape Modeling

* **DeepSSM now saves both the "best" and "final" model:** The final model is saved after all training epochs have run. The best model is saved after the epoch that had the lowest prediction error on the validation set. The best model makes use of early stopping to prevent overfitting.
* **Visualization of DeepSSM errors:** The error meshes that are output from running the DeepSSM use case can now be visualized in Studio. These meshes have a distance scalar field that captures the distance between the true and predicted mesh. To view in Studio simply run: `ShapeWorksStudio path/to/error/mesh.vtk`.
* **Data augmentation handles modeling scenarios that need Procrustes alignment:** Data augmentation can now be run on a dataset for which Procrustes was used in optimization. When both the local and world .particle files are passed as arguments for data augmentation, the translation is accounted for in the augmented data.
* **Visualizing data augmentation:** Parallel violin plots are used to compare the distribution of real and augmented data visually.
* **Demonstrating data augmentation:** A [Jupyter notebook](http://sciinstitute.github.io/ShapeWorks/notebooks/tutorials/getting-started-with-data-augmentation.ipynb) that demonstrates the data augmentation process has been added. In this notebook, parallel violin plots are used to compare the distribution of real and augmented data visually.



### Improvements

#### User's Support
* **Improved Python grooming utils:** GroomUtils.py now uses Python binding rather than calling command-line tools.

#### ShapeWorks Back-end

* **Enable multi-threading on Mac platforms:** Switched from OpenMP to TBB (thread building blocks), allowing multithreading on Mac. Performance improvements include a ~4x speedup on Mac laptop and same speed or better on Linux/Windows.
* **Performance improvements in `shapeworks optimize`:** ~20% faster optimization in mesh and image domains by replacing specific data structures (that were initially in place to allow interactive removal of particles during the optimization). ~50% faster optimization in mesh domain by caching nearest-triangle lookups.


#### All-in-one Studio Front-end

* **Improved Studio viewer:** Added ability to use 2 viewers (in between 1 and 4). Added ability to choose orientation marker (medical, triad) and location (corner).
* **Improved Studio interface:** Added new checkbox for automatic glyph sizing. Added support for drag and drop of images and meshes. Scalar bar color is now opposite of background color (e.g., when the background is white, the text should be dark) (user request).
* **Improved responsiveness:** Improved particle shape statistics computation speed. Improved user interface responsiveness during optimization. Improved distance transform loading for surface reconstruction.
* **Improved error handling:** Enhanced error handling and graceful reporting of errors such as attempts to write/save to read-only directories and filesystems.


#### Deep Learning & Shape Modeling

* **More control on data augmentation:** In data augmentation, the user can now either specify how many PCA components to retain in embedding OR what percentage of population variability to retain. For example, suppose the user specifies that 95% of population variability should be kept. In that case, the number of components will be automatically selected such that less than 5% of shape variation is lost in embedding.


### Fixes

<!--#### User's Support
-->

#### ShapeWorks Back-end

* **Replaced mesh library:** Replaced backend mesh library to fix bugs that caused optimizer crashing when optimizing particles directly on meshes.
* **Gradient of normals for image domain:** Corrected a long-standing bug where we used the hessian in place of the gradient of the normal. If you have an existing use case with use_normals enabled, the normal weighting may have to be adjusted.
* **Cutting planes constraints for mesh domains:** Fixed a bug in the integration of mesh domains with cutting planes constraints, where the optimization gets stuck due to the fact that constraints get violated when not being considered by geodesic walks.


#### All-in-one Studio Front-end

* **Fixed bugs in Data:** Fixed a bug when adding and removing shapes. Studio now appends `.xlsx` when saving a project file.
* **Fixed bugs in Optimize:** Studio optimize default for initial relative weighting is smaller than relative weighting to enable a better surface sampling during initialization. Enable file menu when the optimization is aborted.
* **Fixed bugs in Analyze:** Limit PCA modes to the number of samples - 1. Surface reconstruction for spheres is fixed. Fixed a bug that produced blank screens and error messages on the consoles when switching out of analysis while PCA animation is running. Fixed a sample display bug that occurred when loading XML project for analysis and exploring individual samples after switching to PCA animation.


<!--#### Deep Learning & Shape Modeling-->


-------------------------------------------------------------------------------------------------------------------------
## ShapeWorks 5.5.0 - 2020-10-15

![](../img/about/release5.5.png)

### What's New


#### User's Support

* **Revamped documentation:** [New documentation](http://sciinstitute.github.io/ShapeWorks) to support both end-users and open-source developer community in one easily navigable place. This documentation includes background information about statistical shape modeling, the scientific premise of ShapeWorks, and how to get started. It also demonstrates the latest software features, exemplar use cases, and instructions to build/install ShapeWorks.

* **Optimized shape models for use cases:** All datasets on the [ShapeWorks Data Portal](https://girder.shapeworks-cloud.org/) now have the shape model output from running the use cases with a corresponding `analyze.xml` for launching Studio. Users can `cd` to where the data is extracted and call `ShapeWorksStudio analyze.xml` to visualize these shape models.


#### ShapeWorks Back-end

* **ShapeWorks directly on meshes:** ShapeWorks now supports particle optimization directly on triangular surface meshes. This mesh support also enables working with open meshes without additional user inputs. See [ShapeWorks Directly on Meshes](http://sciinstitute.github.io/ShapeWorks/new/sw-meshes) for more details. For exemplar use cases, see [Femur Mesh: SSM directly from meshes](http://sciinstitute.github.io/ShapeWorks/use-cases/femur-mesh) and [Lumps: SSM directly from meshes](http://sciinstitute.github.io/ShapeWorks/use-cases/lumps) to learn how to get started. *This mesh support allows for significant memory savings (9.2GB to 53MB in the femur use case)*.

* **New ShapeWorks API:** Consolidation of image-based and segmentation-based grooming tools that creates a stable and reusable API making it much easier and more flexible for users to groom their datasets. This includes a full complement of unit tests. See [ShapeWorks API](http://sciinstitute.github.io/ShapeWorks/new/shapeworks-api) for more details.

#### All-in-one Studio Front-end

* **Feature maps support:** Studio supports the integration of 3d volume feature maps to map imaging data to the optimized shape model. See [New in ShapeWorks Studio](http://sciinstitute.github.io/ShapeWorks/new/new-studio#feature-maps) for more details.

* **New interface for group analysis:** Studio supports group definitions from spreadsheets. The new interface supports multiple group sets within the same project file and categorical groups compared to the old binary groups (i.e., yes/no) setting. See [New in ShapeWorks Studio](http://sciinstitute.github.io/ShapeWorks/workflow/analyze#group-differences) for more details.

* **User notes in Studio:** Studio stores/loads a rich text notes section in the spreadsheet.

#### Deep Learning & Shape Modeling

* **New Python package for model-based data augmentation:** A Python package for data augmentation has been added. See [Data Augmentation for Deep Learning](http://sciinstitute.github.io/ShapeWorks/deep-learning/data-augmentation) for more details.

* **DeepSSM Python package:** A Python package has been added for a deep learning framework that estimates statistical representations of shape directly from unsegmented images once trained. See [SSMs Directly from Images](http://sciinstitute.github.io/ShapeWorks/deep-learning/deep-ssm) for more details. 

* **New DeepSSM use case:** We added a new use case called `deep_ssm` that demonstrates data augmentation and deep learning on the femur data. See [Femur SSM Directly from Images](http://sciinstitute.github.io/ShapeWorks/use-cases/deep-ssm-femur) for more details. 


### Improvements

#### User's Support

* **Improved data/output organization for use cases:** Use case organization has been updated such that downloaded data goes into one folder (`ShapeWorks/Examples/Python/Data/`) and use case output goes into another (`ShapeWorks/Examples/Python/Output/`). This organization will avoid re-downloading use case datasets if the user deleted the output folder. 

* **Enable only-shape data for the femur use case:** Femur use case demonstrates the processing workflow starting from surface meshes and can now be run without grooming images (in case they are not available). To groom with images, use the `--start_with_image_and_segmentation_data` tag. If this tag is not included, images will not be used in grooming.

#### ShapeWorks Back-end

* **Improved constrained particle optimization:** An improved implementation for cutting planes that support single and multiple cutting planes per sample has been added. This can be used in modeling scenarios where statistical modeling/analysis is needed for a region-of-interest on the anatomy/object-class at hand without having to affect the input data. See [Ellipsoid: Cutting Planes](http://sciinstitute.github.io/ShapeWorks/use-cases/ellipsoid-cutting-planes) and [Femur with Cutting Planes](http://sciinstitute.github.io/ShapeWorks/use-cases/femur-cutting-planes) for exemplar use cases.


#### All-in-one Studio Front-end

* **Improved interface design for Studio:** User interface improvements to Studio have been added. These improvements include collapsable analysis panels to improve screen usability, a cleaner file menu, an about box that shows website information and software version, and a splash screen that enables the opening of new/recent projects.


### Fixes

#### ShapeWorks Back-end

* **Constraint-aware particles initialization and optimization:** The initialization and optimization steps now respect the user-defined constraints when using signed distance transforms. Hence, at no point, particles will violate the constraints, allowing for arbitrarily defined cutting planes. 

* **Constraint-aware particles splitting:** Added constraint aware particle splitting for signed distance transforms. The particle splitting only occurred towards a single quadrant. This is fixed by allowing particle splits to shift in a different direction for each particle in every domain.

* **Constraint-aware particle projection:** Projecting particles on the surface while manipulating/optimizing particle position now respects the user-defined constraints.

-------------------------------------------------------------------------------------------------------------------------
## ShapeWorks 5.4.1 - 2020-06-15

### Fixes
* **ShapeWorks Studio:** Fixed crash when importing data on a new/blank project.	

-------------------------------------------------------------------------------------------------------------------------
## ShapeWorks 5.4.0 - 2020-06-10

### What's New

* **New, flexible ShapeWorks project file format:** New spreadsheet (XLSX) based project file format that can easily handle multiple shape modeling scenarios. It is now fully integrated into Studio. See the ellipsoid studio example in `Examples/Studio/ellipsoid.xlsx` for an example.
* **Exporting shape parameters:** Added PCA Raw Component Score Export to Studio.
* **New Getting Started documentation:** New [Getting started](../getting-started/workflow.md) documentation goes over shape modeling workflow documentation, different ShapeWorks interfaces with a video illustration for Studio.
* **Lower memory footprint and faster optimization:** ShapeWorks is now using [OpenVDB](https://www.openvdb.org/), a more memory-efficient data structure, for signed distance transforms. Along with other refactoring and code optimizations, ShapeWorks now uses *85% less memory* (from 57.09GB to 9.67GB in one use case). Additionally, the particle optimizer is now *2X faster*.
* **Automated development builds:** We now offer up-to-date development binary builds that track the master branch, available [here](https://github.com/SCIInstitute/ShapeWorks/releases). Please understand that these are in-progress development builds, not official releases.

### Improvements

* **Improved scalability for Studio:** Files now loaded on-demand as necessary.
* **Restructured datasets portal:** Better and more consistent directory structure for use cases datasets. See [datasets guidelines](../dev/datasets.md) for more details. Visit our [ShapeWorks Portal](https://girder.shapeworks-cloud.org) to register and download datasets to run [use cases](../use-cases/use-cases.md).
* **Lower memory footprint for estimating correspondences for new shapes on existing shape models:** For <fixed_domains> usage, only distance transforms for the new shapes will be loaded.
* **Improved use case documentation:** Better documentation for the [RunUseCase](../use-cases/use-cases.md) input arguments.
* **Documentation for running existing shape models:** Added [instructions](../use-cases/use-cases.md#running-subsequent-analysis) on how to load a pre-trained shape model without running the full pipeline.
* **Consistent cross-platform splitting direction:** Correspondence point splits take a random direction, but are now consistent and repeatable across platforms for reproducible shape models.

### Fixes
* **Mesh export in Studio:** Changed exported meshes to be compatible with CloudCompare

-------------------------------------------------------------------------------------------------------------------------
## ShapeWorks 5.3.0 - 2020-02-20


### What's New

* Use cases: Added fixed domains use case that demonstrates adding a single shape to an existing shape model
* Use cases: Added ellipsoid evaluation use that demonstrates the quantitative evaluation of the ellipsoid
* New commands: Added commands to the `shapeworks` executable to quantitatively evaluate shape models: read-particle-system, compactness, generalization, specificity
* New shapeworks executables commands: read-image, write-image, antialias, isoresample, binarize, recenter-image, pad.
* New build method: Separate build_dependencies script (see Documentation/Build/BUILD.md)

### Improvements
* Use cases: Updated femur use case with an interactive cutting plane selection
* Studio: Replaced bar chart with explained variance chart


-------------------------------------------------------------------------------------------------------------------------
## ShapeWorks 5.2.2 - 2020-01-09

### Fixes

* Returned to superbuild.sh build process
* Fixed non-Qt build
* Fixed Windows conda_installs.bat
* Studio: Fixed import and processing of non-RAI image volumes
* Studio: Fix centering of groomed and reconstructed volumes

-------------------------------------------------------------------------------------------------------------------------
## ShapeWorks 5.2.1 - 2019-11-09

### Fixes

* Fix examples, binaries

-------------------------------------------------------------------------------------------------------------------------
## ShapeWorks 5.2.0 - 2019-11-07

### What's New

* Studio: Added live particle optimization updates
* Studio: Added "Stop optimization" button
* Use cases: Added a femur use case that demonstrates grooming surface meshes along with imaging data for shape modeling
* Use cases: Added a left atrium use case that demonstrates grooming images data along with shape data and build multi-scale shape models
* Use cases: New portal downloadable example data (ellipsoid, left atrium, and femurs)
* Windows installer and binary releases for Mac and Linux
* CMake-based superbuild with all dependencies built automatically

### Improvements

* Studio: Added support for reading View2 parameter files
* Studio: Added legacy (View2) surface reconstructor
* Studio: Replaced optimization library with same used by ShapeWorksRun

### Fixes
* Studio: Fixes crashes on exit during optimizations (clean shutdown of threads)


