#include "MeshUtils.h"

#include <Logging.h>
#include <igl/matrix_to_list.h>
#include <vtkArrowSource.h>
#include <vtkCellData.h>
#include <vtkCellLocator.h>
#include <vtkCleanPolyData.h>
#include <vtkDoubleArray.h>
#include <vtkGenericCell.h>
#include <vtkIdList.h>
#include <vtkIterativeClosestPointTransform.h>
#include <vtkLandmarkTransform.h>
#include <vtkLookupTable.h>
#include <vtkNamedColors.h>
#include <vtkPointData.h>
#include <vtkPolyDataConnectivityFilter.h>
#include <vtkPolyDataMapper.h>
#include <vtkRenderWindow.h>
#include <vtkRenderWindowInteractor.h>
#include <vtkRenderer.h>
#include <vtkTransformPolyDataFilter.h>
#include <vtkTriangleFilter.h>

#include "StringUtils.h"
#include "Utils.h"

// boundary loop extractor libraries
#include <igl/boundary_loop.h>
#include <vtkCellArray.h>
#include <vtkLine.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkSmartPointer.h>
#include <vtkTriangle.h>
#include <vtkMath.h>
#include <vtkFeatureEdges.h>

#include <algorithm>
#include <array>
#include <vtkXMLPolyDataWriter.h>

#include <iostream>
// shared boundary extractor libraries
#include <igl/AABB.h>
#include <igl/remove_unreferenced.h>

#include <numeric>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// tbb
#include <tbb/parallel_for.h>

