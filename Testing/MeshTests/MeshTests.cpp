#include <igl/boundary_loop.h>
#include <igl/point_mesh_squared_distance.h>
#include <vtkCellArray.h>
#include <vtkClipClosedSurface.h>
#include <vtkDoubleArray.h>
#include <vtkFloatArray.h>
#include <vtkPlane.h>
#include <vtkPlaneCollection.h>
#include <vtkPoints.h>
#include <vtkSphereSource.h>
#include <vtkTriangleFilter.h>
#include <vtksys/SystemTools.hxx>

#include <chrono>
#include <fstream>
#include <map>
#include <set>

#include "Image.h"
#include "Mesh.h"
#include "MeshUtils.h"
#include "MeshWarper.h"
#include "ParticleSystem.h"
#include "ParticleSystemEvaluation.h"
#include "ShapeworksUtils.h"
#include "Testing.h"

using namespace shapeworks;

TEST(MeshTests, meshLocators) {
  Mesh mesh1(std::string(TEST_DATA_DIR) + "/butterfly.vtk");
  Mesh mesh2(std::string(TEST_DATA_DIR) + "/smoothsinc.vtp");
  Point center_1 = mesh1.center();
  Point center_2 = mesh2.center();
  int center_id_1 = mesh1.closestPointId(center_1);
  int center_id_2 = mesh2.closestPointId(center_2);
  Point center_point_1 = mesh1.getPoint(center_id_1);
  Point center_point_2 = mesh2.getPoint(center_id_2);
  ASSERT_TRUE(center_id_1 != center_id_2 &&  // ensure next test doesn't succeed by coincidene
              center_point_1 != center_point_2);

  mesh2 = mesh1;                                               // mesh2 should no longer use cached locators from mesh1
  ASSERT_TRUE(mesh2.center() != center_2);                     // function doesn't update any locators, so uses cached
  ASSERT_TRUE(mesh2.getPoint(center_id_1) == center_point_1);  // doesn't update locators
  ASSERT_TRUE(mesh2.closestPointId(center_1) == center_id_1);  // updates point locater, so noop
}

TEST(MeshTests, corruptFileThrowsTest) {
  // A malformed VTK file (the POLYGONS size count does not match the connectivity that follows)
  // used to be read as partial/garbage data and could crash downstream filters. Reading it should
  // now raise an error instead. (#2048)
  const std::string corrupt_vtk =
      "# vtk DataFile Version 4.2\n"
      "vtk output\n"
      "ASCII\n"
      "DATASET POLYDATA\n"
      "POINTS 5 float\n"
      "0 10 0\n"
      "10 10 0\n"
      "5 5 0\n"
      "10 0 0\n"
      "0 0 0\n"
      "POLYGONS 2 6\n"
      "3 0 1 2 \n"
      "3 2 3 4 \n";

  auto dir = TestUtils::Instance().get_output_dir("corrupt_file_throws_test");
  std::string path = dir + "/corrupt.vtk";
  std::ofstream out(path);
  out << corrupt_vtk;
  out.close();

  ASSERT_ANY_THROW(Mesh mesh(path));
}

TEST(MeshTests, isContourTest) {
  auto make_points = []() {
    auto points = vtkSmartPointer<vtkPoints>::New();
    for (int i = 0; i < 4; i++) {
      points->InsertNextPoint(i, 0, 0);
    }
    return points;
  };

  // A surface mesh (two triangles) is not a contour.
  {
    auto pd = vtkSmartPointer<vtkPolyData>::New();
    pd->SetPoints(make_points());
    auto polys = vtkSmartPointer<vtkCellArray>::New();
    vtkIdType t1[3] = {0, 1, 2};
    vtkIdType t2[3] = {1, 2, 3};
    polys->InsertNextCell(3, t1);
    polys->InsertNextCell(3, t2);
    pd->SetPolys(polys);
    ASSERT_FALSE(MeshUtils::is_contour(pd));
  }

  // A set of line segments is a contour.
  {
    auto pd = vtkSmartPointer<vtkPolyData>::New();
    pd->SetPoints(make_points());
    auto lines = vtkSmartPointer<vtkCellArray>::New();
    vtkIdType l1[2] = {0, 1};
    vtkIdType l2[2] = {1, 2};
    lines->InsertNextCell(2, l1);
    lines->InsertNextCell(2, l2);
    pd->SetLines(lines);
    ASSERT_TRUE(MeshUtils::is_contour(pd));
  }

  // A single polyline (more than two points in one cell) is still a contour.
  {
    auto pd = vtkSmartPointer<vtkPolyData>::New();
    pd->SetPoints(make_points());
    auto lines = vtkSmartPointer<vtkCellArray>::New();
    vtkIdType poly[4] = {0, 1, 2, 3};
    lines->InsertNextCell(4, poly);
    pd->SetLines(lines);
    ASSERT_TRUE(MeshUtils::is_contour(pd));
  }

  // A surface mesh whose first cell is a line (mixed cells) is NOT a contour. The old
  // first-cell heuristic misclassified this as a contour. (#2457)
  {
    auto pd = vtkSmartPointer<vtkPolyData>::New();
    pd->SetPoints(make_points());
    auto lines = vtkSmartPointer<vtkCellArray>::New();
    vtkIdType l1[2] = {0, 1};
    lines->InsertNextCell(2, l1);
    pd->SetLines(lines);
    auto polys = vtkSmartPointer<vtkCellArray>::New();
    vtkIdType t1[3] = {0, 1, 2};
    polys->InsertNextCell(3, t1);
    pd->SetPolys(polys);
    ASSERT_EQ(pd->GetCell(0)->GetNumberOfPoints(), 2);  // first cell really is the line
    ASSERT_FALSE(MeshUtils::is_contour(pd));
  }
}

TEST(MeshTests, writeTest1) {
  Mesh ellipsoid(std::string(TEST_DATA_DIR) + "/ellipsoid_01.vtk");
  ellipsoid.write(std::string(TEST_DATA_DIR) + "/ellipsoidBinary.vtk", true);

  Mesh ellipsoidBinary(std::string(TEST_DATA_DIR) + "/ellipsoidBinary.vtk");

  ASSERT_TRUE(ellipsoid == ellipsoidBinary);
}

TEST(MeshTests, writeTest2) {
  Mesh ellipsoid(std::string(TEST_DATA_DIR) + "/ellipsoid_0.ply");
  ellipsoid.write(std::string(TEST_DATA_DIR) + "/ellipsoidBinary.ply", true);

  Mesh ellipsoidBinary(std::string(TEST_DATA_DIR) + "/ellipsoidBinary.ply");

  ASSERT_TRUE(ellipsoid == ellipsoidBinary);
}

TEST(MeshTests, subdivisionTest1) {
  Mesh femur(std::string(TEST_DATA_DIR) + "/m03.vtk");
  femur.applySubdivisionFilter();
  ;

  Mesh ground_truth(std::string(TEST_DATA_DIR) + "/butterfly.vtk");

  ASSERT_TRUE(femur == ground_truth);
}

TEST(MeshTests, subdivisionTest2) {
  Mesh femur(std::string(TEST_DATA_DIR) + "/m03.vtk");
  femur.applySubdivisionFilter(Mesh::SubdivisionType::Loop);

  Mesh ground_truth(std::string(TEST_DATA_DIR) + "/loop.vtk");

  ASSERT_TRUE(femur == ground_truth);
}

TEST(MeshTests, geodesicTest1) {
  Mesh ellipsoid(std::string(TEST_DATA_DIR) + "/ellipsoid_0.ply");
  const int p1 = 10;
  const int p2 = 200;
  double geodesic_dist = ellipsoid.geodesicDistance(p1, p2);

  auto pt1 = ellipsoid.getPoint(p1);
  auto pt2 = ellipsoid.getPoint(p2);
  auto euclidean_dist = pt2.EuclideanDistanceTo(pt1);

  ASSERT_TRUE(std::abs(euclidean_dist - 6.7062) < 1e-4);
  ASSERT_TRUE(std::abs(geodesic_dist - 6.55644) < 1e-4);
}

TEST(MeshTests, geodesicTest2) {
  Mesh femur(std::string(TEST_DATA_DIR) + "/m03.vtk");
  auto distField = femur.geodesicDistance(femur.getPoint(200));
  femur.setField("GeodesicDistanceToLandmark", distField, Mesh::Point);

  Mesh ground_truth(std::string(TEST_DATA_DIR) + std::string("/geodesic1.vtk"));

  ASSERT_TRUE(femur.compareField(ground_truth, "GeodesicDistanceToLandmark"));
}

TEST(MeshTests, geodesicTest3) {
  Mesh ellipsoid(std::string(TEST_DATA_DIR) + "/ellipsoid_01.vtk");

  std::vector<Point3> curve;
  curve.push_back(ellipsoid.getPoint(100));
  curve.push_back(ellipsoid.getPoint(200));
  curve.push_back(ellipsoid.getPoint(300));

  auto distField = ellipsoid.geodesicDistance(curve);
  ellipsoid.setField("GeodesicDistanceToCurve", distField, Mesh::Point);

  Mesh ground_truth(std::string(TEST_DATA_DIR) + std::string("/geodesic_curve.vtk"));

  ASSERT_TRUE(ellipsoid.compareField(ground_truth, "GeodesicDistanceToCurve"));
}

TEST(MeshTests, curvatureTest1) {
  Mesh mesh(std::string(TEST_DATA_DIR) + std::string("/ellipsoid_0.ply"));
  auto curv = mesh.curvature(Mesh::CurvatureType::Mean);
  mesh.setField("MeanCurvature", curv, Mesh::Point);

  Mesh ground_truth(std::string(TEST_DATA_DIR) + std::string("/meanCurvatureEllipsoid.vtk"));

  ASSERT_TRUE(mesh.compareField(ground_truth, "MeanCurvature", "MeanCurvature", 1e-14));
}

TEST(MeshTests, curvatureTest2) {
  Mesh mesh(std::string(TEST_DATA_DIR) + std::string("/ellipsoid_0.ply"));
  auto curv = mesh.curvature();
  mesh.setField("PrincipalCurvature", curv, Mesh::Point);

  Mesh ground_truth(std::string(TEST_DATA_DIR) + std::string("/principalCurvatureEllipsoid.vtk"));

  ASSERT_TRUE(mesh.compareField(ground_truth, "PrincipalCurvature", "PrincipalCurvature", 1e-14));
}

