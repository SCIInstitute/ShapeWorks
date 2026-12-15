#pragma once

#include "Eigen/Core"
#include "Eigen/Dense"
#include "Mesh.h"
#include "ShapeworksUtils.h"

class vtkActor;

namespace shapeworks {
/**
 * \class MeshUtils
 * \ingroup Group-Mesh
 *
 * This class provides helper functions for meshes
 *
 */
class MeshUtils {
 public:
  /// computes a rigid transformation from source to target using vtkIterativeClosestPointTransform
  static const vtkSmartPointer<vtkMatrix4x4> createICPTransform(const Mesh source, const Mesh target,
                                                                Mesh::AlignmentType align,
                                                                const unsigned iterations = 20,
                                                                bool meshTransform = false);

  /// Mesh from mesh or image file
  static Mesh create_mesh_from_file(std::string filename, double iso_value = 0.5);

  /// Thread safe reading of a mesh, uses a lock
  static Mesh threadSafeReadMesh(std::string filename);

  /// Thread safe writing of a mesh, uses a lock
  static void threadSafeWriteMesh(std::string filename, Mesh mesh);

  /// calculate bounding box incrementally for meshes
  static PhysicalRegion boundingBox(const std::vector<std::string>& filenames, bool center = false);

  /// calculate bounding box incrementally for meshes
  static PhysicalRegion boundingBox(const std::vector<std::reference_wrapper<const Mesh> >& meshes,
                                    bool center = false);

  /// calculate bounding box incrementally for meshes
  static PhysicalRegion boundingBox(const std::vector<Mesh>& meshes, bool center = false);

  /// determine the reference mesh
  static int findReferenceMesh(std::vector<Mesh>& meshes, int random_subset_size = -1);

  /// boundary loop extractor for a given mesh
  static Mesh extract_boundary_loop(Mesh mesh);

  /// shared boundary extractor for the left and right mesh
  static std::array<Mesh, 3> shared_boundary_extractor(const Mesh& mesh_l, const Mesh& mesh_r, double tol);

  /// generates and adds normals for points and faces for each mesh in given set of meshes
  static void generateNormals(const std::vector<std::reference_wrapper<Mesh> >& meshes, bool forceRegen = false);

  /// computes average normals for each point in given set of meshes
  static Field computeMeanNormals(const std::vector<std::string>& filenames, bool autoGenerateNormals = true);

  /// computes average normals for each point in given set of meshes
  static Field computeMeanNormals(const std::vector<std::reference_wrapper<const Mesh> >& meshes);

  /// This function visualizes vector and scalar fields for FFCs
  void visualizeVectorFieldForFFCs(std::shared_ptr<Mesh> mesh);

  /// Used as an auxiliary function for vector field visualizations
  vtkSmartPointer<vtkActor> getArrow(Eigen::Vector3d start, Eigen::Vector3d end);

  static int evaluate_triangle_position(const double x[3], double closestPoint[3], int& subId, double pcoords[3],
                                        double& dist2, double weights[], double pt3[3], double pt1[3], double pt2[3]);

  /// Clean mesh (merge points and remove degenerate cells)
  static vtkSmartPointer<vtkPolyData> clean_mesh(vtkSmartPointer<vtkPolyData> mesh);

  /// Remove zero area triangles from a mesh.  Their neighbors are joined up where possible, so that a
  /// closed mesh stays closed.  Cells that are not triangles are dropped.
  static vtkSmartPointer<vtkPolyData> remove_zero_area_triangles(vtkSmartPointer<vtkPolyData> mesh);

  /// Return true if the mesh contains any (near) zero-area triangle
  static bool has_zero_area_triangles(vtkSmartPointer<vtkPolyData> mesh);

  /// Return true if the mesh contains any cell that is not a 3-point cell (e.g. empty cells)
  static bool has_non_triangle_cells(vtkSmartPointer<vtkPolyData> mesh);

  /// Return true if the mesh has no boundary edges
  static bool is_closed(vtkSmartPointer<vtkPolyData> mesh);

  /// Return the number of boundary edges (edges used by only one face)
  static int count_boundary_edges(vtkSmartPointer<vtkPolyData> mesh);

  /// Recreate mesh, dropping deleted cells
  static vtkSmartPointer<vtkPolyData> recreate_mesh(vtkSmartPointer<vtkPolyData> mesh);

  /// Keep only the largest group of faces joined edge-to-edge, dropping any point left unused.
  /// vtkPolyDataConnectivityFilter joins faces that merely share a corner, so it cannot separate a
  /// scrap that hangs off the surface by a single vertex.  Solvers that walk the mesh by its edges
  /// -- igl::biharmonic_coordinates among them -- see such a scrap as its own component and fail.
  static vtkSmartPointer<vtkPolyData> extract_largest_edge_connected_component(vtkSmartPointer<vtkPolyData> mesh);

  /// Repair mesh: triangulate, optionally extract largest component, clean, fix non-manifold, remove zero-area
  /// triangles
  static vtkSmartPointer<vtkPolyData> repair_mesh(vtkSmartPointer<vtkPolyData> mesh, bool extract_largest = true);

  /// Return true if the polydata is a contour (line cells) rather than a surface mesh (face cells).
  /// A surface mesh has polygon or triangle-strip cells; a contour has only line cells. This is more
  /// robust than inspecting the first cell, whose type/point-count can vary within a mesh.
  static bool is_contour(vtkSmartPointer<vtkPolyData> poly_data);

  /// Carry the scalar fields of one mesh onto the points of another.  Each target point takes the
  /// value interpolated across the closest triangle of the source, so the two meshes need not share
  /// a vertex count or a topology.  Normals are not carried over: they describe the geometry, which
  /// is the part that changed.
  static void transfer_point_data(vtkSmartPointer<vtkPolyData> source, vtkSmartPointer<vtkPolyData> target);
};
}  // namespace shapeworks