namespace shapeworks {
// locking to handle non-thread-safe code
static std::mutex mesh_mutex;

//! Return a random subset of size num from 0 to max-1
static std::vector<int> get_random_subset(int num, int max) {
  // Seed the random number generator
  std::mt19937 rng(42);

  // Generate indices from 0 to max-1
  std::vector<int> all_indices(max);
  std::iota(all_indices.begin(), all_indices.end(), 0);

  // Shuffle the indices
  std::shuffle(all_indices.begin(), all_indices.end(), rng);

  // Take the first n elements as the random subset
  std::vector<int> random_subset(all_indices.begin(), all_indices.begin() + num);

  return random_subset;
}

const vtkSmartPointer<vtkMatrix4x4> MeshUtils::createICPTransform(const Mesh source, const Mesh target,
                                                                  Mesh::AlignmentType align, const unsigned iterations,
                                                                  bool meshTransform) {
  if (source.numPoints() == 0 || target.numPoints() == 0) {
    SW_WARN("Empty mesh in createICPTransform: source has {} points, target has {} points - returning identity",
            source.numPoints(), target.numPoints());
    vtkSmartPointer<vtkMatrix4x4> identity = vtkSmartPointer<vtkMatrix4x4>::New();
    identity->Identity();
    return identity;
  }

  vtkSmartPointer<vtkIterativeClosestPointTransform> icp = vtkSmartPointer<vtkIterativeClosestPointTransform>::New();
  icp->SetSource(source.getVTKMesh());
  icp->SetTarget(target.getVTKMesh());

  if (align == Mesh::Rigid) {
    icp->GetLandmarkTransform()->SetModeToRigidBody();
  } else if (align == Mesh::Similarity) {
    icp->GetLandmarkTransform()->SetModeToSimilarity();
  } else {
    icp->GetLandmarkTransform()->SetModeToAffine();
  }

  icp->SetMaximumNumberOfIterations(iterations);
  if (meshTransform) icp->StartByMatchingCentroidsOn();
  icp->Modified();
  icp->Update();

  vtkSmartPointer<vtkTransformPolyDataFilter> icpTransformFilter = vtkSmartPointer<vtkTransformPolyDataFilter>::New();
  icpTransformFilter->SetInputData(source.getVTKMesh());
  icpTransformFilter->SetTransform(icp);
  icpTransformFilter->Update();

  vtkSmartPointer<vtkMatrix4x4> m = vtkMatrix4x4::New();
  if (meshTransform) {
    m = icp->GetMatrix();
  } else {
    vtkMatrix4x4::Invert(icp->GetMatrix(),
                         m);  // It's inversed because when an image is transformed,
    // a new image is created in the target space and samples through the transform back to the original space
  }

  return m;
}

Mesh MeshUtils::create_mesh_from_file(std::string filename, double iso_value) {
  bool is_mesh = false;
  for (auto& type : shapeworks::Mesh::getSupportedTypes()) {
    if (StringUtils::hasSuffix(filename, type)) {
      is_mesh = true;
    }
  }

  bool is_image = false;
  for (auto& type : shapeworks::Image::getSupportedTypes()) {
    if (StringUtils::hasSuffix(filename, type)) {
      is_image = true;
    }
  }

  if (is_mesh) {
    return Mesh(filename);
  } else if (is_image) {
    return Image(filename).toMesh(iso_value);
  } else {
    throw std::invalid_argument("Unsupported file type");
  }
}

Mesh MeshUtils::threadSafeReadMesh(std::string filename) {
  std::scoped_lock lock(mesh_mutex);
  Mesh mesh(filename);
  return mesh;
}

void MeshUtils::threadSafeWriteMesh(std::string filename, Mesh mesh) {
  std::scoped_lock lock(mesh_mutex);
  mesh.write(filename);
}

PhysicalRegion MeshUtils::boundingBox(const std::vector<std::string>& filenames, bool center) {
  if (filenames.empty()) throw std::invalid_argument("No filenames provided to compute a bounding box");

  Mesh mesh(filenames[0]);
  PhysicalRegion bbox(mesh.boundingBox());

  for (auto& filename : filenames) {
    Mesh mesh(filename);
    bbox.expand(mesh.boundingBox());
  }

  return bbox;
}

PhysicalRegion MeshUtils::boundingBox(const std::vector<std::reference_wrapper<const Mesh> >& meshes, bool center) {
  if (meshes.empty()) throw std::invalid_argument("No meshes provided to compute a bounding box");

  PhysicalRegion bbox(meshes[0].get().boundingBox());

  for (auto mesh : meshes) {
    bbox.expand(mesh.get().boundingBox());
  }

  return bbox;
}

PhysicalRegion MeshUtils::boundingBox(const std::vector<Mesh>& meshes, bool center) {
  if (meshes.empty()) throw std::invalid_argument("No meshes provided to compute a bounding box");

  PhysicalRegion bbox(meshes[0].boundingBox());

  for (auto& mesh : meshes) {
    bbox.expand(mesh.boundingBox());
  }

  return bbox;
}

int MeshUtils::findReferenceMesh(std::vector<Mesh>& meshes, int random_subset_size) {
  // auto (-1) defaults to a subset of 30 to avoid O(n^2) pairwise ICP on large datasets
  if (random_subset_size < 0) {
    random_subset_size = 30;
  }
  bool use_random_subset = random_subset_size > 0 && random_subset_size < meshes.size();

  // indices of the meshes that are compared, only these are candidates for the reference
  std::vector<int> candidates;
  if (use_random_subset) {
    candidates = get_random_subset(random_subset_size, meshes.size());
  } else {
    candidates.resize(meshes.size());
    std::iota(candidates.begin(), candidates.end(), 0);
  }

  if (candidates.empty()) {
    return 0;
  }

  std::vector<std::pair<int, int> > pairs;

  // enumerate all pairs of candidate meshes
  for (size_t i = 0; i < candidates.size(); i++) {
    for (size_t j = i + 1; j < candidates.size(); j++) {
      pairs.push_back(std::make_pair(candidates[i], candidates[j]));
    }
  }

  // map of pair to distance value
  std::map<size_t, double> results;
  // mutex for access to results
  std::mutex mutex;

  tbb::parallel_for(tbb::blocked_range<size_t>{0, pairs.size()}, [&](const tbb::blocked_range<size_t>& r) {
    for (size_t i = r.begin(); i < r.end(); ++i) {
      auto pair = pairs[i];

      vtkSmartPointer<vtkPolyData> poly_data1 = vtkSmartPointer<vtkPolyData>::New();
      poly_data1->DeepCopy(meshes[pair.first].getVTKMesh());
      vtkSmartPointer<vtkPolyData> poly_data2 = vtkSmartPointer<vtkPolyData>::New();
      poly_data2->DeepCopy(meshes[pair.second].getVTKMesh());

      // register the two meshes
      auto matrix = MeshUtils::createICPTransform(poly_data1, poly_data2, Mesh::Rigid, 10, true);
      // transform
      auto transform = createMeshTransform(matrix);
      Mesh transformed = poly_data1;
      transformed.applyTransform(transform);

      // compute distance
      auto distances = transformed.distance(poly_data2)[0];
      double distance = mean(distances);
      {
        // lock and store results
        std::scoped_lock lock(mutex);
        results[i] = distance;
      }
    }
  });

  std::vector<double> means(meshes.size(), 0);

  double count = candidates.size() - 1;
  for (size_t i = 0; i < pairs.size(); i++) {
    auto pair = pairs[i];
    double result = results[i];
    means[pair.first] += result / count;
    means[pair.second] += result / count;
  }

  // only the candidates have a mean, the rest were never compared
  auto smallest = std::min_element(candidates.begin(), candidates.end(),
                                   [&](int a, int b) { return means[a] < means[b]; });

  return *smallest;
}

/*
 * boundary_loop_extractor
 * boundary_loop_extractor <in_file.ply> <out_file.vtp>
 *
 * Given a .ply mesh, extract the boundary loop and export the boundary loop as a VTK .vtp file
 */

//---------------------------------------------------------------------------
// Robust orientation test: compute the loop's signed-area vector by summing edge
// cross products. The dominant axis of this vector gives the loop's normal; its sign
// determines orientation. Uses ALL vertices, so it is insensitive to where loop[0]
// happens to start and does not suffer from atan2 branch-cut flips.
static bool is_clockwise(const Eigen::MatrixXd& V, const Eigen::MatrixXi& F, const std::vector<int>& loop) {
  Eigen::RowVector3d centroid{0.0, 0.0, 0.0};
  for (const auto& i : loop) {
    centroid += V.row(i);
  }
  centroid /= loop.size();

  Eigen::RowVector3d area_vec{0.0, 0.0, 0.0};
  for (size_t i = 0; i < loop.size(); i++) {
    const Eigen::RowVector3d v0 = V.row(loop[i]) - centroid;
    const Eigen::RowVector3d v1 = V.row(loop[(i + 1) % loop.size()]) - centroid;
    area_vec += v0.cross(v1);
  }

  // Use the dominant axis of the area vector as the reference normal. Calling "clockwise"
  // the case where the area vector points in the negative dominant-axis direction yields
  // consistent results across samples that share the same boundary plane.
  int max_axis = 0;
  if (std::abs(area_vec[1]) > std::abs(area_vec[max_axis])) max_axis = 1;
  if (std::abs(area_vec[2]) > std::abs(area_vec[max_axis])) max_axis = 2;
  return area_vec[max_axis] < 0;
}

//---------------------------------------------------------------------------
Mesh MeshUtils::extract_boundary_loop(Mesh mesh) {
  Eigen::MatrixXd V = mesh.points();
  Eigen::MatrixXi F = mesh.faces();

  std::vector<std::vector<int> > loops;
  igl::boundary_loop(F, loops);
  if (loops.size() < 1) {
    throw std::runtime_error("Expected at least one boundary loop in the mesh");
  }

  // A mesh may have more than one boundary loop (e.g. a hole in the shared surface). igl::boundary_loop
  // returns them in arbitrary order, so use the longest one.
  size_t longest = 0;
  if (loops.size() > 1) {
    double longest_length = -1.0;
    for (size_t i = 0; i < loops.size(); i++) {
      double length = 0.0;
      for (size_t j = 0; j < loops[i].size(); j++) {
        length += (V.row(loops[i][j]) - V.row(loops[i][(j + 1) % loops[i].size()])).norm();
      }
      if (length > longest_length) {
        longest_length = length;
        longest = i;
      }
    }
    SW_WARN("Mesh has {} boundary loops, extracting the longest", loops.size());
  }

  auto loop = loops[longest];  // copy so we can rotate it to a canonical start vertex

  // Rotate the loop so it always starts at a canonical vertex (the one with the
  // largest Y coordinate; lexicographic tiebreakers on Z then X). igl::boundary_loop
  // returns loops starting at an arbitrary vertex, which produces per-subject
  // rotational offsets that destroy inter-subject correspondence on contour domains.
  {
    size_t canonical = 0;
    for (size_t i = 1; i < loop.size(); i++) {
      const double cur_y = V(loop[i], 1);
      const double cur_z = V(loop[i], 2);
      const double cur_x = V(loop[i], 0);
      const double best_y = V(loop[canonical], 1);
      const double best_z = V(loop[canonical], 2);
      const double best_x = V(loop[canonical], 0);
      if (cur_y > best_y || (cur_y == best_y && cur_z > best_z) ||
          (cur_y == best_y && cur_z == best_z && cur_x > best_x)) {
        canonical = i;
      }
    }
    if (canonical != 0) {
      std::rotate(loop.begin(), loop.begin() + canonical, loop.end());
    }
  }

  const auto is_cw = is_clockwise(V, F, loop);

  auto pts = vtkSmartPointer<vtkPoints>::New();
  for (const auto& i : loop) {
    pts->InsertNextPoint(V(i, 0), V(i, 1), V(i, 2));
  }

  auto lines = vtkSmartPointer<vtkCellArray>::New();
  for (size_t i = 0; i < loop.size(); i++) {
    auto line = vtkSmartPointer<vtkLine>::New();
    if (is_cw) {
      line->GetPointIds()->SetId(0, i);
      line->GetPointIds()->SetId(1, (i + 1) % loop.size());
    } else {
      line->GetPointIds()->SetId(1, i);
      line->GetPointIds()->SetId(0, (i + 1) % loop.size());
    }

    lines->InsertNextCell(line);
  }

  auto polydata = vtkSmartPointer<vtkPolyData>::New();
  polydata->SetPoints(pts);
  polydata->SetLines(lines);

  Mesh output(polydata);
  return output;
}

/*
 * shared_boundary_extractor
 * shared_boundary_extractor <input_l.ply> <input_r.ply> <out_l.ply> <out_r.ply> <out_m.ply> <tol>
 *
 * Extract the shared boundary triangles between input_l and input_r. The meshes with the boundary removed are
 * saved in out_l and out_r. The boundary triangles are stored in out_m.ply. tol is a data specific value that
 * defines the threshold for two surfaces to be "close"
 */

//---------------------------------------------------------------------------
// Also returns the list mapping each output vertex to its index in src_V
static std::tuple<Eigen::MatrixXd, Eigen::MatrixXi, Eigen::VectorXi> rem_into_eigen_mesh(
    const std::vector<int>& faces, const Eigen::MatrixXd& src_V, const Eigen::MatrixXi& src_F) {
  Eigen::MatrixXd V;
  Eigen::MatrixXi F;
  const std::unordered_set<int> faces_set(faces.begin(), faces.end());
  Eigen::MatrixXi F2;
  F2.resize(src_F.rows() - faces_set.size(), 3);
  int next_idx = 0;
  for (int i = 0; i < src_F.rows(); i++) {
    if (faces_set.find(i) == faces_set.end()) {
      F2.row(next_idx++) = src_F.row(i);
    }
  }

  Eigen::VectorXi mapping;
  Eigen::VectorXi new_to_old;
  igl::remove_unreferenced(src_V, F2, V, F, mapping, new_to_old);

  return std::make_tuple(V, F, new_to_old);
}

//---------------------------------------------------------------------------
static std::tuple<Eigen::MatrixXd, Eigen::MatrixXi> shared_into_eigen_mesh(const std::vector<int>& faces,
                                                                           const Eigen::MatrixXd& src_V,
                                                                           const Eigen::MatrixXi& src_F) {
  Eigen::MatrixXd V;
  Eigen::MatrixXi F;
  const std::unordered_set<int> faces_set(faces.begin(), faces.end());
  Eigen::MatrixXi F2;
  F2.resize(faces_set.size(), 3);
  int next_idx = 0;
  for (int i = 0; i < src_F.rows(); i++) {
    if (faces_set.find(i) != faces_set.end()) {
      F2.row(next_idx++) = src_F.row(i);
    }
  }

  Eigen::VectorXi mapping;
  igl::remove_unreferenced(src_V, F2, V, F, mapping);
  return std::make_tuple(V, F);
}

//---------------------------------------------------------------------------
static bool is_empty(const Eigen::MatrixXd& V, const Eigen::MatrixXi& F) { return V.size() == 0 || F.size() == 0; }

//---------------------------------------------------------------------------
// Identifies faces from the source mesh that lie within tolerance distance of the other mesh surface.
// Uses spatial queries to determine which faces are "shared" between the two meshes.
// Returns both the shared faces as one mesh and the remaining non-shared faces as another mesh, along with the
// seam vertices: the vertices of the remaining mesh that were also used by a shared face.
static std::tuple<Eigen::MatrixXd, Eigen::MatrixXi, Eigen::MatrixXd, Eigen::MatrixXi, std::vector<int>>
find_shared_surface(const Eigen::MatrixXd& src_V, const Eigen::MatrixXi& src_F, const Eigen::MatrixXd& other_V,
                    const Eigen::MatrixXi& other_F, double tol = 1e-3) {
  Eigen::MatrixXd out_V;
  Eigen::MatrixXi out_F;
  Eigen::MatrixXd rem_V;
  Eigen::MatrixXi rem_F;
  std::vector<int> seam;

  // If either mesh is empty, there can be no shared surface
  if (is_empty(src_V, src_F) || is_empty(other_V, other_F)) {
    return std::make_tuple(out_V, out_F, src_V, src_F, seam);
  }

  igl::AABB<Eigen::MatrixXd, 3> tree;
  tree.init(other_V, other_F);

  std::vector<Eigen::Vector3d> new_pts;

  std::vector<int> shared_faces;

  // find stuff
  for (int f = 0; f < src_F.rows(); f++) {
    bool keep = true;
    for (int i = 0; i < 3; i++) {
      const auto& vi = src_V.row(src_F(f, i));
      Eigen::VectorXd sqrD;
      Eigen::VectorXi I;
      Eigen::MatrixXd C;
      Eigen::MatrixXd P(1, 3);
      P.row(0) = vi;
      tree.squared_distance(other_V, other_F, P, sqrD, I, C);

      if (sqrD(0) > tol) {
        keep = false;
        break;
      }
    }

    if (keep) {
      shared_faces.push_back(f);
    }
  }

  std::tie(out_V, out_F) = shared_into_eigen_mesh(shared_faces, src_V, src_F);
  Eigen::VectorXi rem_to_src;
  std::tie(rem_V, rem_F, rem_to_src) = rem_into_eigen_mesh(shared_faces, src_V, src_F);

  std::vector<bool> in_shared(src_V.rows(), false);
  for (const auto& f : shared_faces) {
    for (int i = 0; i < 3; i++) {
      in_shared[src_F(f, i)] = true;
    }
  }
  for (int i = 0; i < rem_to_src.size(); i++) {
    if (in_shared[rem_to_src(i)]) {
      seam.push_back(i);
    }
  }

  return std::make_tuple(out_V, out_F, rem_V, rem_F, seam);
}

//---------------------------------------------------------------------------
// Snaps the seam vertices of the source mesh to the closest points on the shared mesh boundary.
// This ensures the boundaries are geometrically aligned, which is typically needed for mesh
// stitching or boolean operations.
// Only the seam vertices (those left on the boundary by removing the shared surface) are moved, so any other
// boundary loops of the source mesh (e.g. a cropped bone shaft) are left untouched. All boundary loops of the
// shared mesh are considered, since the shared surface may have holes or consist of several patches.
// Returns a copy of the source mesh with modified seam vertex positions.
static void snap_boundary_to_mesh(const Eigen::MatrixXd& src_V, const Eigen::MatrixXi& src_F,
                                  const std::vector<int>& seam, const Eigen::MatrixXd& shared_V,
                                  const Eigen::MatrixXi& shared_F, Eigen::MatrixXd& out_V, Eigen::MatrixXi& out_F) {
  std::vector<std::vector<int> > shared_loops;
  igl::boundary_loop(shared_F, shared_loops);

  if (shared_loops.size() < 1) {
    throw std::runtime_error("Expected at least one boundary loop in the shared surface");
  }

  size_t num_edges = 0;
  for (const auto& shared_loop : shared_loops) {
    num_edges += shared_loop.size();
  }

  Eigen::MatrixXi shared_F_boundary;
  shared_F_boundary.resize(num_edges, 3);
  int next_idx = 0;
  for (const auto& shared_loop : shared_loops) {
    for (int i = 0; i < shared_loop.size(); i++) {
      const int v0 = shared_loop[i];
      const int v1 = shared_loop[(i + 1) % shared_loop.size()];
      shared_F_boundary.row(next_idx++) = Eigen::Vector3i{v0, v1, v1};
    }
  }

  out_V = src_V;
  out_F = src_F;

  igl::AABB<Eigen::MatrixXd, 3> tree;
  tree.init(shared_V, shared_F_boundary);

  for (const auto& v : seam) {
    Eigen::VectorXd sqrD;
    Eigen::VectorXi I;
    Eigen::MatrixXd C;
    Eigen::MatrixXd P(1, 3);
    P.row(0) = src_V.row(v);
    tree.squared_distance(shared_V, shared_F_boundary, P, sqrD, I, C);

    out_V.row(v) = C.row(0);
  }
}

//---------------------------------------------------------------------------
// Extracts shared boundary regions between two input meshes and prepares them for operations like stitching.
// Identifies shared surfaces on both meshes, then aligns the boundary of the remaining geometry to ensure
// compatibility. Returns three meshes: left remainder with aligned boundary, right remainder, and shared surface.
std::array<Mesh, 3> MeshUtils::shared_boundary_extractor(const Mesh& mesh_l, const Mesh& mesh_r, double tol) {
  Eigen::MatrixXd V_l, V_r;
  Eigen::MatrixXi F_l, F_r;
  V_l = mesh_l.points();
  F_l = mesh_l.faces();
  V_r = mesh_r.points();
  F_r = mesh_r.faces();

  if (is_empty(V_l, F_l) || is_empty(V_r, F_r)) {
    throw std::runtime_error("Input mesh is empty. Cannot extract shared boundary from empty meshes");
  }

  Eigen::MatrixXd shared_V_l, shared_V_r, rem_V_l, rem_V_r;
  Eigen::MatrixXi shared_F_l, shared_F_r, rem_F_l, rem_F_r;
  std::vector<int> seam_l;
  std::tie(shared_V_l, shared_F_l, rem_V_l, rem_F_l, seam_l) = find_shared_surface(V_l, F_l, V_r, F_r, tol);
  std::tie(shared_V_r, shared_F_r, rem_V_r, rem_F_r, std::ignore) = find_shared_surface(V_r, F_r, V_l, F_l, tol);

  if (is_empty(shared_V_l, shared_F_l) || is_empty(shared_V_r, shared_F_r) || is_empty(rem_V_l, rem_F_l) ||
      is_empty(rem_V_r, rem_F_r)) {
    // todo this should return a status code to the caller so that it can be displayed or handled based on the
    // downstream task
    throw std::runtime_error("No shared surface detected. Please check the input meshes and/or increase the tolerance");
  }

  Eigen::MatrixXd bridge_V;
  Eigen::MatrixXi bridge_F;

  snap_boundary_to_mesh(rem_V_l, rem_F_l, seam_l, shared_V_r, shared_F_r, bridge_V, bridge_F);

  Mesh out_l(bridge_V, bridge_F);
  Mesh out_r(rem_V_r, rem_F_r);
  Mesh out_s(shared_V_r, shared_F_r);

  // pass ownership since they will just go out of scope and be deleted anyway
  return std::array<Mesh, 3>{std::move(out_l), std::move(out_r), std::move(out_s)};
}

//---------------------------------------------------------------------------
void MeshUtils::generateNormals(const std::vector<std::reference_wrapper<Mesh> >& meshes, bool forceRegen) {
  if (meshes.empty()) throw std::invalid_argument("No meshes provided to compute average normals");

  for (int i = 0; i < meshes.size(); i++) {
    bool hasNormals = true;
    try {
      meshes[i].get().getField("Normals", Mesh::Point);
    } catch (...) {
      hasNormals = false;
    }

    if ((!hasNormals) || (hasNormals && forceRegen)) meshes[i].get().computeNormals();
  }
}

//---------------------------------------------------------------------------
Field MeshUtils::computeMeanNormals(const std::vector<std::string>& filenames, bool autoGenerateNormals) {
  if (filenames.empty()) throw std::invalid_argument("No filenames provided to compute mean normals");

  std::vector<Mesh> meshes;
  meshes.reserve(filenames.size());  // create a vector large enough for all the meshes that will be loaded
  for (auto& filename : filenames) {
    meshes.push_back(Mesh(filename));
  }

  std::vector<std::reference_wrapper<Mesh> > rmeshes;
  rmeshes.reserve(meshes.size());
  for (Mesh& mesh : meshes) rmeshes.push_back(std::reference_wrapper<Mesh>(mesh));

  if (autoGenerateNormals) {
    MeshUtils::generateNormals(rmeshes);
  }

  std::vector<std::reference_wrapper<const Mesh> > cmeshes;
  for (Mesh& mesh : meshes) cmeshes.push_back(std::reference_wrapper<const Mesh>(mesh));

  return computeMeanNormals(cmeshes);
}

//---------------------------------------------------------------------------
Field MeshUtils::computeMeanNormals(const std::vector<std::reference_wrapper<const Mesh> >& meshes) {
  if (meshes.empty()) throw std::invalid_argument("No meshes provided to compute average normals");

  auto num_normals = meshes[0].get().numPoints();
  auto num_meshes = meshes.size();

  // convert all normals from all meshes to spherical coords
  std::vector<std::vector<Point3> > sphericals(num_normals, std::vector<Point3>(num_meshes));
  for (int j = 0; j < num_meshes; j++) {
    if (meshes[j].get().numPoints() != num_normals)
      throw std::invalid_argument("Input meshes do not all have the same number of points");

    auto normals = meshes[j].get().getField("Normals", Mesh::Point);

    if (num_normals != normals->GetNumberOfTuples())
      throw std::invalid_argument(
          "Expected a normal for every point in mesh. Please call generateNormals to accomplish this");

    for (int i = 0; i < num_normals; i++) {
      auto n = normals->GetTuple3(i);

      // note: Utils::cartesian2spherical returns atypical (r, phi, theta)
      Utils::cartesian2spherical(n, sphericals[i][j].GetDataPointer());
    }
  }

  // prep data in 1d theta/phi arrays for averageThetaArc function
  std::vector<std::vector<double> > phis(num_normals, std::vector<double>(num_meshes));
  std::vector<std::vector<double> > thetas(num_normals, std::vector<double>(num_meshes));
  for (int i = 0; i < num_normals; i++) {
    for (int j = 0; j < num_meshes; j++) {
      phis[i][j] = sphericals[i][j][1];
      thetas[i][j] = sphericals[i][j][2];
    }
  }

  vtkSmartPointer<vtkDoubleArray> normals = vtkSmartPointer<vtkDoubleArray>::New();
  normals->SetNumberOfComponents(3);
  normals->SetNumberOfTuples(num_normals);
  normals->SetName("MeanNormals");

  // compute average value for collection of normals for all meshes
  std::vector<Vector3> mean_normals(num_normals);
  for (int i = 0; i < num_normals; i++) {
    Vector3 avg_spherical_normal =
        makeVector({1.0, Utils::averageThetaArc(phis[i]), Utils::averageThetaArc(thetas[i])});

    // note: Utils::spherical2cartesian expects atypical (r, phi, theta)
    Utils::spherical2cartesian(avg_spherical_normal.GetDataPointer(), mean_normals[i].GetDataPointer());

    normals->SetTuple3(i, mean_normals[i][0], mean_normals[i][1], mean_normals[i][2]);
  }

  // std::cerr << "WARNING: Added a multi-component mesh field\n";

  return normals;
}

//---------------------------------------------------------------------------
void MeshUtils::visualizeVectorFieldForFFCs(std::shared_ptr<Mesh> mesh) {
  // std::cout << "VTK rendering" << std::endl;

  // Render VTK for debug
  // Creates mesh actor
  //    vtkNew<vtkLookupTable> lut;
  //    lut->SetNumberOfColors(16);
  //    lut->SetHueRange(0, 0.67);
  //    lut->Build();

  // std::cout << "Setting Mesh Mapper" << std::endl;

  Eigen::MatrixXd V;
  Eigen::MatrixXi F;

  mesh->getIGLMesh(V, F);

  vtkNew<vtkPolyDataMapper> meshmapper;
  meshmapper->SetInputData(mesh->getVTKMesh());
  // meshmapper->SetLookupTable(lut);
  meshmapper->SetScalarModeToUsePointData();
  meshmapper->SetColorModeToMapScalars();
  meshmapper->ScalarVisibilityOn();
  // std::cout << "GetArrayName " << meshmapper->GetArrayName() << std::endl;
  vtkNew<vtkActor> meshactor;
  meshactor->SetMapper(meshmapper);

  vtkNew<vtkNamedColors> colors;

  // std::cout << "Setting Renderer" << std::endl;

  // Visualize
  vtkNew<vtkRenderer> renderer;
  vtkNew<vtkRenderWindow> renderWindow;
  renderWindow->SetWindowName("Mesh");
  renderWindow->AddRenderer(renderer);
  vtkNew<vtkRenderWindowInteractor> renderWindowInteractor;
  renderWindowInteractor->SetRenderWindow(renderWindow);

  // std::cout << "Adding arrow actors" << std::endl;
  vtkSmartPointer<vtkDataArray> vff = mesh->getVTKMesh()->GetCellData()->GetArray(0);

  // Computes grad vec for each face
  for (size_t i = 0; i < F.rows(); i++) {
    const Eigen::Vector3d vert_dists(mesh->getFieldValue("value", F(i, 0)), mesh->getFieldValue("value", F(i, 1)),
                                     mesh->getFieldValue("value", F(i, 2)));

    Eigen::Vector3d v1(V(F(i, 0), 0), V(F(i, 0), 1), V(F(i, 0), 2));
    Eigen::Vector3d v2(V(F(i, 1), 0), V(F(i, 1), 1), V(F(i, 1), 2));
    Eigen::Vector3d v3(V(F(i, 2), 0), V(F(i, 2), 1), V(F(i, 2), 2));
    Eigen::Vector3d face_center = (v1 + v2 + v3) / 3;

    // Compute gradient of geodesics
    Eigen::Vector3d out_grad_eigen(vff->GetTuple3(i));
    renderer->AddActor(getArrow(face_center, face_center + out_grad_eigen));
    // out_grad_eigen *= geo_dist / out_grad_eigen.norm();
  }

  // Debug scalar and gradient queries
  // vvvvvvvvvvvvvvvvvvvvvvvvvvvv
  //  Eigen::Vector3d addedpt(1,1,1);
  //  Eigen::Vector3d querypt = V.row(0)+ addedpt.transpose();
  //  double val = GetFFCValue(querypt);
  //  Eigen::Vector3d grad = GetFFCGradient(querypt);
  //  std::cout << "Querypt " << querypt.transpose() << std::endl << "val " << val << ", grad " << grad.transpose() <<
  //  std::endl; renderer->AddActor(getArrow(querypt, querypt+grad*10));
  //^^^^^^^^^^^^^^^^^^^^^^^^^^^^

  renderer->AddActor(meshactor);
  renderer->SetBackground(colors->GetColor3d("MidnightBlue").GetData());

  // std::cout << "Starting" << std::endl;

  renderWindow->SetWindowName("Mesh");
  renderWindow->Render();
  renderWindowInteractor->Start();
}

//---------------------------------------------------------------------------
void CreateArrowMidPoint(double midPoint[], double startPoint[], double endPoint[]) {
  midPoint[0] = (startPoint[0] + endPoint[0]) / 3;
  midPoint[1] = (startPoint[1] + endPoint[1]) / 3;
  midPoint[2] = (startPoint[2] + endPoint[2]) / 3;
}

//---------------------------------------------------------------------------
void PrintArray(std::string arrayName, double* arr, int size) {
  std::cout << arrayName << std::endl;

  for (int i = 0; i < size; i++) {
    std::cout << arr[i] << " ";
  }

  std::cout << std::endl;
}

//---------------------------------------------------------------------------
void PrintTransformParams(vtkSmartPointer<vtkTransform> transform) {
  PrintArray("Transform orientation: ", transform->GetOrientation(), 3);
  PrintArray("Transform position: ", transform->GetPosition(), 3);
  PrintArray("Transform scale: ", transform->GetScale(), 3);
}

//---------------------------------------------------------------------------
void Print4x4Matrix(std::string matrixName, vtkSmartPointer<vtkMatrix4x4> matrix) {
  std::cout << matrixName << std::endl;
  for (unsigned int i = 0; i < sizeof(matrix->Element) / sizeof(matrix->Element[0]); i++) {
    std::cout << matrix->GetElement(i, 0) << " " << matrix->GetElement(i, 1) << " " << matrix->GetElement(i, 2) << " "
              << matrix->GetElement(i, 3) << std::endl;
  }

  std::cout << std::endl;
}

//---------------------------------------------------------------------------
vtkSmartPointer<vtkActor> MeshUtils::getArrow(Eigen::Vector3d start, Eigen::Vector3d end) {
  // Create an arrow source
  vtkSmartPointer<vtkArrowSource> arrowSource = vtkSmartPointer<vtkArrowSource>::New();

  arrowSource->SetShaftResolution(50);
  arrowSource->SetTipResolution(50);

  // Generate a random start and end point
  double startPoint[3], endPoint[3], midPoint[3];
  startPoint[0] = start(0);
  startPoint[1] = start(1);
  startPoint[2] = start(2);

  endPoint[0] = end(0);
  endPoint[1] = end(1);
  endPoint[2] = end(2);

  CreateArrowMidPoint(midPoint, startPoint, endPoint);

  // Print points
  //     PrintArray("Start point: ", startPoint, 3);
  //     PrintArray("Mid point: ", midPoint, 3);
  //     PrintArray("End point: ", endPoint, 3);

  // Compute a basis
  double normalizedX[3];
  double normalizedY[3];
  double normalizedZ[3];

  // The X axis is a vector from start to end
  vtkMath::Subtract(endPoint, startPoint, normalizedX);
  double length = vtkMath::Norm(normalizedX);
  vtkMath::Normalize(normalizedX);

  // The Z axis is an arbitrary vector cross X
  double arbitrary[3];
  arbitrary[0] = vtkMath::Random(-10, 10);
  arbitrary[1] = vtkMath::Random(-10, 10);
  arbitrary[2] = vtkMath::Random(-10, 10);

  vtkMath::Cross(normalizedX, arbitrary, normalizedZ);
  vtkMath::Normalize(normalizedZ);

  // The Y axis is the cross product of Z and X axes
  vtkMath::Cross(normalizedZ, normalizedX, normalizedY);

  vtkSmartPointer<vtkMatrix4x4> matrix = vtkSmartPointer<vtkMatrix4x4>::New();
  // Create the direction cosine matrix
  matrix->Identity();
  for (unsigned int i = 0; i < 3; i++) {
    matrix->SetElement(i, 0, normalizedX[i]);
    matrix->SetElement(i, 1, normalizedY[i]);
    matrix->SetElement(i, 2, normalizedZ[i]);
  }

  //     Print4x4Matrix("4x4 Matrix: ", matrix);
  //     PrintArray("NormalizedX point: ", normalizedX, 3);
  //     PrintArray("NormalizedY point: ", normalizedY, 3);
  //     PrintArray("NormalizedZ point: ", normalizedZ, 3);

  // Apply the transforms
  vtkSmartPointer<vtkTransform> transform = vtkSmartPointer<vtkTransform>::New();
  transform->Translate(startPoint);
  transform->Concatenate(matrix);
  transform->Scale(length, length, length);

  // Print transform params
  // PrintTransformParams(transform);

  // Transform the polydata
  vtkSmartPointer<vtkTransformPolyDataFilter> transformPD = vtkSmartPointer<vtkTransformPolyDataFilter>::New();
  transformPD->SetTransform(transform);
  transformPD->SetInputConnection(arrowSource->GetOutputPort());

  // Create a mapper and actor for the arrow
  vtkSmartPointer<vtkPolyDataMapper> arrowMapper = vtkSmartPointer<vtkPolyDataMapper>::New();
  vtkSmartPointer<vtkActor> arrowActor = vtkSmartPointer<vtkActor>::New();
#ifdef USER_MATRIX
  arrowMapper->SetInputConnection(arrowSource->GetOutputPort());
  arrowActor->SetUserMatrix(transform->GetMatrix());
#else
  arrowMapper->SetInputConnection(transformPD->GetOutputPort());
#endif
  arrowActor->SetMapper(arrowMapper);

  return arrowActor;
}

//-------------------------------------------------------------------------
//! From vtkTriangle::EvaluatePosition
int MeshUtils::evaluate_triangle_position(const double x[3], double closestPoint[3], int& subId, double pcoords[3],
                                          double& dist2, double weights[], double pt3[3], double pt1[3],
                                          double pt2[3]) {
  int i, j;
  double n[3], fabsn;
  double rhs[2], c1[2], c2[2];
  double det;
  double maxComponent;
  int idx = 0, indices[2];
  double dist2Point, dist2Line1, dist2Line2;
  double *closest, closestPoint1[3], closestPoint2[3], cp[3];

  subId = 0;
  pcoords[2] = 0.0;

  // Get normal for triangle, only the normal direction is needed, i.e. the
  // normal need not be normalized (unit length)
  vtkTriangle::ComputeNormalDirection(pt1, pt2, pt3, n);

  // Project point to plane
  vtkPlane::GeneralizedProjectPoint(x, pt1, n, cp);

  // Construct matrices.  Since we have over determined system, need to find
  // which 2 out of 3 equations to use to develop equations. (Any 2 should
  // work since we've projected point to plane.)
  //
  for (maxComponent = 0.0, i = 0; i < 3; i++) {
    // trying to avoid an expensive call to fabs()
    if (n[i] < 0) {
      fabsn = -n[i];
    } else {
      fabsn = n[i];
    }
    if (fabsn > maxComponent) {
      maxComponent = fabsn;
      idx = i;
    }
  }
  for (j = 0, i = 0; i < 3; i++) {
    if (i != idx) {
      indices[j++] = i;
    }
  }

  for (i = 0; i < 2; i++) {
    rhs[i] = cp[indices[i]] - pt3[indices[i]];
    c1[i] = pt1[indices[i]] - pt3[indices[i]];
    c2[i] = pt2[indices[i]] - pt3[indices[i]];
  }

  if ((det = vtkMath::Determinant2x2(c1, c2)) == 0.0) {
    pcoords[0] = pcoords[1] = 0.0;
    return -1;
  }

  pcoords[0] = vtkMath::Determinant2x2(rhs, c2) / det;
  pcoords[1] = vtkMath::Determinant2x2(c1, rhs) / det;

  // Okay, now find closest point to element
  //
  weights[0] = 1 - (pcoords[0] + pcoords[1]);
  weights[1] = pcoords[0];
  weights[2] = pcoords[1];

  if (weights[0] >= 0.0 && weights[0] <= 1.0 && weights[1] >= 0.0 && weights[1] <= 1.0 && weights[2] >= 0.0 &&
      weights[2] <= 1.0) {
    // projection distance
    if (closestPoint) {
      dist2 = vtkMath::Distance2BetweenPoints(cp, x);
      closestPoint[0] = cp[0];
      closestPoint[1] = cp[1];
      closestPoint[2] = cp[2];
    }
    return 1;
  } else {
    double t;
    if (closestPoint) {
      if (weights[1] < 0.0 && weights[2] < 0.0) {
        dist2Point = vtkMath::Distance2BetweenPoints(x, pt3);
        dist2Line1 = vtkLine::DistanceToLine(x, pt1, pt3, t, closestPoint1);
        dist2Line2 = vtkLine::DistanceToLine(x, pt3, pt2, t, closestPoint2);
        if (dist2Point < dist2Line1) {
          dist2 = dist2Point;
          closest = pt3;
        } else {
          dist2 = dist2Line1;
          closest = closestPoint1;
        }
        if (dist2Line2 < dist2) {
          dist2 = dist2Line2;
          closest = closestPoint2;
        }
        for (i = 0; i < 3; i++) {
          closestPoint[i] = closest[i];
        }
      } else if (weights[2] < 0.0 && weights[0] < 0.0) {
        dist2Point = vtkMath::Distance2BetweenPoints(x, pt1);
        dist2Line1 = vtkLine::DistanceToLine(x, pt1, pt3, t, closestPoint1);
        dist2Line2 = vtkLine::DistanceToLine(x, pt1, pt2, t, closestPoint2);
        if (dist2Point < dist2Line1) {
          dist2 = dist2Point;
          closest = pt1;
        } else {
          dist2 = dist2Line1;
          closest = closestPoint1;
        }
        if (dist2Line2 < dist2) {
          dist2 = dist2Line2;
          closest = closestPoint2;
        }
        for (i = 0; i < 3; i++) {
          closestPoint[i] = closest[i];
        }
      } else if (weights[1] < 0.0 && weights[0] < 0.0) {
        dist2Point = vtkMath::Distance2BetweenPoints(x, pt2);
        dist2Line1 = vtkLine::DistanceToLine(x, pt2, pt3, t, closestPoint1);
        dist2Line2 = vtkLine::DistanceToLine(x, pt1, pt2, t, closestPoint2);
        if (dist2Point < dist2Line1) {
          dist2 = dist2Point;
          closest = pt2;
        } else {
          dist2 = dist2Line1;
          closest = closestPoint1;
        }
        if (dist2Line2 < dist2) {
          dist2 = dist2Line2;
          closest = closestPoint2;
        }
        for (i = 0; i < 3; i++) {
          closestPoint[i] = closest[i];
        }
      } else if (weights[0] < 0.0) {
        dist2 = vtkLine::DistanceToLine(x, pt1, pt2, t, closestPoint);
      } else if (weights[1] < 0.0) {
        dist2 = vtkLine::DistanceToLine(x, pt2, pt3, t, closestPoint);
      } else if (weights[2] < 0.0) {
        dist2 = vtkLine::DistanceToLine(x, pt1, pt3, t, closestPoint);
      }
    }
    return 0;
  }
}

//---------------------------------------------------------------------------
vtkSmartPointer<vtkPolyData> MeshUtils::clean_mesh(vtkSmartPointer<vtkPolyData> mesh) {
  vtkSmartPointer<vtkCleanPolyData> clean = vtkSmartPointer<vtkCleanPolyData>::New();
  clean->ConvertPolysToLinesOff();
  clean->ConvertLinesToPointsOff();
  clean->ConvertStripsToPolysOff();
  clean->PointMergingOn();
  clean->SetInputData(mesh);
  clean->Update();
  return clean->GetOutput();
}

//---------------------------------------------------------------------------
namespace {
// A triangle is degenerate when it is (numerically) collinear: area <= 1e-10 * longest_edge^2,
// i.e. its height is below ~2e-10 of its longest edge. The test is local and scale-free. An earlier
// version compared against 1e-6 * the largest triangle in the mesh, which deleted small but valid
// triangles in meshes with widely varying triangle sizes and opened closed meshes.
bool is_degenerate_triangle(const double p0[3], const double p1[3], const double p2[3]) {
  const double RELATIVE_EPSILON = 1e-10;
  const double ABSOLUTE_FLOOR = 1e-30;
  double longest_sq = std::max({vtkMath::Distance2BetweenPoints(p0, p1), vtkMath::Distance2BetweenPoints(p1, p2),
                                vtkMath::Distance2BetweenPoints(p2, p0)});
  return vtkTriangle::TriangleArea(p0, p1, p2) <= std::max(RELATIVE_EPSILON * longest_sq, ABSOLUTE_FLOOR);
}

//! Number of edges used by one face (boundary) or by more than two (non-manifold)
vtkIdType count_edges(vtkPolyData* mesh, bool boundary, bool non_manifold) {
  // geometry only: vtkFeatureEdges copies point data, which reads out of bounds on a field that
  // doesn't have one value per point
  auto geometry = vtkSmartPointer<vtkPolyData>::New();
  geometry->SetPoints(mesh->GetPoints());
  geometry->SetPolys(mesh->GetPolys());
  auto edges = vtkSmartPointer<vtkFeatureEdges>::New();
  edges->SetInputData(geometry);
  edges->SetBoundaryEdges(boundary);
  edges->SetNonManifoldEdges(non_manifold);
  edges->FeatureEdgesOff();
  edges->ManifoldEdgesOff();
  edges->Update();
  return edges->GetOutput()->GetNumberOfCells();
}

bool is_closed_manifold(vtkPolyData* mesh) { return count_edges(mesh, true, true) == 0; }

//! Takes zero-area triangles out of a triangle mesh without leaving a hole where they were.
//!
//! Such a triangle covers no area, but its neighbors are joined through it, so deleting it opens a
//! closed mesh.  Two corners in the same place are merged instead.  Three distinct corners in a line
//! are resolved by flipping the longest edge, which hands the middle corner to the triangle on the
//! other side.  Neither moves the surface.
class ZeroAreaTriangleResolver {
 public:
  using Face = std::array<vtkIdType, 3>;