TEST(MeshTests, curvatureTest3) {
  Mesh mesh(std::string(TEST_DATA_DIR) + std::string("/ellipsoid_0.ply"));
  auto curv = mesh.curvature(Mesh::CurvatureType::Gaussian);
  mesh.setField("GaussianCurvature", curv, Mesh::Point);

  Mesh ground_truth(std::string(TEST_DATA_DIR) + std::string("/gaussianCurvatureEllipsoid.vtk"));

  ASSERT_TRUE(mesh.compareField(ground_truth, "GaussianCurvature", "GaussianCurvature", 1e-14));
}

TEST(MeshTests, curvatureTest4) {
  Mesh mesh(std::string(TEST_DATA_DIR) + std::string("/m03.vtk"));
  auto curv = mesh.curvature(Mesh::CurvatureType::Mean);
  mesh.setField("MeanCurvature", curv, Mesh::Point);

  Mesh ground_truth(std::string(TEST_DATA_DIR) + std::string("/meanCurvatureFemur.vtk"));

  ASSERT_TRUE(mesh.compareField(ground_truth, "MeanCurvature", "MeanCurvature", 1e-14));
}

TEST(MeshTests, curvatureTest5) {
  Mesh mesh(std::string(TEST_DATA_DIR) + std::string("/m03.vtk"));
  auto curv = mesh.curvature();
  mesh.setField("PrincipalCurvature", curv, Mesh::Point);

  Mesh ground_truth(std::string(TEST_DATA_DIR) + std::string("/principalCurvatureFemur.vtk"));

  ASSERT_TRUE(mesh.compareField(ground_truth, "PrincipalCurvature", "PrincipalCurvature", 1e-14));
}

TEST(MeshTests, curvatureTest6) {
  Mesh mesh(std::string(TEST_DATA_DIR) + std::string("/m03.vtk"));
  auto curv = mesh.curvature(Mesh::CurvatureType::Gaussian);
  mesh.setField("GaussianCurvature", curv, Mesh::Point);

  Mesh ground_truth(std::string(TEST_DATA_DIR) + std::string("/gaussianCurvatureFemur.vtk"));

  ASSERT_TRUE(mesh.compareField(ground_truth, "GaussianCurvature", "GaussianCurvature", 1e-14));
}

TEST(MeshTests, computemeannormalsTest1) {
  std::vector<std::reference_wrapper<const Mesh>> meshes;
  Mesh mesh1(std::string(TEST_DATA_DIR) + std::string("/m03_normals.vtk"));
  meshes.push_back(mesh1);
  Mesh mesh2(std::string(TEST_DATA_DIR) + std::string("/m04_normals.vtk"));
  meshes.push_back(mesh2);

  auto meanNormalsArray = MeshUtils::computeMeanNormals(meshes);
  Mesh mesh(std::string(TEST_DATA_DIR) + std::string("/m03.vtk"));
  mesh.setField("MeanNormals", meanNormalsArray, Mesh::Point);
  Mesh ground_truth(std::string(TEST_DATA_DIR) + "/meannormals.vtk");

  ASSERT_TRUE(mesh.compareField(ground_truth, "MeanNormals"));
}

TEST(MeshTests, computemeannormalsTest2) {
  std::vector<std::string> filenames;
  filenames.push_back(std::string(TEST_DATA_DIR) + std::string("/m03.vtk"));
  filenames.push_back(std::string(TEST_DATA_DIR) + std::string("/m04.vtk"));

  auto meanNormalsArray = MeshUtils::computeMeanNormals(filenames, true);
  Mesh mesh(std::string(TEST_DATA_DIR) + std::string("/m03.vtk"));
  mesh.setField("MeanNormals", meanNormalsArray, Mesh::Point);
  Mesh ground_truth(std::string(TEST_DATA_DIR) + "/meannormals.vtk");

  ASSERT_TRUE(mesh.compareField(ground_truth, "MeanNormals"));
}

TEST(MeshTests, generateNormalsTest) {
  std::vector<std::reference_wrapper<Mesh>> meshes;
  Mesh mesh1(std::string(TEST_DATA_DIR) + std::string("/m03.vtk"));
  meshes.push_back(mesh1);
  Mesh mesh2(std::string(TEST_DATA_DIR) + std::string("/m04.vtk"));
  meshes.push_back(mesh2);
  MeshUtils::generateNormals(meshes);

  Mesh ground_truth1(std::string(TEST_DATA_DIR) + std::string("/m03_normals.vtk"));
  Mesh ground_truth2(std::string(TEST_DATA_DIR) + std::string("/m04_normals.vtk"));

  ASSERT_TRUE(mesh1.compareField(ground_truth1, "Normals") && mesh2.compareField(ground_truth2, "Normals"));
}

TEST(MeshTests, readFailTest) {
  try {
    Mesh mesh(std::string(TEST_DATA_DIR) + "/foo.vtk");
  } catch (...) {
    ASSERT_TRUE(true);
    return;
  }

  ASSERT_TRUE(false);
}

TEST(MeshTests, fixelementTest) {
  Mesh femur(std::string(TEST_DATA_DIR) + "/femur.vtk");
  femur.fixElement();
  Mesh ground_truth(std::string(TEST_DATA_DIR) + "/fixElement.vtk");
  ASSERT_TRUE(femur == ground_truth);
}

TEST(MeshTests, remeshTest1) {
  Mesh ellipsoid(std::string(TEST_DATA_DIR) + "/ellipsoid_0.ply");
  ellipsoid.remesh(3000, 1.0);
  Mesh ground_truth(std::string(TEST_DATA_DIR) + "/remesh1.vtk");
  ASSERT_TRUE(ellipsoid == ground_truth);
}

TEST(MeshTests, remeshTest2) {
  Mesh ellipsoid(std::string(TEST_DATA_DIR) + "/ellipsoid_01.vtk");
  ellipsoid.remesh(1000, 2.0);
  Mesh ground_truth(std::string(TEST_DATA_DIR) + "/remesh2.vtk");
  ASSERT_TRUE(ellipsoid == ground_truth);
}

TEST(MeshTests, remeshPercentTest1) {
  Mesh femur(std::string(TEST_DATA_DIR) + "/femur.vtk");
  femur.remeshPercent(0.25, 1.0);
  Mesh ground_truth(std::string(TEST_DATA_DIR) + "/remeshPercent1.vtk");

  ASSERT_TRUE(femur == ground_truth);
}

TEST(MeshTests, remeshPercentTest2) {
  Mesh femur(std::string(TEST_DATA_DIR) + "/femur.vtk");
  femur.remeshPercent(0.10, 0.5);
  Mesh ground_truth(std::string(TEST_DATA_DIR) + "/remeshPercent2.vtk");

  ASSERT_TRUE(femur == ground_truth);
}

// Remeshing an open (clipped) mesh should hit the requested vertex count instead of piling extra
// vertices along the open boundary (#2672)
TEST(MeshTests, remeshPercentOpenMeshTest) {
  Mesh femur(std::string(TEST_DATA_DIR) + "/femur.vtk");
  femur.clip(makePlane(Point3({-91.0, 0.0, 1230.0}), makeVector({0.0, 0.0, 1.0})));
  auto num_points = femur.numPoints();
  femur.remeshPercent(0.40, 1.0);
  ASSERT_NEAR(femur.numPoints(), num_points * 0.40, num_points * 0.02);
}

// ellipsoid_01.vtk clipped by a capped plane just above one of its vertices: the cap is a fan of large
// triangles and the cut leaves thin slivers along the rim, as a cropped bone mesh does
static vtkSmartPointer<vtkPolyData> clipped_ellipsoid(double offset) {
  Mesh ellipsoid(std::string(TEST_DATA_DIR) + "/ellipsoid_01.vtk");
  auto poly_data = ellipsoid.getVTKMesh();
  double z_cut = 0.0, best = 1e30;
  for (vtkIdType i = 0; i < poly_data->GetNumberOfPoints(); i++) {
    double z = poly_data->GetPoint(i)[2];
    if (std::abs(z - 3.0) < best) {
      best = std::abs(z - 3.0);
      z_cut = z;
    }
  }
  auto plane = vtkSmartPointer<vtkPlane>::New();
  plane->SetOrigin(0, 0, z_cut + offset);
  plane->SetNormal(0, 0, -1);
  auto planes = vtkSmartPointer<vtkPlaneCollection>::New();
  planes->AddItem(plane);
  auto clip = vtkSmartPointer<vtkClipClosedSurface>::New();
  clip->SetInputData(poly_data);
  clip->SetClippingPlanes(planes);
  clip->GenerateFacesOn();
  auto triangles = vtkSmartPointer<vtkTriangleFilter>::New();
  triangles->SetInputConnection(clip->GetOutputPort());
  triangles->Update();
  return triangles->GetOutput();
}

// Repairing a closed mesh with large and small (but valid) triangles keeps it closed. The zero-area
// cutoff used to be relative to the largest triangle, so the rim triangles of a capped cut were
// deleted and the mesh opened (#2690).
TEST(MeshTests, repairKeepsClippedMeshClosedTest) {
  auto clipped = clipped_ellipsoid(1e-4);
  ASSERT_TRUE(MeshUtils::is_closed(clipped));
  auto repaired = MeshUtils::repair_mesh(clipped);
  ASSERT_TRUE(MeshUtils::is_closed(repaired));
  ASSERT_EQ(repaired->GetNumberOfCells(), clipped->GetNumberOfCells());
}

// The zero-area test is per triangle: a tiny but well-shaped triangle is kept, so a closed mesh
// stays closed (it used to be compared against the largest triangle in the mesh, #2690)
TEST(MeshTests, removeZeroAreaKeepsSmallTrianglesTest) {
  Mesh ellipsoid(std::string(TEST_DATA_DIR) + "/ellipsoid_0.ply");
  auto poly_data = MeshUtils::clean_mesh(ellipsoid.getVTKMesh());
  ASSERT_FALSE(MeshUtils::has_zero_area_triangles(poly_data));
  auto filtered = MeshUtils::remove_zero_area_triangles(poly_data);
  ASSERT_EQ(filtered->GetNumberOfCells(), poly_data->GetNumberOfCells());
  ASSERT_TRUE(MeshUtils::is_closed(filtered));
}