  ZeroAreaTriangleResolver(vtkPoints* points, std::vector<Face>& faces)
      : points_(points), faces_(faces), alive_(faces.size(), true), point_faces_(points->GetNumberOfPoints()) {
    for (size_t f = 0; f < faces_.size(); f++) {
      for (auto id : faces_[f]) {
        point_faces_[id].push_back(f);
      }
    }
  }

  //! Resolve what can be resolved and delete the zero-area triangles that remain
  void run() {
    std::vector<size_t> pending;
    for (size_t f = 0; f < faces_.size(); f++) {
      if (is_degenerate(faces_[f])) {
        pending.push_back(f);
      }
    }

    // Resolving one triangle can unblock another (e.g. several in a row along an edge), so repeat
    // until nothing changes.  Each success removes a point or a zero-area triangle, so this ends.
    bool progress = true;
    while (progress && !pending.empty()) {
      progress = false;
      std::vector<size_t> remaining;
      for (size_t i = 0; i < pending.size(); i++) {
        const size_t f = pending[i];
        if (!alive_[f] || !is_degenerate(faces_[f])) {
          continue;
        }
        if (merge_shortest_edge(f, pending) || flip_longest_edge(f)) {
          progress = true;
        } else {
          remaining.push_back(f);
        }
      }
      pending = std::move(remaining);
    }

    for (auto f : pending) {
      alive_[f] = false;
    }

    std::vector<Face> result;
    result.reserve(faces_.size());
    for (size_t f = 0; f < faces_.size(); f++) {
      if (alive_[f]) {
        result.push_back(faces_[f]);
      }
    }
    faces_ = std::move(result);
  }