// Collinear triangles and non-triangle (e.g. empty) cells are found and removed
TEST(MeshTests, removeZeroAreaDegenerateTest) {
  auto points = vtkSmartPointer<vtkPoints>::New();
  points->InsertNextPoint(0, 0, 0);
  points->InsertNextPoint(1, 0, 0);
  points->InsertNextPoint(0, 1, 0);
  points->InsertNextPoint(2, 0, 0);  // collinear with points 0 and 1
  auto polys = vtkSmartPointer<vtkCellArray>::New();
  vtkIdType good[3] = {0, 1, 2};
  vtkIdType collinear[3] = {0, 1, 3};
  polys->InsertNextCell(3, good);
  polys->InsertNextCell(3, collinear);
  auto poly_data = vtkSmartPointer<vtkPolyData>::New();
  poly_data->SetPoints(points);
  poly_data->SetPolys(polys);

  ASSERT_TRUE(MeshUtils::has_zero_area_triangles(poly_data));
  ASSERT_FALSE(MeshUtils::has_non_triangle_cells(poly_data));
  ASSERT_EQ(MeshUtils::remove_zero_area_triangles(poly_data)->GetNumberOfCells(), 1);

  // Use a new polydata: the one above has already built its cell map, which would not see a cell
  // appended to its cell array and would be read out of bounds
  polys->InsertNextCell(0, good);  // an empty cell, as ACVD can produce
  auto with_empty_cell = vtkSmartPointer<vtkPolyData>::New();
  with_empty_cell->SetPoints(points);
  with_empty_cell->SetPolys(polys);
  ASSERT_TRUE(MeshUtils::has_non_triangle_cells(with_empty_cell));
  ASSERT_EQ(MeshUtils::remove_zero_area_triangles(with_empty_cell)->GetNumberOfCells(), 1);
}

namespace {
// The triangles on either side of an edge of the ellipsoid, (a, b, c) and (b, a, d), taken out of the
// mesh so that a test can put something else in their place
struct OpenedEdge {
  vtkSmartPointer<vtkPolyData> poly_data;
  vtkIdType a, b, c, d;

  OpenedEdge() {
    Mesh ellipsoid(std::string(TEST_DATA_DIR) + "/ellipsoid_0.ply");
    auto source = MeshUtils::clean_mesh(ellipsoid.getVTKMesh());
    auto ids = vtkSmartPointer<vtkIdList>::New();
    source->GetCellPoints(0, ids);
    a = ids->GetId(0);
    b = ids->GetId(1);
    c = ids->GetId(2);

    auto polys = vtkSmartPointer<vtkCellArray>::New();
    for (vtkIdType i = 1; i < source->GetNumberOfCells(); i++) {
      source->GetCellPoints(i, ids);
      if (ids->IsId(a) >= 0 && ids->IsId(b) >= 0) {
        for (vtkIdType j = 0; j < 3; j++) {
          if (ids->GetId(j) != a && ids->GetId(j) != b) {
            d = ids->GetId(j);
          }
        }
        continue;
      }
      polys->InsertNextCell(ids);
    }
    auto points = vtkSmartPointer<vtkPoints>::New();
    points->DeepCopy(source->GetPoints());
    poly_data = vtkSmartPointer<vtkPolyData>::New();
    poly_data->SetPoints(points);
    poly_data->SetPolys(polys);
  }

  vtkIdType add_point_on_edge(double t) {
    double pa[3], pb[3];
    poly_data->GetPoint(a, pa);
    poly_data->GetPoint(b, pb);
    return poly_data->GetPoints()->InsertNextPoint(pa[0] + t * (pb[0] - pa[0]), pa[1] + t * (pb[1] - pa[1]),
                                                   pa[2] + t * (pb[2] - pa[2]));
  }

  void add_face(vtkIdType i, vtkIdType j, vtkIdType k) {
    vtkIdType face[3] = {i, j, k};
    poly_data->GetPolys()->InsertNextCell(3, face);
  }
};

void expect_closed_after_removal(vtkSmartPointer<vtkPolyData> poly_data, int expected_cells) {
  ASSERT_TRUE(MeshUtils::is_closed(poly_data));
  ASSERT_TRUE(MeshUtils::has_zero_area_triangles(poly_data));
  const double area = Mesh(poly_data).getSurfaceArea();

  auto filtered = MeshUtils::remove_zero_area_triangles(poly_data);
  EXPECT_FALSE(MeshUtils::has_zero_area_triangles(filtered));
  EXPECT_TRUE(MeshUtils::is_closed(filtered));
  EXPECT_EQ(filtered->GetNumberOfCells(), expected_cells);
  EXPECT_EQ(Mesh(filtered).checkIntegrity(), "");
  EXPECT_NEAR(Mesh(filtered).getSurfaceArea(), area, 1e-6 * area);
}
}  // namespace

// Zero-area triangles between two points in the same place: deleting them without merging the points
// left a hole (#2743)
TEST(MeshTests, removeZeroAreaCoincidentPointsTest) {
  OpenedEdge edge;
  auto m1 = edge.add_point_on_edge(0.5);
  auto m2 = edge.add_point_on_edge(0.5);
  edge.add_face(edge.a, m1, edge.c);
  edge.add_face(m1, edge.b, edge.c);
  edge.add_face(edge.b, m2, edge.d);
  edge.add_face(m2, edge.a, edge.d);
  const int good_cells = edge.poly_data->GetPolys()->GetNumberOfCells();
  edge.add_face(m1, edge.a, m2);
  edge.add_face(edge.b, m1, m2);
  expect_closed_after_removal(edge.poly_data, good_cells);
}

// Zero-area triangles with three distinct points in a line, here two in a row along one edge: there
// is nothing to merge, and deleting them left a hole (#2743)
TEST(MeshTests, removeZeroAreaCollinearPointsTest) {
  OpenedEdge edge;
  auto m1 = edge.add_point_on_edge(0.25);
  auto m2 = edge.add_point_on_edge(0.5);
  edge.add_face(edge.a, m1, edge.c);
  edge.add_face(m1, m2, edge.c);
  edge.add_face(m2, edge.b, edge.c);
  edge.add_face(edge.b, edge.a, edge.d);
  edge.add_face(edge.a, m2, m1);
  edge.add_face(edge.a, edge.b, m2);
  // each flip turns a zero-area triangle and its neighbor into two good triangles
  expect_closed_after_removal(edge.poly_data, edge.poly_data->GetPolys()->GetNumberOfCells());
}

// A closed mesh that touches itself at a point stays closed. Merging the two copies of the point made
// an edge non-manifold, and the repair for that deleted faces (#2743)
TEST(MeshTests, repairKeepsTouchingMeshClosedTest) {
  Mesh ellipsoid(std::string(TEST_DATA_DIR) + "/ellipsoid_0.ply");
  auto poly_data = vtkSmartPointer<vtkPolyData>::New();
  poly_data->DeepCopy(MeshUtils::clean_mesh(ellipsoid.getVTKMesh()));
  poly_data->BuildLinks();

  // move one neighbor of a point onto another that it does not share a triangle with
  auto neighbors = [&](vtkIdType id) {
    std::set<vtkIdType> result;
    auto cells = vtkSmartPointer<vtkIdList>::New();
    auto ids = vtkSmartPointer<vtkIdList>::New();
    poly_data->GetPointCells(id, cells);
    for (vtkIdType i = 0; i < cells->GetNumberOfIds(); i++) {
      poly_data->GetCellPoints(cells->GetId(i), ids);
      for (vtkIdType j = 0; j < ids->GetNumberOfIds(); j++) {
        result.insert(ids->GetId(j));
      }
    }
    result.erase(id);
    return result;
  };
  const auto ring = neighbors(0);
  const vtkIdType first = *ring.begin();
  const auto adjacent = neighbors(first);
  vtkIdType second = -1;
  for (auto id : ring) {
    if (id != first && !adjacent.count(id)) {
      second = id;
    }
  }
  ASSERT_GE(second, 0);
  double p[3];
  poly_data->GetPoint(first, p);
  poly_data->GetPoints()->SetPoint(second, p);

  ASSERT_TRUE(MeshUtils::is_closed(poly_data));
  ASSERT_NE(Mesh(MeshUtils::clean_mesh(poly_data)).checkIntegrity(), "");  // non-manifold once merged

  auto repaired = MeshUtils::repair_mesh(poly_data);
  EXPECT_TRUE(MeshUtils::is_closed(repaired));
  EXPECT_EQ(repaired->GetNumberOfCells(), poly_data->GetNumberOfCells());
  EXPECT_EQ(Mesh(repaired).checkIntegrity(), "");
}

TEST(MeshTests, fieldGradientFloatTest) {
  // fields arrive on meshes as floats as often as doubles, and the gradient has to be computed for
  // either: a missing gradient array used to be read as a null pointer
  Mesh ellipsoid(std::string(TEST_DATA_DIR) + "/ellipsoid_01.vtk");

  auto height = vtkSmartPointer<vtkFloatArray>::New();
  height->SetName("height");
  height->SetNumberOfValues(ellipsoid.numPoints());
  for (int i = 0; i < ellipsoid.numPoints(); i++) {
    height->SetValue(i, ellipsoid.getPoint(i)[2]);
  }
  ellipsoid.setField("height", height, Mesh::Point);

  auto gradient = ellipsoid.computeFieldGradientAtPoint("height", ellipsoid.getPoint(100));

  ASSERT_TRUE(gradient.allFinite());
  ASSERT_GT(gradient.norm(), 0.0);

  auto names = ellipsoid.getFieldNames();
  ASSERT_NE(std::find(names.begin(), names.end(), "gradient_height"), names.end());
}

TEST(MeshTests, repairKeepsFieldsTest) {
  // grooming repairs every mesh before anything else, so the fields have to survive it
  Mesh femur(std::string(TEST_DATA_DIR) + "/femurThreeFields.vtk");

  auto values = femur.getField("distance", Mesh::Point);
  std::map<std::array<double, 3>, double> before;
  for (int i = 0; i < femur.numPoints(); i++) {
    auto point = femur.getPoint(i);
    before[{point[0], point[1], point[2]}] = values->GetTuple1(i);
  }

  Mesh repaired(MeshUtils::repair_mesh(femur.getVTKMesh()));

  auto names = repaired.getFieldNames();
  ASSERT_NE(std::find(names.begin(), names.end(), "distance"), names.end());
  ASSERT_NE(std::find(names.begin(), names.end(), "bloop"), names.end());
  // "max" holds a single value, not one per point, so it cannot be carried and must not be read as if it could
  ASSERT_EQ(std::find(names.begin(), names.end(), "max"), names.end());

  // repair renumbers points, so check that each one kept the value belonging to its position
  int checked = 0;
  for (int i = 0; i < repaired.numPoints(); i++) {
    auto point = repaired.getPoint(i);
    auto match = before.find({point[0], point[1], point[2]});
    if (match != before.end()) {
      ASSERT_EQ(repaired.getFieldValue("distance", i), match->second);
      checked++;
    }
  }
  ASSERT_GT(checked, 0);
}

TEST(MeshTests, remeshKeepsFieldsTest) {
  Mesh femur(std::string(TEST_DATA_DIR) + "/femurThreeFields.vtk");

  // the third field of this mesh holds a single value rather than one per point, so it is not
  // something that can be carried onto different vertices
  std::vector<std::string> fields{"distance", "bloop"};

  std::vector<double> minimums;
  std::vector<double> maximums;
  for (const auto& field : fields) {
    double range[2];
    femur.getField(field, Mesh::Point)->GetRange(range);
    minimums.push_back(range[0]);
    maximums.push_back(range[1]);
  }

  femur.remeshPercent(0.25, 1.0);

  auto remeshed = femur.getFieldNames();
  for (int i = 0; i < fields.size(); i++) {
    ASSERT_NE(std::find(remeshed.begin(), remeshed.end(), fields[i]), remeshed.end());
    // a value for every new vertex, not just the ones that happen to line up with an old one
    for (int p = 0; p < femur.numPoints(); p++) {
      double value = femur.getFieldValue(fields[i], p);
      ASSERT_GE(value, minimums[i]);
      ASSERT_LE(value, maximums[i]);
    }
  }
}

TEST(MeshTests, remeshInterpolatesFieldsTest) {
  Mesh ellipsoid(std::string(TEST_DATA_DIR) + "/ellipsoid_01.vtk");

  // a field that follows the geometry, so the values carried onto the new vertices can be checked
  auto height = vtkSmartPointer<vtkDoubleArray>::New();
  height->SetName("height");
  height->SetNumberOfValues(ellipsoid.numPoints());
  for (int i = 0; i < ellipsoid.numPoints(); i++) {
    height->SetValue(i, ellipsoid.getPoint(i)[2]);
  }
  ellipsoid.setField("height", height, Mesh::Point);

  ellipsoid.remesh(300, 1.0);

  for (int i = 0; i < ellipsoid.numPoints(); i++) {
    ASSERT_NEAR(ellipsoid.getFieldValue("height", i), ellipsoid.getPoint(i)[2], 1.0);
  }
}

TEST(MeshTests, smoothTest1) {
  Mesh femur(std::string(TEST_DATA_DIR) + "/femur.vtk");
  femur.smooth(10, 0.01);
  Mesh ground_truth(std::string(TEST_DATA_DIR) + "/smooth1.vtk");

  ASSERT_TRUE(femur == ground_truth);
}

TEST(MeshTests, smoothTest2) {
  Mesh femur(std::string(TEST_DATA_DIR) + "/femur.vtk");
  femur.smooth();
  Mesh ground_truth(std::string(TEST_DATA_DIR) + "/smooth2.vtk");

  ASSERT_TRUE(femur == ground_truth);
}

TEST(MeshTests, smoothSincTest) {
  Mesh femur(std::string(TEST_DATA_DIR) + "/la-bin.vtk");
  femur.smoothSinc(10, 0.05);
  Mesh ground_truth(std::string(TEST_DATA_DIR) + "/smoothsinc.vtp");

  ASSERT_TRUE(femur == ground_truth);
}

TEST(MeshTests, invertNormalsTest) {
  Mesh femur(std::string(TEST_DATA_DIR) + "/femur.vtk");
  femur.invertNormals();
  Mesh ground_truth(std::string(TEST_DATA_DIR) + "/invertnormals.vtk");

  ASSERT_TRUE(femur == ground_truth);
}

TEST(MeshTests, reflectTest1) {
  Mesh femur(std::string(TEST_DATA_DIR) + "/femur.vtk");
  femur.reflect(Axis::X);
  Mesh ground_truth(std::string(TEST_DATA_DIR) + "/reflect1.vtk");

  ASSERT_TRUE(femur == ground_truth);
}

TEST(MeshTests, reflectTest2) {
  Mesh femur(std::string(TEST_DATA_DIR) + "/femur.vtk");
  femur.reflect(Axis::Y);
  Mesh ground_truth(std::string(TEST_DATA_DIR) + "/reflect2.vtk");

  ASSERT_TRUE(femur == ground_truth);
}

TEST(MeshTests, fillHolesTest) {
  Mesh femur(std::string(TEST_DATA_DIR) + "/femur.vtk");
  femur.fillHoles();
  Mesh ground_truth(std::string(TEST_DATA_DIR) + "/fillholes.vtk");

  ASSERT_TRUE(femur == ground_truth);
}

TEST(MeshTests, cleanDuplicateFacesTest) {
  // closed tetrahedron
  Eigen::MatrixXd points(5, 3);
  points << 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0.5, -0.5, 0.2;
  Eigen::MatrixXi tet(4, 3);
  tet << 0, 2, 1, 0, 1, 3, 1, 2, 3, 0, 3, 2;

  // a doubled fin triangle hanging off edge (0,1) is removed entirely, along with its tip point
  Eigen::MatrixXi fin(6, 3);
  fin << tet, Eigen::RowVector3i(0, 1, 4), Eigen::RowVector3i(1, 4, 0);
  Mesh fin_mesh(points, fin);
  fin_mesh.clean();
  ASSERT_EQ(fin_mesh.numFaces(), 4);
  ASSERT_EQ(fin_mesh.numPoints(), 4);
  ASSERT_FALSE(fin_mesh.detectNonManifold());

  // a duplicate of a real surface face keeps one copy rather than opening a hole
  Eigen::MatrixXi dup(5, 3);
  dup << tet, Eigen::RowVector3i(1, 0, 2);
  Mesh dup_mesh(points.topRows(4), dup);
  dup_mesh.clean();
  ASSERT_EQ(dup_mesh.numFaces(), 4);
  ASSERT_EQ(dup_mesh.numPoints(), 4);
}

TEST(MeshTests, probeVolumeTest) {
  Mesh femur(std::string(TEST_DATA_DIR) + "/femur.vtk");
  femur.probeVolume(Image(std::string(TEST_DATA_DIR) + "/femurVtkDT.nrrd"));
  Mesh ground_truth(std::string(TEST_DATA_DIR) + "/probe.vtk");

  ASSERT_TRUE(femur == ground_truth);
}

TEST(MeshTests, clipTest1) {
  Mesh femur(std::string(TEST_DATA_DIR) + "/femur.vtk");
  femur.clip(
      makePlane(Point3({-91.0, 0.0, 1230.0}), makeVector({0.0, 0.0, 1.0})));  // clip upper half of mesh from center
  Mesh ground_truth(std::string(TEST_DATA_DIR) + "/clip1.vtk");

  ASSERT_TRUE(femur == ground_truth);
}

TEST(MeshTests, clipTest2) {
  Mesh femur(std::string(TEST_DATA_DIR) + "/femur.vtk");
  femur.clip(
      makePlane(Point3({-91.0, 0.0, 1230.0}), makeVector({0.0, 0.0, -1.0})));  // clip lower half of mesh from center
  Mesh ground_truth(std::string(TEST_DATA_DIR) + "/clip2.vtk");

  ASSERT_TRUE(femur == ground_truth);
}

TEST(MeshTests, clipTest3) {
  Mesh femur(std::string(TEST_DATA_DIR) + "/femur.vtk");
  femur.clip(
      makePlane(Point3({-60.0, 10.0, 1235.0}), makeVector({-5.0, 3.14159, 1.0})));  // clip arbitrary mesh from an edge
  Mesh ground_truth(std::string(TEST_DATA_DIR) + "/clip3.vtk");

  ASSERT_TRUE(femur == ground_truth);
}

TEST(MeshTests, translateTest1) {
  Mesh femur(std::string(TEST_DATA_DIR) + "/femur.vtk");
  femur.translate(makeVector({1.0, 1.0, 1.0}));
  Mesh ground_truth(std::string(TEST_DATA_DIR) + "/translate1.vtk");

  ASSERT_TRUE(femur == ground_truth);
}

TEST(MeshTests, translateTest2) {
  Mesh femur(std::string(TEST_DATA_DIR) + "/femur.vtk");
  femur.translate(makeVector({-10.0, -10.0, -10.0}));
  Mesh ground_truth(std::string(TEST_DATA_DIR) + "/translate2.vtk");

  ASSERT_TRUE(femur == ground_truth);
}

TEST(MeshTests, translateTest3) {
  Mesh femur(std::string(TEST_DATA_DIR) + "/femur.vtk");
  femur.translate(makeVector({0, 0, 1.0}));
  Mesh ground_truth(std::string(TEST_DATA_DIR) + "/translate3.vtk");

  ASSERT_TRUE(femur == ground_truth);
}

TEST(MeshTests, scaleTest1) {
  Mesh femur(std::string(TEST_DATA_DIR) + "/femur.vtk");
  femur.scale(makeVector({1.0, 1.0, 1.0}));
  Mesh ground_truth(std::string(TEST_DATA_DIR) + "/scale1.vtk");

  ASSERT_TRUE(femur == ground_truth);
}

TEST(MeshTests, scaleTest2) {
  Mesh femur(std::string(TEST_DATA_DIR) + "/femur.vtk");
  femur.scale(makeVector({-1.0, 1.5, 1.0}));
  Mesh ground_truth(std::string(TEST_DATA_DIR) + "/scale2.vtk");

  ASSERT_TRUE(femur == ground_truth);
}