 private:
  bool is_degenerate(const Face& face) const {
    double p0[3], p1[3], p2[3];
    points_->GetPoint(face[0], p0);
    points_->GetPoint(face[1], p1);
    points_->GetPoint(face[2], p2);
    return is_degenerate_triangle(p0, p1, p2);
  }

  static bool contains(const Face& face, vtkIdType id) { return std::find(face.begin(), face.end(), id) != face.end(); }

  double length_squared(const Face& face, int edge) const {
    double p0[3], p1[3];
    points_->GetPoint(face[edge], p0);
    points_->GetPoint(face[(edge + 1) % 3], p1);
    return vtkMath::Distance2BetweenPoints(p0, p1);
  }

  //! The faces that use both points
  std::vector<size_t> faces_on_edge(vtkIdType a, vtkIdType b) const {
    std::vector<size_t> result;
    for (auto f : point_faces_[a]) {
      if (alive_[f] && contains(faces_[f], b)) {
        result.push_back(f);
      }
    }
    return result;
  }

  std::unordered_set<vtkIdType> neighbors(vtkIdType id) const {
    std::unordered_set<vtkIdType> result;
    for (auto f : point_faces_[id]) {
      if (alive_[f]) {
        result.insert(faces_[f].begin(), faces_[f].end());
      }
    }
    result.erase(id);
    return result;
  }