TEST(MeshTests, clipClosedSurfaceTest1) {
  Point p({10.0, 0.0, 10.0});
  Vector n(makeVector({0, 850, 0}));

  Mesh femur(std::string(TEST_DATA_DIR) + "/femur.vtk");
  femur.clipClosedSurface(makePlane(p, n));
  Mesh ground_truth(std::string(TEST_DATA_DIR) + "/clipClosed1.vtk");

  ASSERT_TRUE(femur == ground_truth);
}

TEST(MeshTests, centerTest) {
  Mesh femur(std::string(TEST_DATA_DIR) + "/femur.ply");
  Point3 center(femur.center());

  ASSERT_TRUE(epsEqual(center, Point3({90.7541, -160.557, -673.572}), 1e-3));
}

TEST(MeshTests, centerofmassTest) {
  Mesh femur(std::string(TEST_DATA_DIR) + "/femur.ply");
  Point3 com(femur.centerOfMass());

  ASSERT_TRUE(epsEqual(com, Point3({92.6201, -157.662, -666.611}), 1e-3));
}

TEST(MeshTests, toImageTest1) {
  Mesh femur(std::string(TEST_DATA_DIR) + "/femur.ply");
  Image image = femur.toImage();
  Image ground_truth(std::string(TEST_DATA_DIR) + "/femurImage.nrrd");

  ASSERT_TRUE(image == ground_truth);
}

TEST(MeshTests, toImageTest2) {
  Mesh femur(std::string(TEST_DATA_DIR) + "/femur.ply");

  // pass the region (should be identical)
  Image image = femur.toImage(femur.boundingBox());
  Image ground_truth(std::string(TEST_DATA_DIR) + "/femurImage.nrrd");

  ASSERT_TRUE(image == ground_truth);
}

TEST(MeshTests, toImageTest3) {
  Mesh femur(std::string(TEST_DATA_DIR) + "/femur.ply");

  // pad the region
  auto bbox = femur.boundingBox();
  Image image = femur.toImage(bbox.pad(1.5));
  Image ground_truth(std::string(TEST_DATA_DIR) + "/femurImagePad.nrrd");

  ASSERT_TRUE(image == ground_truth);
}

TEST(MeshTests, toImageTest4) {
  Mesh femur(std::string(TEST_DATA_DIR) + "/femur.ply");
  auto bbox = femur.boundingBox();
  Image image = femur.toImage(bbox.pad(1.5), Point({0.5, 1.5, 12.5}));
  Image ground_truth(std::string(TEST_DATA_DIR) + "/femurImagePadSpace.nrrd");

  ASSERT_TRUE(image == ground_truth);
}

TEST(MeshTests, boundingBoxTest1) {
  std::string meshes_location = std::string(TEST_DATA_DIR) + std::string("/");
  std::vector<std::string> meshes = {meshes_location + "m03_L_femur.ply", meshes_location + "m04_L_femur.ply",
                                     meshes_location + "femur.ply", meshes_location + "ellipsoid_0.ply",
                                     meshes_location + "femur.vtk"};

  auto region = MeshUtils::boundingBox(meshes);
  Point min({-112.139, -192.471, -1217.76});
  Point max({135.026, 21.495, 1248.45});

  ASSERT_TRUE(epsEqual(region.min, min, 1e-2) && epsEqual(region.max, max, 1e-2));
}

TEST(MeshTests, boundingBoxTest2) {
  Mesh mesh1(std::string(TEST_DATA_DIR) + std::string("/m03_L_femur.ply"));
  Mesh mesh2(std::string(TEST_DATA_DIR) + std::string("/m04_L_femur.ply"));
  Mesh mesh3(std::string(TEST_DATA_DIR) + std::string("/femur.ply"));
  Mesh mesh4(std::string(TEST_DATA_DIR) + std::string("/ellipsoid_0.ply"));
  Mesh mesh5(std::string(TEST_DATA_DIR) + std::string("/femur.vtk"));

  std::vector<std::reference_wrapper<const Mesh>> meshes{mesh1, mesh2, mesh3, mesh4, mesh5};

  auto region = MeshUtils::boundingBox(meshes);
  Point min({-112.139, -192.471, -1217.76});
  Point max({135.026, 21.495, 1248.45});

  ASSERT_TRUE(epsEqual(region.min, min, 1e-2) && epsEqual(region.max, max, 1e-2));
}

TEST(MeshTests, antialiasTest3) {
  Mesh mesh(std::string(TEST_DATA_DIR) + "/femur.ply");
  Image aa1(mesh.toImage(mesh.boundingBox().pad(3.0)));
  aa1.antialias(50, 0.0);
  Image ground_truth(std::string(TEST_DATA_DIR) + "/antialiasMesh.nrrd");

  ASSERT_TRUE(aa1 == ground_truth);
}

TEST(MeshTests, toDistanceTransformTest1) {
  Mesh femur(std::string(TEST_DATA_DIR) + "/femur_remesh.ply");
  Image image = femur.toDistanceTransform(PhysicalRegion(), Point3({5., 5., 5.}));
  Image ground_truth(std::string(TEST_DATA_DIR) + "/femur_remesh_dt.nrrd");

  ASSERT_TRUE(image == ground_truth);
}

TEST(MeshTests, coverageTest) {
  Mesh femur(std::string(TEST_DATA_DIR) + "/femur.vtk");
  Mesh pelvis(std::string(TEST_DATA_DIR) + "/pelvis.vtk");
  pelvis.coverage(femur);

  Mesh baseline(std::string(TEST_DATA_DIR) + "/fm_coverage.vtk");
  ASSERT_TRUE(pelvis == baseline);
}

TEST(MeshTests, distanceTest1) {
  Mesh femur(std::string(TEST_DATA_DIR) + "/femur.vtk");
  Mesh pelvis(std::string(TEST_DATA_DIR) + "/pelvis.vtk");
  auto f2p_distances = femur.distance(pelvis, Mesh::DistanceMethod::PointToPoint);
  auto p2f_distances = pelvis.distance(femur, Mesh::DistanceMethod::PointToPoint);
  femur.setField("distance", f2p_distances[0], Mesh::Point);
  pelvis.setField("distance", p2f_distances[0], Mesh::Point);
  femur.setField("closestPoints", f2p_distances[1], Mesh::Point);
  pelvis.setField("closestPoints", p2f_distances[1], Mesh::Point);

  Mesh f2p(std::string(TEST_DATA_DIR) + "/meshdistance_point_fwd.vtk");
  Mesh p2f(std::string(TEST_DATA_DIR) + "/meshdistance_point_rev.vtk");
  ASSERT_TRUE(femur == f2p);
  ASSERT_TRUE(pelvis == p2f);
}

TEST(MeshTests, distanceTest2) {
  Mesh femur1(std::string(TEST_DATA_DIR) + "/m03_L_femur.ply");
  Mesh femur2(std::string(TEST_DATA_DIR) + "/m04_L_femur.ply");
  auto fwd_distances = femur1.distance(femur2, Mesh::DistanceMethod::PointToCell);
  auto rev_distances = femur2.distance(femur1, Mesh::DistanceMethod::PointToCell);
  femur1.setField("distance", fwd_distances[0], Mesh::Point);
  femur2.setField("distance", rev_distances[0], Mesh::Point);

  Mesh fwd(std::string(TEST_DATA_DIR) + "/meshdistance_cell_fwd.vtk");
  Mesh rev(std::string(TEST_DATA_DIR) + "/meshdistance_cell_rev.vtk");
  ASSERT_TRUE(femur1 == fwd);
  ASSERT_TRUE(femur2 == rev);
}

TEST(MeshTests, pointsTest) {
  Mesh ellipsoid(std::string(TEST_DATA_DIR) + "/simple_ellipsoid.ply");
  auto verts = ellipsoid.points();
  Point3 p0({verts.row(0)[0], verts.row(0)[1], verts.row(0)[2]});
  Point3 g0({1.12801208e+01, 1.84252377e+01, 2.66504917e+01});
  Point3 pn({verts.row(verts.rows() - 1)[0], verts.row(verts.rows() - 1)[1], verts.row(verts.rows() - 1)[2]});
  Point3 gn({3.35370102e+01, 1.25301433e+00, 3.71165695e+01});

  ASSERT_TRUE(verts.rows() == 14 && verts.cols() == 3);
  ASSERT_TRUE(epsEqual(p0, g0, 1e-6));
  ASSERT_TRUE(epsEqual(pn, gn, 1e-6));
}

TEST(MeshTests, facesTest) {
  Mesh ellipsoid(std::string(TEST_DATA_DIR) + "/simple_ellipsoid.ply");
  auto faces = ellipsoid.faces();
  IPoint3 f0({faces.row(0)[0], faces.row(0)[1], faces.row(0)[2]});
  IPoint3 g0({7, 8, 4});
  IPoint3 fn({faces.row(faces.rows() - 1)[0], faces.row(faces.rows() - 1)[1], faces.row(faces.rows() - 1)[2]});
  IPoint3 gn({7, 6, 8});

  ASSERT_TRUE(faces.rows() == 24 && faces.cols() == 3);
  ASSERT_TRUE(f0 == g0);
  ASSERT_TRUE(fn == gn);
}

TEST(MeshTests, getPointTest) {
  Mesh ellipsoid(std::string(TEST_DATA_DIR) + "/simple_ellipsoid.ply");
  auto p = ellipsoid.getPoint(7);
  auto closeToP = Point3({44.7543, 2.43769, 12.953});

  ASSERT_TRUE(epsEqual(p, closeToP, 1e-4));
}

TEST(MeshTests, getFaceTest) {
  Mesh ellipsoid(std::string(TEST_DATA_DIR) + "/simple_ellipsoid.ply");
  auto f = ellipsoid.getFace(12);
  auto face = IPoint3({9, 12, 1});

  ASSERT_TRUE(f == face);
}