  //! Merge the two closest corners, if they are in the same place
  bool merge_shortest_edge(size_t f, std::vector<size_t>& pending) {
    const Face face = faces_[f];
    const std::array<double, 3> lengths = {length_squared(face, 0), length_squared(face, 1), length_squared(face, 2)};
    const int shortest = std::min_element(lengths.begin(), lengths.end()) - lengths.begin();
    if (lengths[shortest] > 1e-10 * *std::max_element(lengths.begin(), lengths.end())) {
      return false;
    }
    const vtkIdType keep = face[shortest];
    const vtkIdType drop = face[(shortest + 1) % 3];
    if (keep == drop) {
      // the face already uses one point twice, so its other two edges are the same edge
      alive_[f] = false;
      return true;
    }

    // The points may only share the neighbors they have through the faces that disappear.  Any other
    // would be left with two edges to the merged point, making it non-manifold.
    const auto shared_faces = faces_on_edge(keep, drop);
    std::unordered_set<vtkIdType> opposite;
    for (auto shared : shared_faces) {
      opposite.insert(faces_[shared].begin(), faces_[shared].end());
    }
    const auto drop_neighbors = neighbors(drop);
    for (auto id : neighbors(keep)) {
      if (drop_neighbors.count(id) && !opposite.count(id)) {
        return false;
      }
    }

    for (auto shared : shared_faces) {
      alive_[shared] = false;
    }
    for (auto moved : point_faces_[drop]) {
      if (alive_[moved]) {
        std::replace(faces_[moved].begin(), faces_[moved].end(), drop, keep);
        point_faces_[keep].push_back(moved);
        if (is_degenerate(faces_[moved])) {
          pending.push_back(moved);
        }
      }
    }
    point_faces_[drop].clear();
    return true;
  }

  //! Replace this triangle and the one across its longest edge by two that meet at the middle corner
  bool flip_longest_edge(size_t f) {
    const Face face = faces_[f];
    int longest = 0;
    for (int edge = 1; edge < 3; edge++) {
      if (length_squared(face, edge) > length_squared(face, longest)) {
        longest = edge;
      }
    }
    const vtkIdType a = face[longest];
    const vtkIdType b = face[(longest + 1) % 3];
    const vtkIdType middle = face[(longest + 2) % 3];
    if (a == b || a == middle || b == middle) {
      return false;
    }

    const auto shared_faces = faces_on_edge(a, b);
    if (shared_faces.size() != 2) {
      return false;
    }
    const size_t other = shared_faces[0] == f ? shared_faces[1] : shared_faces[0];
    const Face neighbor = faces_[other];
    // a consistently oriented neighbor runs along the shared edge the other way, from b to a
    const int start = std::find(neighbor.begin(), neighbor.end(), b) - neighbor.begin();
    if (neighbor[(start + 1) % 3] != a) {
      return false;
    }
    const vtkIdType opposite = neighbor[(start + 2) % 3];
    if (opposite == middle || !faces_on_edge(middle, opposite).empty()) {
      return false;
    }
    const Face first = {middle, a, opposite};
    const Face second = {middle, opposite, b};
    if (is_degenerate(first) || is_degenerate(second)) {
      return false;
    }

    faces_[f] = first;
    faces_[other] = second;
    auto& faces_of_b = point_faces_[b];
    faces_of_b.erase(std::remove(faces_of_b.begin(), faces_of_b.end(), f), faces_of_b.end());
    auto& faces_of_a = point_faces_[a];
    faces_of_a.erase(std::remove(faces_of_a.begin(), faces_of_a.end(), other), faces_of_a.end());
    point_faces_[opposite].push_back(f);
    point_faces_[middle].push_back(other);
    return true;
  }