TEST(MeshTests, closestpointTest1) {
  Mesh ellipsoid(std::string(TEST_DATA_DIR) + "/ellipsoid_0.ply");
  ellipsoid.computeNormals();
  auto normals = ellipsoid.getField("Normals", Mesh::Point);
  auto n = normals->GetTuple3(42);
  auto v = makeVector({n[0], n[1], n[2]});
  auto p = ellipsoid.getPoint(42);
  auto pNew = p + v;
  double distance;
  vtkIdType face_id = -1;
  auto closeToP = ellipsoid.closestPoint(pNew, distance, face_id);

  ASSERT_TRUE(epsEqual(p, closeToP, 1e-2) && epsEqual(distance, 1.0, 1e-5));
}

TEST(MeshTests, closestpointTest2) {
  Mesh ellipsoid(std::string(TEST_DATA_DIR) + "/sphere_highres.ply");
  ellipsoid.computeNormals();
  auto normals = ellipsoid.getField("Normals", Mesh::Point);
  auto n = normals->GetTuple3(42);
  auto v = makeVector({n[0], n[1], n[2]});
  auto p = ellipsoid.getPoint(42);
  auto pNew = p - v * 1.1;

  double distance;
  vtkIdType face_id = -1;
  auto closeToP = ellipsoid.closestPoint(pNew, distance, face_id);

  ASSERT_TRUE(epsEqual(p, closeToP, 1e-2) && epsEqual(distance, 1.1, 1e-5));
}

TEST(MeshTests, closestpointIdTest) {
  Mesh ellipsoid(std::string(TEST_DATA_DIR) + "/ellipsoid_0.ply");
  auto p = ellipsoid.getPoint(50);
  auto id = ellipsoid.closestPointId(p);

  ASSERT_TRUE(id == 50);
}

TEST(MeshTests, fieldTest1) {
  Mesh dist(std::string(TEST_DATA_DIR) + "/meshdistance2.vtk");
  double a = dist.getFieldValue("distance", 0);
  double b = dist.getFieldValue("distance", 1000);
  double c = dist.getFieldValue("distance", dist.numPoints() - 1);

  ASSERT_TRUE(std::abs(a - 0.375761) < 1e-4);
  ASSERT_TRUE(std::abs(b - 2.18114) < 1e-4);
  ASSERT_TRUE(std::abs(c - 6.915) < 1e-4);
}

TEST(MeshTests, fieldTest2) {
  Mesh mesh(std::string(TEST_DATA_DIR) + "/la-bin.vtk");
  double a = mesh.getFieldValue("scalars", 0);
  double b = mesh.getFieldValue("scalars", 1000);
  double c = mesh.getFieldValue("Normals", 12);
  double d = mesh.getFieldValue("Normals", 5634);

  ASSERT_TRUE(a == 1);
  ASSERT_TRUE(b == 1);
  ASSERT_TRUE(std::abs(c - 0.57735) < 1e-4);
  ASSERT_TRUE(d == 0);
}

TEST(MeshTests, fieldTest3) {
  Mesh mesh(std::string(TEST_DATA_DIR) + "/la-bin.vtk");
  std::vector<double> scalarRange = range(mesh.getField("scalars", Mesh::Point));
  std::vector<double> normalsRange = range(mesh.getField("Normals", Mesh::Point));

  ASSERT_TRUE(scalarRange[0] == 1);
  ASSERT_TRUE(scalarRange[1] == 1);
  ASSERT_TRUE(normalsRange[0] == -1);
  ASSERT_TRUE(normalsRange[1] == 1);
}

// TODO: add tests for independent fields and fields on cells once #935 complete

TEST(MeshTests, icpTestRigid) {
  Mesh source(std::string(TEST_DATA_DIR) + "/m03_L_femur.ply");
  Mesh target(std::string(TEST_DATA_DIR) + "/m04_L_femur.ply");
  shapeworks::MeshTransform transform = source.createTransform(target, Mesh::Rigid);
  source.applyTransform(transform);
  Mesh ground_truth(std::string(TEST_DATA_DIR) + "/icpRigid.ply");

  ASSERT_TRUE(source == ground_truth);
}

TEST(MeshTests, icpTestSimilarity) {
  Mesh source(std::string(TEST_DATA_DIR) + "/m03_L_femur.ply");
  Mesh target(std::string(TEST_DATA_DIR) + "/m04_L_femur.ply");
  shapeworks::MeshTransform transform = source.createTransform(target);
  source.applyTransform(transform);
  Mesh ground_truth(std::string(TEST_DATA_DIR) + "/icpSimilarity.ply");

  ASSERT_TRUE(source == ground_truth);
}

TEST(MeshTests, icpTestAffine) {
  Mesh source(std::string(TEST_DATA_DIR) + "/m03_L_femur.ply");
  Mesh target(std::string(TEST_DATA_DIR) + "/m04_L_femur.ply");
  shapeworks::MeshTransform transform = source.createTransform(target, Mesh::Affine);
  source.applyTransform(transform);
  Mesh ground_truth(std::string(TEST_DATA_DIR) + "/icpAffine.ply");

  ASSERT_TRUE(source == ground_truth);
}

TEST(MeshTests, computeNormalsTest) {
  Mesh femur(std::string(TEST_DATA_DIR) + "/femur.vtk");
  femur.computeNormals();
  Mesh ground_truth(std::string(TEST_DATA_DIR) + "/normals.vtk");

  ASSERT_TRUE(femur == ground_truth);
}

void mesh_warp_test(std::string ref_mesh, std::string ref_particles, std::string target_particles,
                    std::string baseline_mesh) {
  Mesh reference(std::string(TEST_DATA_DIR) + ref_mesh);
  Mesh baseline(std::string(TEST_DATA_DIR) + baseline_mesh);

  std::string staticPath = std::string(TEST_DATA_DIR) + ref_particles;
  std::string movingPath = std::string(TEST_DATA_DIR) + target_particles;
  std::vector<std::string> paths;
  paths.push_back(staticPath);
  paths.push_back(movingPath);
  ParticleSystemEvaluation particlesystem(paths);
  Eigen::MatrixXd allPts = particlesystem.get_matrix();
  Eigen::MatrixXd staticPoints = allPts.col(0);
  Eigen::MatrixXd movingPoints = allPts.col(1);

  int numParticles = staticPoints.rows() / 3;
  staticPoints.resize(3, numParticles);
  staticPoints.transposeInPlace();
  movingPoints.resize(3, numParticles);
  movingPoints.transposeInPlace();

  MeshWarper warper;
  warper.set_warp_method(WarpMethod::Biharmonic);
  warper.set_reference_mesh(reference.getVTKMesh(), staticPoints);
  ASSERT_TRUE(warper.get_warp_available());

  Mesh output = warper.build_mesh(movingPoints);
  output.write("/tmp/baseline.vtk");
  ASSERT_TRUE(output == baseline);
}

TEST(MeshTests, warpTest1) {
  mesh_warp_test("/ellipsoid_0.ply", "/ellipsoid_0.particles", "/ellipsoid_1.particles", "/ellipsoid_warped.ply");
}

TEST(MeshTests, warpTest2) {
  mesh_warp_test("/mesh_warp/mesh_warp2.vtk", "/mesh_warp/mesh_warp2.particles", "/mesh_warp/mesh_warp2.particles",
                 "/mesh_warp/mesh_warp2_baseline.vtk");
}

TEST(MeshTests, warpTest3) {
  // the output here is terrible because the particles are bad, but this test case is included
  // because it demonstrated a crash in the mesh warping code
  mesh_warp_test("/mesh_warp/mesh_warp3.ply", "/mesh_warp/mesh_warp3.particles", "/mesh_warp/mesh_warp3b.particles",
                 "/mesh_warp/mesh_warp3_baseline.vtk");
}

TEST(MeshTests, warpTest4) {
  mesh_warp_test("/mesh_warp/lv_shared1.vtk", "/mesh_warp/lv_shared1.particles", "/mesh_warp/lv_shared1.particles",
                 "/mesh_warp/lv_shared1_baseline.vtk");
}

// This test will have to wait for #2047 to be fixed
// TEST(MeshTests, warpTest5) {
//  mesh_warp_test("/mesh_warp/lv_shared2.vtk", "/mesh_warp/lv_shared2.particles", "/mesh_warp/lv_shared2.particles",
//                 "/mesh_warp/lv_shared2_baseline.vtk");
//}

// Laplacian warp tests
TEST(MeshTests, laplacianWarpBasic) {
  // Test that Laplacian warp succeeds and produces a valid mesh
  Mesh reference(std::string(TEST_DATA_DIR) + "/ellipsoid_0.ply");

  std::string staticPath = std::string(TEST_DATA_DIR) + "/ellipsoid_0.particles";
  std::string movingPath = std::string(TEST_DATA_DIR) + "/ellipsoid_1.particles";
  std::vector<std::string> paths = {staticPath, movingPath};
  ParticleSystemEvaluation particlesystem(paths);
  Eigen::MatrixXd allPts = particlesystem.get_matrix();
  Eigen::MatrixXd staticPoints = allPts.col(0);
  Eigen::MatrixXd movingPoints = allPts.col(1);

  int numParticles = staticPoints.rows() / 3;
  staticPoints.resize(3, numParticles);
  staticPoints.transposeInPlace();
  movingPoints.resize(3, numParticles);
  movingPoints.transposeInPlace();

  MeshWarper warper;
  warper.set_warp_method(WarpMethod::Laplacian);
  warper.set_reference_mesh(reference.getVTKMesh(), staticPoints);
  ASSERT_TRUE(warper.get_warp_available());

  Mesh output = warper.build_mesh(movingPoints);
  ASSERT_TRUE(output.numPoints() > 0);
  ASSERT_TRUE(output.numFaces() > 0);

  // Verify no NaN values in output
  Eigen::MatrixXd points = output.points();
  for (int i = 0; i < points.rows(); i++) {
    ASSERT_FALSE(std::isnan(points(i, 0)));
    ASSERT_FALSE(std::isnan(points(i, 1)));
    ASSERT_FALSE(std::isnan(points(i, 2)));
  }
}