  vtkPoints* points_;
  std::vector<Face>& faces_;
  std::vector<bool> alive_;
  std::vector<std::vector<size_t>> point_faces_;
};
}  // namespace

//---------------------------------------------------------------------------
vtkSmartPointer<vtkPolyData> MeshUtils::remove_zero_area_triangles(vtkSmartPointer<vtkPolyData> mesh) {
  // Create a new polydata to store the filtered triangles
  auto filtered_mesh = vtkSmartPointer<vtkPolyData>::New();

  // Get the points from the input mesh
  vtkSmartPointer<vtkPoints> points = mesh->GetPoints();
  filtered_mesh->SetPoints(points);

  // Gather the triangles, dropping any other cell
  std::vector<ZeroAreaTriangleResolver::Face> faces;
  faces.reserve(mesh->GetNumberOfCells());
  auto cell_point_ids = vtkSmartPointer<vtkIdList>::New();
  for (vtkIdType cellId = 0; cellId < mesh->GetNumberOfCells(); cellId++) {
    mesh->GetCellPoints(cellId, cell_point_ids);
    if (cell_point_ids->GetNumberOfIds() == 3) {
      faces.push_back({cell_point_ids->GetId(0), cell_point_ids->GetId(1), cell_point_ids->GetId(2)});
    }
  }

  if (has_zero_area_triangles(mesh)) {
    ZeroAreaTriangleResolver(points, faces).run();
  }

  auto new_triangles = vtkSmartPointer<vtkCellArray>::New();
  for (const auto& face : faces) {
    new_triangles->InsertNextCell(3, face.data());
  }

  // Set the triangles in the filtered mesh
  filtered_mesh->SetPolys(new_triangles);

  // Copy the point data
  filtered_mesh->GetPointData()->ShallowCopy(mesh->GetPointData());

  // Use vtkCleanPolyData to remove unused points
  auto cleaner = vtkSmartPointer<vtkCleanPolyData>::New();
  cleaner->SetInputData(filtered_mesh);
  cleaner->PointMergingOff();  // Don't merge points, just remove unused ones
  cleaner->Update();

  return cleaner->GetOutput();
}

//---------------------------------------------------------------------------
bool MeshUtils::has_zero_area_triangles(vtkSmartPointer<vtkPolyData> mesh) {
  // Uses the same test as remove_zero_area_triangles(), so this returns true exactly when that
  // function would drop a triangle. Callers can guard on it to skip the (point-renumbering)
  // cleanup on well-formed meshes.
  vtkSmartPointer<vtkPoints> points = mesh->GetPoints();
  if (!points) {
    return false;
  }

  auto cell_point_ids = vtkSmartPointer<vtkIdList>::New();

  // Does any triangle fail the degeneracy test?
  for (vtkIdType cellId = 0; cellId < mesh->GetNumberOfCells(); cellId++) {
    mesh->GetCellPoints(cellId, cell_point_ids);
    if (cell_point_ids->GetNumberOfIds() == 3) {
      double p0[3], p1[3], p2[3];
      points->GetPoint(cell_point_ids->GetId(0), p0);
      points->GetPoint(cell_point_ids->GetId(1), p1);
      points->GetPoint(cell_point_ids->GetId(2), p2);
      if (is_degenerate_triangle(p0, p1, p2)) {
        return true;
      }
    }
  }

  return false;
}

//---------------------------------------------------------------------------
bool MeshUtils::is_closed(vtkSmartPointer<vtkPolyData> mesh) { return count_boundary_edges(mesh) == 0; }

//---------------------------------------------------------------------------
int MeshUtils::count_boundary_edges(vtkSmartPointer<vtkPolyData> mesh) { return count_edges(mesh, true, false); }

//---------------------------------------------------------------------------
bool MeshUtils::has_non_triangle_cells(vtkSmartPointer<vtkPolyData> mesh) {
  // ACVD can emit empty (type 0) cells, especially when ForceManifold is off. vtkOrientPolyData
  // (used by computeNormals) crashes on them, so remesh output must be checked for anything that is
  // not a 3-point cell, not only for zero-area triangles.
  auto cell_point_ids = vtkSmartPointer<vtkIdList>::New();
  for (vtkIdType cellId = 0; cellId < mesh->GetNumberOfCells(); cellId++) {
    mesh->GetCellPoints(cellId, cell_point_ids);
    if (cell_point_ids->GetNumberOfIds() != 3) {
      return true;
    }
  }
  return false;
}

//---------------------------------------------------------------------------
vtkSmartPointer<vtkPolyData> MeshUtils::recreate_mesh(vtkSmartPointer<vtkPolyData> mesh) {
  vtkSmartPointer<vtkPolyData> poly_data = vtkSmartPointer<vtkPolyData>::New();

  vtkNew<vtkPoints> points;
  vtkNew<vtkCellArray> polys;

  // copy points
  for (vtkIdType i = 0; i < mesh->GetNumberOfPoints(); i++) {
    points->InsertNextPoint(mesh->GetPoint(i));
  }

  // copy triangles
  for (vtkIdType i = 0; i < mesh->GetNumberOfCells(); i++) {
    vtkCell* cell = mesh->GetCell(i);

    if (cell->GetCellType() != VTK_EMPTY_CELL) {  // VTK_EMPTY_CELL means it was deleted
      // create an array of vtkIdType
      vtkIdType* pts = new vtkIdType[cell->GetNumberOfPoints()];
      for (vtkIdType j = 0; j < cell->GetNumberOfPoints(); j++) {
        pts[j] = cell->GetPointId(j);
      }
      polys->InsertNextCell(cell->GetNumberOfPoints(), pts);
      delete[] pts;
    }
  }

  poly_data->SetPoints(points);
  poly_data->SetPolys(polys);
  // every point is carried over in the same order, so the fields map straight across
  poly_data->GetPointData()->ShallowCopy(mesh->GetPointData());
  return poly_data;
}

//---------------------------------------------------------------------------
vtkSmartPointer<vtkPolyData> MeshUtils::extract_largest_edge_connected_component(vtkSmartPointer<vtkPolyData> mesh) {
  const vtkIdType num_cells = mesh->GetNumberOfCells();
  if (num_cells == 0) {
    return mesh;
  }

  // Group the faces with a union-find, joining any two that share an edge.
  std::vector<vtkIdType> parent(num_cells);
  std::iota(parent.begin(), parent.end(), 0);

  auto find = [&parent](vtkIdType cell) {
    while (parent[cell] != cell) {
      parent[cell] = parent[parent[cell]];
      cell = parent[cell];
    }
    return cell;
  };

  // The first face to claim an edge owns it; every later face sharing that edge joins its group.
  // Hashed rather than ordered: repair_mesh runs this over every mesh in a project, and the meshes
  // can carry hundreds of thousands of faces.
  struct EdgeHash {
    size_t operator()(const std::pair<vtkIdType, vtkIdType>& edge) const {
      const size_t first = std::hash<vtkIdType>{}(edge.first);
      const size_t second = std::hash<vtkIdType>{}(edge.second);
      return first ^ (second + 0x9e3779b9 + (first << 6) + (first >> 2));
    }
  };
  std::unordered_map<std::pair<vtkIdType, vtkIdType>, vtkIdType, EdgeHash> edge_owner;
  edge_owner.reserve(num_cells * 3);
  auto cell_points = vtkSmartPointer<vtkIdList>::New();

  for (vtkIdType cell_id = 0; cell_id < num_cells; cell_id++) {
    mesh->GetCellPoints(cell_id, cell_points);
    const vtkIdType num_points = cell_points->GetNumberOfIds();
    for (vtkIdType i = 0; i < num_points; i++) {
      const vtkIdType a = cell_points->GetId(i);
      const vtkIdType b = cell_points->GetId((i + 1) % num_points);
      const auto edge = std::make_pair(std::min(a, b), std::max(a, b));
      const auto result = edge_owner.insert({edge, cell_id});
      if (!result.second) {
        const vtkIdType root_a = find(result.first->second);
        const vtkIdType root_b = find(cell_id);
        if (root_a != root_b) {
          parent[root_a] = root_b;
        }
      }
    }
  }

  std::unordered_map<vtkIdType, vtkIdType> group_sizes;
  for (vtkIdType cell_id = 0; cell_id < num_cells; cell_id++) {
    group_sizes[find(cell_id)]++;
  }

  vtkIdType largest_group = 0;
  vtkIdType largest_size = 0;
  for (const auto& [root, size] : group_sizes) {
    if (size > largest_size) {
      largest_size = size;
      largest_group = root;
    }
  }

  if (largest_size == num_cells) {
    // already a single piece, nothing to drop and no need to renumber
    return mesh;
  }

  SW_DEBUG("Dropping {} of {} faces not connected by an edge to the main surface", num_cells - largest_size, num_cells);

  auto result = vtkSmartPointer<vtkPolyData>::New();
  auto points = vtkSmartPointer<vtkPoints>::New();
  if (mesh->GetPoints()) {
    points->SetDataType(mesh->GetPoints()->GetDataType());
  }
  auto polys = vtkSmartPointer<vtkCellArray>::New();

  // points are copied as they are first used, which also drops any the surviving faces do not
  // reference: an unreferenced point is an empty row in the Laplacian downstream
  std::vector<vtkIdType> point_map(mesh->GetNumberOfPoints(), -1);
  std::vector<vtkIdType> new_ids;

  // the fields follow their points through the renumbering
  result->GetPointData()->CopyAllocate(mesh->GetPointData());

  for (vtkIdType cell_id = 0; cell_id < num_cells; cell_id++) {
    if (find(cell_id) != largest_group) {
      continue;
    }
    mesh->GetCellPoints(cell_id, cell_points);
    if (cell_points->GetNumberOfIds() < 3) {
      continue;
    }
    new_ids.clear();
    for (vtkIdType i = 0; i < cell_points->GetNumberOfIds(); i++) {
      const vtkIdType old_id = cell_points->GetId(i);
      if (point_map[old_id] < 0) {
        point_map[old_id] = points->InsertNextPoint(mesh->GetPoint(old_id));
        result->GetPointData()->CopyData(mesh->GetPointData(), old_id, point_map[old_id]);
      }
      new_ids.push_back(point_map[old_id]);
    }
    polys->InsertNextCell(static_cast<int>(new_ids.size()), new_ids.data());
  }

  result->SetPoints(points);
  result->SetPolys(polys);
  return result;
}

//---------------------------------------------------------------------------
//! Drop the arrays that do not have one tuple per point (or cell)
static void remove_mismatched_arrays(vtkDataSetAttributes* attributes, vtkIdType count) {
  for (int i = attributes->GetNumberOfArrays() - 1; i >= 0; i--) {
    auto array = attributes->GetAbstractArray(i);
    if (array && array->GetNumberOfTuples() != count) {
      attributes->RemoveArray(i);
    }
  }
}

vtkSmartPointer<vtkPolyData> MeshUtils::repair_mesh(vtkSmartPointer<vtkPolyData> mesh, bool extract_largest) {
  // Line-only / vertex-only polydata (e.g. contours) has no polygons to repair;
  // the triangulation and cleanup steps below would discard its cells.
  if (mesh->GetNumberOfPolys() == 0) {
    return mesh;
  }

  // An array without a value for every point cannot follow the mesh through the steps below.  They
  // copy the fields point by point and would read past the end of it, so leave such arrays behind.
  auto input = vtkSmartPointer<vtkPolyData>::New();
  input->ShallowCopy(mesh);
  remove_mismatched_arrays(input->GetPointData(), input->GetNumberOfPoints());
  remove_mismatched_arrays(input->GetCellData(), input->GetNumberOfCells());

  auto triangle_filter = vtkSmartPointer<vtkTriangleFilter>::New();
  triangle_filter->SetInputData(input);
  triangle_filter->PassLinesOff();
  triangle_filter->Update();

  vtkSmartPointer<vtkPolyData> triangulated = triangle_filter->GetOutput();

  if (extract_largest) {
    auto connectivity = vtkSmartPointer<vtkPolyDataConnectivityFilter>::New();
    connectivity->SetInputData(triangulated);
    connectivity->SetExtractionModeToLargestRegion();
    connectivity->Update();
    triangulated = connectivity->GetOutput();
  }

  auto fix_triangles = [&](vtkSmartPointer<vtkPolyData> triangles) {
    auto fixed = Mesh(triangles).fixNonManifold();

    // remove deleted triangles and clean up
    auto recreated = MeshUtils::recreate_mesh(fixed.getVTKMesh());

    auto final = MeshUtils::remove_zero_area_triangles(recreated);

    if (extract_largest) {
      // Again, and only now that the mesh has stopped changing.  Removing the zero-area triangles
      // above can strand a patch that touches the surface at a single vertex, which the connectivity
      // filter at the top cannot see because it treats a shared corner as a connection.
      final = MeshUtils::extract_largest_edge_connected_component(final);
    }
    return final;
  };

  auto cleaned = MeshUtils::clean_mesh(triangulated);
  auto final = fix_triangles(cleaned);

  if (cleaned->GetNumberOfPoints() < triangulated->GetNumberOfPoints() && !MeshUtils::is_closed(final) &&
      is_closed_manifold(triangulated)) {
    // Where a surface touches itself at a point, merging the two copies of that point can make an
    // edge non-manifold, and fixing that deletes faces and opens the mesh.  If the mesh was closed
    // and manifold to begin with, repair it without merging instead (#2743).
    auto unmerged = fix_triangles(triangulated);
    if (is_closed_manifold(unmerged)) {
      return unmerged;
    }
  }

  return final;
}

bool MeshUtils::is_contour(vtkSmartPointer<vtkPolyData> poly_data) {
  if (!poly_data) {
    return false;
  }
  // A surface mesh has 2D cells (polygons or triangle strips); a contour has only line cells.
  if (poly_data->GetNumberOfPolys() > 0 || poly_data->GetNumberOfStrips() > 0) {
    return false;
  }
  return poly_data->GetNumberOfLines() > 0;
}

//---------------------------------------------------------------------------
void MeshUtils::transfer_point_data(vtkSmartPointer<vtkPolyData> source, vtkSmartPointer<vtkPolyData> target) {
  if (!source || !target || source->GetNumberOfCells() == 0 || target->GetNumberOfPoints() == 0) {
    return;
  }

  auto source_data = source->GetPointData();

  // Only fields that give one value per source point can be interpolated.  Normals are left to the
  // caller to recompute from the new geometry.
  std::vector<std::string> names;
  for (int i = 0; i < source_data->GetNumberOfArrays(); i++) {
    auto array = source_data->GetArray(i);
    if (!array || !array->GetName()) {
      continue;
    }
    std::string name = array->GetName();
    if (name == "Normals" || name == "normals") {
      continue;
    }
    if (array->GetNumberOfTuples() != source->GetNumberOfPoints()) {
      continue;
    }
    names.push_back(name);
  }
  if (names.empty()) {
    return;
  }

  auto locator = vtkSmartPointer<vtkCellLocator>::New();
  locator->SetDataSet(source);
  locator->BuildLocator();

  vtkIdType num_points = target->GetNumberOfPoints();

  // Gather just the fields to carry, so vtkPointData does the type handling and the per-array
  // interpolation without touching the ones that were skipped
  auto fields = vtkSmartPointer<vtkPointData>::New();
  for (const auto& name : names) {
    fields->AddArray(source_data->GetArray(name.c_str()));
  }

  auto interpolated = vtkSmartPointer<vtkPointData>::New();
  interpolated->InterpolateAllocate(fields, num_points);
  // size the arrays up front: the loop below writes them from several threads at once, so no tuple
  // may trigger a reallocation
  interpolated->SetNumberOfTuples(num_points);

  tbb::parallel_for(tbb::blocked_range<vtkIdType>(0, num_points), [&](const tbb::blocked_range<vtkIdType>& range) {
    auto cell = vtkSmartPointer<vtkGenericCell>::New();
    auto ids = vtkSmartPointer<vtkIdList>::New();
    std::vector<double> weights(std::max(3, source->GetMaxCellSize()));

    for (vtkIdType i = range.begin(); i < range.end(); i++) {
      double point[3];
      target->GetPoint(i, point);

      double closest[3];
      vtkIdType cell_id = -1;
      int sub_id = 0;
      double dist2 = 0;
      locator->FindClosestPoint(point, closest, cell, cell_id, sub_id, dist2);
      if (cell_id < 0) {
        continue;
      }

      double pcoords[3];
      cell->EvaluatePosition(closest, nullptr, sub_id, pcoords, dist2, weights.data());

      ids->Reset();
      for (vtkIdType p = 0; p < cell->GetNumberOfPoints(); p++) {
        ids->InsertNextId(cell->GetPointId(p));
      }
      interpolated->InterpolatePoint(fields, i, ids, weights.data());
    }
  });

  for (const auto& name : names) {
    auto array = interpolated->GetArray(name.c_str());
    if (array) {
      target->GetPointData()->AddArray(array);
    }
  }
}

}  // namespace shapeworks