TEST(MeshTests, laplacianWarpSelfWarp) {
  // Self-warp: warping with same particles should produce mesh close to reference
  Mesh reference(std::string(TEST_DATA_DIR) + "/ellipsoid_0.ply");

  std::string staticPath = std::string(TEST_DATA_DIR) + "/ellipsoid_0.particles";
  std::vector<std::string> paths = {staticPath, staticPath};
  ParticleSystemEvaluation particlesystem(paths);
  Eigen::MatrixXd allPts = particlesystem.get_matrix();
  Eigen::MatrixXd staticPoints = allPts.col(0);

  int numParticles = staticPoints.rows() / 3;
  staticPoints.resize(3, numParticles);
  staticPoints.transposeInPlace();

  MeshWarper warper;
  warper.set_warp_method(WarpMethod::Laplacian);
  warper.set_reference_mesh(reference.getVTKMesh(), staticPoints);
  ASSERT_TRUE(warper.get_warp_available());

  // Self-warp: use same particles as reference
  Mesh output = warper.build_mesh(staticPoints);
  ASSERT_TRUE(output.numPoints() > 0);

  // Vertex count should match
  ASSERT_EQ(output.numPoints(), warper.get_num_warp_vertices());
}

TEST(MeshTests, warpMethodBenchmark) {
  // Benchmark: run both methods on the same data and print timing comparison
  std::string ref_mesh = "/mesh_warp/mesh_warp2.vtk";
  std::string ref_particles = "/mesh_warp/mesh_warp2.particles";

  Mesh reference(std::string(TEST_DATA_DIR) + ref_mesh);

  std::string staticPath = std::string(TEST_DATA_DIR) + ref_particles;
  std::vector<std::string> paths = {staticPath, staticPath};
  ParticleSystemEvaluation particlesystem(paths);
  Eigen::MatrixXd allPts = particlesystem.get_matrix();
  Eigen::MatrixXd staticPoints = allPts.col(0);
  int numParticles = staticPoints.rows() / 3;
  staticPoints.resize(3, numParticles);
  staticPoints.transposeInPlace();

  const int num_warps = 10;

  // -- Laplacian --
  {
    MeshWarper warper;
    warper.set_warp_method(WarpMethod::Laplacian);
    warper.set_reference_mesh(reference.getVTKMesh(), staticPoints);

    auto t0 = std::chrono::high_resolution_clock::now();
    warper.generate_warp();
    auto t1 = std::chrono::high_resolution_clock::now();
    double precompute_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();

    auto t2 = std::chrono::high_resolution_clock::now();
    for (int i = 0; i < num_warps; i++) {
      warper.build_mesh(staticPoints);
    }
    auto t3 = std::chrono::high_resolution_clock::now();
    double warp_ms = std::chrono::duration<double, std::milli>(t3 - t2).count();

    std::cout << "\n=== Warp Method Benchmark ===" << std::endl;
    std::cout << "Laplacian:  precompute=" << precompute_ms << "ms"
              << "  warp=" << warp_ms / num_warps << "ms/shape"
              << " (" << num_warps << " warps)" << std::endl;
  }

  // -- Biharmonic --
  {
    MeshWarper warper;
    warper.set_warp_method(WarpMethod::Biharmonic);
    warper.set_reference_mesh(reference.getVTKMesh(), staticPoints);

    auto t0 = std::chrono::high_resolution_clock::now();
    warper.generate_warp();
    auto t1 = std::chrono::high_resolution_clock::now();
    double precompute_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();

    auto t2 = std::chrono::high_resolution_clock::now();
    for (int i = 0; i < num_warps; i++) {
      warper.build_mesh(staticPoints);
    }
    auto t3 = std::chrono::high_resolution_clock::now();
    double warp_ms = std::chrono::duration<double, std::milli>(t3 - t2).count();

    std::cout << "Biharmonic: precompute=" << precompute_ms << "ms"
              << "  warp=" << warp_ms / num_warps << "ms/shape"
              << " (" << num_warps << " warps)" << std::endl;
    std::cout << "==============================\n" << std::endl;
  }
}

TEST(MeshTests, laplacianWarpMethodSwitch) {
  // Verify that warp method can be set and queried
  MeshWarper warper;
  ASSERT_EQ(warper.get_warp_method(), WarpMethod::Biharmonic);  // default

  warper.set_warp_method(WarpMethod::Biharmonic);
  ASSERT_EQ(warper.get_warp_method(), WarpMethod::Biharmonic);

  warper.set_warp_method(WarpMethod::Laplacian);
  ASSERT_EQ(warper.get_warp_method(), WarpMethod::Laplacian);
}

TEST(MeshTests, findReferenceMeshTest) {
  std::vector<Mesh> meshes;
  meshes.push_back(Mesh(std::string(TEST_DATA_DIR) + "/m03_L_femur.ply"));
  meshes.push_back(Mesh(std::string(TEST_DATA_DIR) + "/m04_L_femur.ply"));
  meshes.push_back(Mesh(std::string(TEST_DATA_DIR) + "/m03.vtk"));
  int ref = MeshUtils::findReferenceMesh(meshes);
  ASSERT_EQ(ref, 2);
}

TEST(MeshTests, findReferenceMeshSubsetTest) {
  // more meshes than the default subset size, with outliers at the lowest indices
  const int num_meshes = 100;
  const int num_outliers = 10;
  std::vector<Mesh> meshes;
  for (int i = 0; i < num_meshes; i++) {
    auto sphere = vtkSmartPointer<vtkSphereSource>::New();
    sphere->SetRadius(i < num_outliers ? 100.0 + 10.0 * i : 10.0);
    sphere->SetThetaResolution(16);
    sphere->SetPhiResolution(16);
    sphere->Update();
    meshes.push_back(Mesh(sphere->GetOutput()));
  }

  // the reference must come from the compared subset, never an outlier
  int ref = MeshUtils::findReferenceMesh(meshes);
  ASSERT_GE(ref, num_outliers);

  ref = MeshUtils::findReferenceMesh(meshes, 20);
  ASSERT_GE(ref, num_outliers);
}

TEST(MeshTests, addMesh) {
  Mesh mesh1(std::string(TEST_DATA_DIR) + "/sphere_00.ply");
  Mesh mesh2(std::string(TEST_DATA_DIR) + "/sphere_00_translated.ply");
  mesh1 += mesh2;
  Mesh baseline(std::string(TEST_DATA_DIR) + "/sphere_add.ply");

  ASSERT_TRUE(mesh1 == baseline);
}

TEST(MeshTests, constructFromMatrixes) {
  Mesh ground_truth(std::string(TEST_DATA_DIR) + "/femur.vtk");
  ground_truth.computeNormals();
  Mesh construct(ground_truth.points(), ground_truth.faces());
  ASSERT_TRUE(construct == ground_truth);
}

/*
 * Disabled due to the fact that the output of the test is not deterministic across platforms (e.g. arm64), though the
output is correct TEST(MeshTests, sharedBoundaryExtractor) { Mesh left(std::string(TEST_DATA_DIR) +
"/shared_boundary/00_l.vtk"); Mesh right(std::string(TEST_DATA_DIR) + "/shared_boundary/00_r.vtk"); double tol = 0.001;
  std::array<Mesh, 3> output = MeshUtils::sharedBoundaryExtractor(left, right, tol);
  Mesh output_l = output[0];
  Mesh output_r = output[1];
  Mesh output_s = output[2];

  Mesh ground_truth_left(std::string(TEST_DATA_DIR) + "/shared_boundary/00_out_l.vtk");
  Mesh ground_truth_right(std::string(TEST_DATA_DIR) + "/shared_boundary/00_out_r.vtk");
  Mesh ground_truth_shared(std::string(TEST_DATA_DIR) + "/shared_boundary/00_out_s.vtk");

  ASSERT_TRUE(ground_truth_left == output_l);
  ASSERT_TRUE(ground_truth_right == output_r);
  ASSERT_TRUE(ground_truth_shared == output_s);
}
*/

TEST(MeshTests, boundaryLoopExtractor) {
  Mesh ground_truth(std::string(TEST_DATA_DIR) + "/shared_boundary/00_out_c.vtp");
  Mesh mesh(std::string(TEST_DATA_DIR) + "/shared_boundary/00_out_s.vtk");
  Mesh loop = MeshUtils::extract_boundary_loop(mesh);
  ASSERT_TRUE(loop == ground_truth);
}

// Returns a copy of the mesh with the faces around the given vertex removed, leaving a hole
static Mesh punch_hole(const Mesh& mesh, int center) {
  Eigen::MatrixXd V = mesh.points();
  Eigen::MatrixXi F = mesh.faces();
  Eigen::MatrixXi F2(F.rows(), 3);
  int count = 0;
  for (int f = 0; f < F.rows(); f++) {
    if (F(f, 0) != center && F(f, 1) != center && F(f, 2) != center) {
      F2.row(count++) = F.row(f);
    }
  }
  F2.conservativeResize(count, 3);
  return Mesh(V, F2);
}

static double max_edge_length(const Mesh& mesh) {
  Eigen::MatrixXd V = mesh.points();
  Eigen::MatrixXi F = mesh.faces();
  double max_length = 0.0;
  for (int f = 0; f < F.rows(); f++) {
    for (int i = 0; i < 3; i++) {
      max_length = std::max(max_length, (V.row(F(f, i)) - V.row(F(f, (i + 1) % 3))).norm());
    }
  }
  return max_length;
}

// A mesh that already has a boundary loop (e.g. a bone cropped at the shaft) must not have that loop dragged
// onto the shared boundary (issue #2610)
TEST(MeshTests, sharedBoundaryExtractorMultipleLoops) {
  Mesh left(std::string(TEST_DATA_DIR) + "/shared_boundary/00_l.vtk");
  Mesh right(std::string(TEST_DATA_DIR) + "/shared_boundary/00_r.vtk");
  double tol = 0.001;

  Eigen::MatrixXd V = left.points();
  Eigen::MatrixXi F = left.faces();
  Eigen::VectorXd sqrD;
  Eigen::VectorXi I;
  Eigen::MatrixXd C;
  igl::point_mesh_squared_distance(V, right.points(), right.faces(), sqrD, I, C);

  // The lowest indexed vertex anywhere near the shared surface. A hole whose rim has a lower indexed vertex
  // is returned by igl::boundary_loop ahead of the loop left by removing the shared surface.
  int first_near = V.rows();
  for (int i = 0; i < V.rows(); i++) {
    if (sqrD(i) <= tol) {
      first_near = i;
      break;
    }
  }

  // Find a face far from the shared surface with a vertex below first_near, and punch a hole next to it
  int center = -1;
  for (int f = 0; f < F.rows() && center < 0; f++) {
    for (int i = 0; i < 3; i++) {
      int rim = F(f, i);
      int candidate = F(f, (i + 1) % 3);
      if (rim < first_near && sqrD(rim) > 0.25 * sqrD.maxCoeff() && sqrD(candidate) > 0.25 * sqrD.maxCoeff()) {
        center = candidate;
        break;
      }
    }
  }
  ASSERT_GE(center, 0);

  Mesh left_open = punch_hole(left, center);
  std::array<Mesh, 3> output = MeshUtils::shared_boundary_extractor(left_open, right, tol);

  // snapping only moves vertices a short distance, so no edge should end up spanning the mesh
  ASSERT_LT(max_edge_length(output[0]), 3.0 * max_edge_length(left_open));
}

// With more than one boundary loop, the longest should be extracted rather than an arbitrary one
TEST(MeshTests, boundaryLoopExtractorMultipleLoops) {
  Mesh ground_truth(std::string(TEST_DATA_DIR) + "/shared_boundary/00_out_c.vtp");
  Mesh mesh(std::string(TEST_DATA_DIR) + "/shared_boundary/00_out_s.vtk");

  // punch a hole in the interior of the mesh
  Eigen::MatrixXd V;
  Eigen::MatrixXi F;
  std::vector<std::vector<int>> loops;
  for (int center = 0; center < mesh.numPoints(); center++) {
    Mesh holed = punch_hole(mesh, center);
    V = holed.points();
    F = holed.faces();
    loops.clear();
    igl::boundary_loop(F, loops);
    if (loops.size() == 2) {
      break;
    }
  }
  ASSERT_EQ(loops.size(), 2);

  // igl::boundary_loop returns the loop with the lowest indexed vertex first, so swap vertex 0 with a vertex on
  // the rim of the hole to make sure the hole is returned ahead of the outer loop
  const int rim = loops[0].size() < loops[1].size() ? loops[0][0] : loops[1][0];
  V.row(0).swap(V.row(rim));
  for (int f = 0; f < F.rows(); f++) {
    for (int i = 0; i < 3; i++) {
      if (F(f, i) == 0) {
        F(f, i) = rim;
      } else if (F(f, i) == rim) {
        F(f, i) = 0;
      }
    }
  }
  loops.clear();
  igl::boundary_loop(F, loops);
  ASSERT_EQ(loops.size(), 2);
  ASSERT_LT(loops[0].size(), loops[1].size());

  Mesh loop = MeshUtils::extract_boundary_loop(Mesh(V, F));
  ASSERT_TRUE(loop == ground_truth);
}

TEST(MeshTests, thicknessTest) {
  Mesh sphere(std::string(TEST_DATA_DIR) + "/thickness/sphere.vtk");
  Image ct(std::string(TEST_DATA_DIR) + "/thickness/ct.nrrd");
  Mesh thickness = sphere.computeThickness(ct);

  Mesh baseline(std::string(TEST_DATA_DIR) + "/thickness/thickness.vtk");
  ASSERT_TRUE(thickness == baseline);
}

TEST(MeshTests, interpolateFieldAtPoint) {
  Eigen::MatrixXd points;
  Eigen::MatrixXi faces;

  points.resize(3, 3);
  points.block<1, 3>(0, 0) = Eigen::Vector3d(-10, 0, 50);
  points.block<1, 3>(1, 0) = Eigen::Vector3d(0, 10, 50);
  points.block<1, 3>(2, 0) = Eigen::Vector3d(10, 0, 50);

  faces.resize(1, 3);
  faces(0) = 0;
  faces(1) = 1;
  faces(2) = 2;

  Mesh mesh(points, faces);

  auto values = vtkDoubleArray::New();
  values->SetNumberOfValues(3);
  values->SetValue(0, -100);
  values->SetValue(1, 0);
  values->SetValue(2, 100);

  const std::string fieldName = "Test";
  mesh.setField(fieldName, values, Mesh::Point);

  ASSERT_DOUBLE_EQ(mesh.interpolateFieldAtPoint(fieldName, Point3({-10, 0, 50})), -100);
  ASSERT_DOUBLE_EQ(mesh.interpolateFieldAtPoint(fieldName, Point3({0, 10, 50})), 0);
  ASSERT_DOUBLE_EQ(mesh.interpolateFieldAtPoint(fieldName, Point3({10, 0, 50})), 100);
  ASSERT_DOUBLE_EQ(mesh.interpolateFieldAtPoint(fieldName, Point3({0, 0, 50})), 0);
}

TEST(MeshTests, extractLargestComponentTest) {
  // Test extractLargestComponent on two_spheres.vtk which has two disconnected spheres
  // Created with VTK: large sphere (82 points) + small sphere (12 points) = 94 points total
  Mesh multi_component(std::string(TEST_DATA_DIR) + "/two_spheres.vtk");

  // Verify initial state: should have both spheres
  ASSERT_EQ(multi_component.numPoints(), 94);
  ASSERT_EQ(multi_component.numFaces(), 180);

  // Extract the largest component (should keep the larger sphere with 82 points)
  multi_component.extractLargestComponent();

  // Compare with baseline
  Mesh baseline(std::string(TEST_DATA_DIR) + "/two_spheres_largest.vtk");
  ASSERT_TRUE(multi_component == baseline);
}

TEST(MeshTests, extractLargestEdgeConnectedComponentTest) {
  // Two triangles meeting at a single shared vertex.  They are one component to anything that
  // walks the mesh by its points, but two to anything that walks it by its edges, which is what
  // igl::biharmonic_coordinates does.
  auto points = vtkSmartPointer<vtkPoints>::New();
  points->InsertNextPoint(0, 0, 0);  // 0: the shared corner
  points->InsertNextPoint(1, 0, 0);  // 1
  points->InsertNextPoint(0, 1, 0);  // 2  -- big triangle: 0,1,2
  points->InsertNextPoint(-1, 0, 0);
  points->InsertNextPoint(0, -1, 0);  // scrap triangle: 0,3,4

  auto polys = vtkSmartPointer<vtkCellArray>::New();
  vtkIdType big[3] = {0, 1, 2};
  vtkIdType scrap[3] = {0, 3, 4};
  polys->InsertNextCell(3, big);
  polys->InsertNextCell(3, scrap);

  auto mesh = vtkSmartPointer<vtkPolyData>::New();
  mesh->SetPoints(points);
  mesh->SetPolys(polys);

  auto result = MeshUtils::extract_largest_edge_connected_component(mesh);

  // the scrap goes, and so do the two points only it referenced
  ASSERT_EQ(result->GetNumberOfCells(), 1);
  ASSERT_EQ(result->GetNumberOfPoints(), 3);
}

TEST(MeshTests, extractLargestEdgeConnectedComponentSingleComponentTest) {
  // Two triangles sharing a whole edge are a single component and must come back untouched
  auto points = vtkSmartPointer<vtkPoints>::New();
  points->InsertNextPoint(0, 0, 0);
  points->InsertNextPoint(1, 0, 0);
  points->InsertNextPoint(0, 1, 0);
  points->InsertNextPoint(1, 1, 0);

  auto polys = vtkSmartPointer<vtkCellArray>::New();
  vtkIdType lower[3] = {0, 1, 2};
  vtkIdType upper[3] = {1, 3, 2};  // shares edge 1-2
  polys->InsertNextCell(3, lower);
  polys->InsertNextCell(3, upper);

  auto mesh = vtkSmartPointer<vtkPolyData>::New();
  mesh->SetPoints(points);
  mesh->SetPolys(polys);

  auto result = MeshUtils::extract_largest_edge_connected_component(mesh);

  ASSERT_EQ(result->GetNumberOfPoints(), 4);
  ASSERT_EQ(result->GetNumberOfCells(), 2);
}

TEST(MeshTests, extractLargestComponentSingleComponentTest) {
  // Test that extracting from a mesh with only one component preserves count
  Mesh femur(std::string(TEST_DATA_DIR) + "/femur.vtk");

  int original_points = femur.numPoints();
  int original_faces = femur.numFaces();

  // Extract largest component from a mesh that's already a single component
  femur.extractLargestComponent();

  // Should have the same number of points and faces
  // (even though VTK may reorder vertices internally)
  ASSERT_EQ(femur.numPoints(), original_points);
  ASSERT_EQ(femur.numFaces(), original_faces);
}

TEST(MeshTests, nonAsciiPathTest) {
  // Mesh's existence check has to agree with the reader underneath it about which paths are
  // readable.  On Windows boost::filesystem did not, and meshes that VTK opened without trouble
  // were rejected as missing before the reader ever saw them. (#2648)
  auto dir = TestUtils::Instance().get_output_dir("non_ascii_path_test");
  std::string unicode_dir = dir + "/Ünïcode Dätä";
  ASSERT_TRUE(vtksys::SystemTools::MakeDirectory(unicode_dir));

  std::string path = unicode_dir + "/mesh.vtk";
  Mesh(std::string(TEST_DATA_DIR) + "/femur.vtk").write(path);

  ASSERT_TRUE(ShapeWorksUtils::file_exists(path));
  ASSERT_NO_THROW(Mesh mesh(path));
}

TEST(MeshTests, longPathTest) {
  // Paths beyond MAX_PATH need the \\?\ prefix on Windows.  The STL reader applies it; the
  // existence check in front of it did not. (#2648)  This uses .stl deliberately: VTK's legacy .vtk
  // reader stats the file without the prefix first, so it can't open such a path on Windows at all.
  auto dir = TestUtils::Instance().get_output_dir("long_path_test");

  std::string deep = dir;
  while (deep.size() < 300) {
    deep += "/a_directory_with_a_deliberately_long_name";
  }
  ASSERT_TRUE(vtksys::SystemTools::MakeDirectory(deep));

  std::string path = deep + "/mesh.stl";
  ASSERT_GT(path.size(), 260u);
  Mesh(std::string(TEST_DATA_DIR) + "/femur.vtk").write(path);

  ASSERT_TRUE(ShapeWorksUtils::file_exists(path));
  ASSERT_NO_THROW(Mesh mesh(path));
}
