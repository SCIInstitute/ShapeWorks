//#include <cstdio>

#include "Testing.h"

#include <Groom/Groom.h>
#include <Groom/GroomParameters.h>
#include <MemoryMonitor.h>
#include <Mesh/MeshUtils.h>
#include <Project/Project.h>
#include <StringUtils.h>
#include <vtkCellArray.h>
#include <vtkClipClosedSurface.h>
#include <vtkDoubleArray.h>
#include <vtkFeatureEdges.h>
#include <vtkPlane.h>
#include <vtkPlaneCollection.h>
#include <vtkTriangleFilter.h>

#include <boost/filesystem.hpp>
#include <fstream>

using namespace shapeworks;

//---------------------------------------------------------------------------
TEST(GroomTests, basic_test)
{
  std::string test_location = std::string(TEST_DATA_DIR) + std::string("/optimize/sphere");
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-result"
  chdir(test_location.c_str());
#pragma GCC diagnostic pop

  // make sure we clean out at least one necessary file to make sure we re-run
  std::remove("../shared/sphere/sphere10_DT.nrrd");

  ProjectHandle project = std::make_shared<Project>();
  project->load("groom.xlsx");
  Groom app(project);
  bool success = app.run();
  ASSERT_TRUE(success);

  Image image("groomed/sphere10_DT.nrrd");
  Image ground_truth("../shared/spheres/sphere10_DT_baseline.nrrd");

  ASSERT_TRUE(image == ground_truth);

}

//---------------------------------------------------------------------------
TEST(GroomTests, mesh_scalars_survive_grooming_test) {
  TestUtils::Instance().prep_temp(std::string(TEST_DATA_DIR) + "/optimize/mesh_use_normals", "groom_mesh_scalars");

  // meshes carrying a scalar field, which grooming has to hand to the optimizer intact
  ProjectHandle project = std::make_shared<Project>();
  ASSERT_TRUE(project->load("optimize.swproj"));

  for (auto& subject : project->get_subjects()) {
    std::vector<std::string> filenames;
    for (const auto& filename : subject->get_original_filenames()) {
      Mesh mesh = MeshUtils::threadSafeReadMesh(filename);

      auto height = vtkSmartPointer<vtkDoubleArray>::New();
      height->SetName("height");
      height->SetNumberOfValues(mesh.numPoints());
      for (int i = 0; i < mesh.numPoints(); i++) {
        height->SetValue(i, mesh.getPoint(i)[2]);
      }
      mesh.setField("height", height, Mesh::Point);

      // .ply cannot carry fields, so keep the copy with the field in a format that can
      auto name = StringUtils::getBaseFilenameWithoutExtension(filename) + "_scalars.vtk";
      mesh.write(name);
      filenames.push_back(name);
    }
    subject->set_original_filenames(filenames);
    subject->set_groomed_filenames({});
  }
  project->update_subjects();

  // the steps that rebuild the surface: repair runs regardless, then these
  GroomParameters params(project);
  params.set_fill_mesh_holes_tool(true);
  params.set_remesh(true);
  params.set_remesh_percent_mode(true);
  params.set_remesh_percent(50);
  params.set_mesh_smooth(true);
  params.save_to_project();

  Groom app(project);
  ASSERT_TRUE(app.run());

  for (auto& subject : project->get_subjects()) {
    for (const auto& filename : subject->get_groomed_filenames()) {
      Mesh groomed = MeshUtils::threadSafeReadMesh(filename);
      auto names = groomed.getFieldNames();
      ASSERT_NE(std::find(names.begin(), names.end(), "height"), names.end());
      ASSERT_NO_THROW(groomed.getFieldValue("height", groomed.numPoints() - 1));
    }
  }
}

//---------------------------------------------------------------------------
namespace {
struct TestSubject {
  std::string name;
  std::string file;  // relative to the project directory
  bool excluded = false;
};

// Write a single-domain mesh project into a fresh test output directory and load it, the same way a
// user's .swproj is read. Grooming writes its output under that directory.
ProjectHandle make_mesh_project(const std::string& test_name, const std::vector<TestSubject>& subjects,
                                const std::map<std::string, std::string>& groom_params) {
  auto dir = TestUtils::Instance().get_output_dir(test_name);
  boost::filesystem::create_directories(dir);
  boost::filesystem::current_path(dir);
  std::ofstream out("project.swproj");
  out << "{\n  \"data\": [\n";
  for (size_t i = 0; i < subjects.size(); i++) {
    out << "    {\"name\": \"" << subjects[i].name << "\", \"shape_1\": \"" << subjects[i].file
        << "\", \"excluded\": \"" << (subjects[i].excluded ? "true" : "false") << "\"}"
        << (i + 1 < subjects.size() ? "," : "") << "\n";
  }
  out << "  ],\n  \"groom\": {\"1\": {";
  bool first = true;
  for (const auto& [key, value] : groom_params) {
    out << (first ? "" : ", ") << "\"" << key << "\": \"" << value << "\"";
    first = false;
  }
  out << "}}\n}\n";
  out.close();
  ProjectHandle project = std::make_shared<Project>();
  EXPECT_TRUE(project->load("project.swproj"));
  return project;
}

std::map<std::string, std::string> remesh_params(const std::string& percent) {
  // no alignment, so each subject is groomed independently; remesh in percent mode
  return {{"alignment_enabled", "0"}, {"center", "0"},          {"icp", "0"},
          {"remesh", "1"},            {"remesh_percent_mode", "1"}, {"remesh_percent", percent},
          {"mesh_smooth", "0"},       {"fill_mesh_holes", "0"}};
}

void copy_test_file(const std::string& name, const std::string& target) {
  boost::filesystem::copy_file(std::string(TEST_DATA_DIR) + "/" + name, target,
                               boost::filesystem::copy_options::overwrite_existing);
}

int count_edges(Mesh& mesh, bool boundary) {
  auto features = vtkSmartPointer<vtkFeatureEdges>::New();
  features->SetInputData(mesh.getVTKMesh());
  features->SetBoundaryEdges(boundary);
  features->SetNonManifoldEdges(!boundary);
  features->FeatureEdgesOff();
  features->ManifoldEdgesOff();
  features->Update();
  return features->GetOutput()->GetNumberOfCells();
}

// ellipsoid_01.vtk clipped by a capped plane just above one of its vertices: the cap is a fan of large
// triangles and the cut leaves thin slivers along the rim, as a cropped bone mesh does
vtkSmartPointer<vtkPolyData> clipped_ellipsoid(double offset) {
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

Mesh groomed_mesh(ProjectHandle project, int subject) {
  auto filenames = project->get_subjects()[subject]->get_groomed_filenames();
  EXPECT_EQ(filenames.size(), 1);
  return MeshUtils::threadSafeReadMesh(filenames[0]);
}
}  // namespace

//---------------------------------------------------------------------------
TEST(GroomTests, open_mesh_remesh_test) {
  // An open mesh must still be remeshed without ForceManifold, which piles vertices along the open
  // boundary (#2672). femur.vtk is open.
  auto project = make_mesh_project("groom_open_mesh_remesh", {{"femur", "femur.vtk"}}, remesh_params("40"));
  copy_test_file("femur.vtk", "femur.vtk");
  Mesh input("femur.vtk");
  auto num_points = input.numPoints();

  Groom app(project);
  ASSERT_TRUE(app.run());

  Mesh groomed = groomed_mesh(project, 0);
  ASSERT_NEAR(groomed.numPoints(), num_points * 0.40, num_points * 0.02);
  ASSERT_GT(count_edges(groomed, true), 0);   // still open
  ASSERT_EQ(count_edges(groomed, false), 0);  // no non-manifold edges
}

//---------------------------------------------------------------------------
TEST(GroomTests, open_mesh_fill_holes_remesh_test) {
  // An open mesh closed by fill holes is remeshed as a closed surface (with ForceManifold), even
  // though it was open when grooming started.
  auto params = remesh_params("40");
  params["fill_mesh_holes"] = "1";
  auto project = make_mesh_project("groom_open_mesh_fill_holes", {{"femur", "femur.vtk"}}, params);
  copy_test_file("femur.vtk", "femur.vtk");

  Groom app(project);
  ASSERT_TRUE(app.run());

  Mesh groomed = groomed_mesh(project, 0);
  ASSERT_EQ(count_edges(groomed, true), 0);
  ASSERT_EQ(count_edges(groomed, false), 0);
}

//---------------------------------------------------------------------------
TEST(GroomTests, closed_mesh_small_triangle_remesh_test) {
  // ellipsoid_0.ply is closed but contains a tiny, well-shaped triangle that the old zero-area test
  // (relative to the largest triangle) removed, opening the mesh before remeshing (#2690).
  auto project =
      make_mesh_project("groom_closed_small_triangle", {{"ellipsoid", "ellipsoid_0.ply"}}, remesh_params("50"));
  copy_test_file("ellipsoid_0.ply", "ellipsoid_0.ply");

  Groom app(project);
  ASSERT_TRUE(app.run());

  Mesh groomed = groomed_mesh(project, 0);
  ASSERT_EQ(count_edges(groomed, true), 0);
  ASSERT_EQ(count_edges(groomed, false), 0);
}

//---------------------------------------------------------------------------
TEST(GroomTests, closed_mesh_degenerate_rim_test) {
  // A closed mesh with truly degenerate rim slivers stays closed through repair (#2743), which used to
  // open it by deleting them, and is remeshed as a closed surface (#2690).
  auto clipped = clipped_ellipsoid(1e-6);
  ASSERT_TRUE(MeshUtils::is_closed(clipped));
  ASSERT_TRUE(MeshUtils::has_zero_area_triangles(clipped));
  ASSERT_TRUE(MeshUtils::is_closed(MeshUtils::repair_mesh(clipped)));

  auto project = make_mesh_project("groom_closed_degenerate_rim", {{"clipped", "clipped.vtk"}}, remesh_params("80"));
  Mesh(clipped).write("clipped.vtk");

  Groom app(project);
  ASSERT_TRUE(app.run());

  Mesh groomed = groomed_mesh(project, 0);
  ASSERT_EQ(count_edges(groomed, true), 0);
  ASSERT_EQ(count_edges(groomed, false), 0);
}

//---------------------------------------------------------------------------
TEST(GroomTests, failed_subject_test) {
  // Failing subjects are all reported once grooming finishes, and do not take the others down with
  // them (an exception escaping the parallel loop cancelled the work for every other subject, #2690).
  std::vector<TestSubject> subjects = {{"a", "a.vtk"}, {"b", "b.vtk"}, {"missing_1", "missing_1.vtk"},
                                       {"c", "c.vtk"}, {"missing_2", "missing_2.vtk"}};
  auto project = make_mesh_project("groom_failed_subject", subjects, remesh_params("50"));
  for (auto name : {"a.vtk", "b.vtk", "c.vtk"}) {
    copy_test_file("ellipsoid_01.vtk", name);
  }

  Groom app(project);
  try {
    app.run();
    FAIL() << "expected grooming to fail for the missing subjects";
  } catch (const std::runtime_error& e) {
    std::string message = e.what();
    ASSERT_NE(message.find("2 of 5 subjects"), std::string::npos) << message;
    ASSERT_NE(message.find("missing_1: "), std::string::npos) << message;
    ASSERT_NE(message.find("missing_2: "), std::string::npos) << message;
  }

  for (int i : {0, 1, 3}) {
    auto filenames = project->get_subjects()[i]->get_groomed_filenames();
    ASSERT_EQ(filenames.size(), 1);
    ASSERT_TRUE(boost::filesystem::exists(filenames[0]));
  }
}

//---------------------------------------------------------------------------
TEST(GroomTests, point_cloud_test) {
  // A .vtk file with only vertex cells is reported as an error, with or without remeshing. It used to
  // crash when remeshed and be passed through as a groomed mesh otherwise.
  for (const std::string remesh : {"1", "0"}) {
    auto params = remesh_params("75");
    params["remesh"] = remesh;
    auto project = make_mesh_project("groom_point_cloud", {{"points", "points.vtk"}}, params);

    Mesh ellipsoid(std::string(TEST_DATA_DIR) + "/ellipsoid_01.vtk");
    auto verts = vtkSmartPointer<vtkCellArray>::New();
    for (vtkIdType i = 0; i < ellipsoid.numPoints(); i++) {
      verts->InsertNextCell(1, &i);
    }
    auto points = vtkSmartPointer<vtkPolyData>::New();
    points->SetPoints(ellipsoid.getVTKMesh()->GetPoints());
    points->SetVerts(verts);
    Mesh(points).write("points.vtk");

    Groom app(project);
    try {
      app.run();
      FAIL() << "expected grooming to fail for a point cloud";
    } catch (const std::runtime_error& e) {
      std::string message = e.what();
      ASSERT_NE(message.find("not a surface mesh"), std::string::npos) << message;
    }

    ASSERT_THROW(Mesh(points).remesh(1000), std::runtime_error);
  }
}

//---------------------------------------------------------------------------
TEST(GroomTests, excluded_subject_test) {
  // Only the excluded subject is skipped; the others in the same range are still groomed.
  std::vector<TestSubject> subjects;
  for (int i = 0; i < 8; i++) {
    std::string name = "s" + std::to_string(i);
    subjects.push_back({name, name + ".vtk", i == 2 || i == 5});
  }
  auto project = make_mesh_project("groom_excluded_subject", subjects, remesh_params("50"));
  for (const auto& subject : subjects) {
    copy_test_file("ellipsoid_01.vtk", subject.file);
  }

  Groom app(project);
  ASSERT_TRUE(app.run());

  for (int i = 0; i < 8; i++) {
    auto filenames = project->get_subjects()[i]->get_groomed_filenames();
    if (i == 2 || i == 5) {
      ASSERT_TRUE(filenames.empty()) << "subject " << i;
    } else {
      ASSERT_EQ(filenames.size(), 1) << "subject " << i;
      ASSERT_TRUE(boost::filesystem::exists(filenames[0])) << "subject " << i;
    }
  }
}

//---------------------------------------------------------------------------
TEST(GroomTests, memory_limit_test) {
  // Over the memory limit, grooming holds off starting subjects while others are running, but still grooms
  // every subject (#2736).
  std::vector<TestSubject> subjects;
  for (int i = 0; i < 8; i++) {
    std::string name = "s" + std::to_string(i);
    subjects.push_back({name, name + ".vtk"});
  }
  auto project = make_mesh_project("groom_memory_limit", subjects, remesh_params("50"));
  for (const auto& subject : subjects) {
    copy_test_file("ellipsoid_01.vtk", subject.file);
  }

  int original = MemoryMonitor::get_memory_limit_percent();
  MemoryMonitor::set_memory_limit_percent(1);
  std::vector<char> block(MemoryMonitor::get_memory_limit() + 64ull * 1024 * 1024, 1);  // stay over the limit
  ASSERT_TRUE(MemoryMonitor::is_over_limit());

  Groom app(project);
  bool success = app.run();
  MemoryMonitor::set_memory_limit_percent(original);
  ASSERT_TRUE(success);

  for (int i = 0; i < 8; i++) {
    auto filenames = project->get_subjects()[i]->get_groomed_filenames();
    ASSERT_EQ(filenames.size(), 1) << "subject " << i;
    ASSERT_TRUE(boost::filesystem::exists(filenames[0])) << "subject " << i;
  }
}

//---------------------------------------------------------------------------
TEST(GroomTests, parameters_defaults_and_round_trip_test) {
  auto project = std::make_shared<Project>();
  GroomParameters params(project);

  // defaults on an empty project
  EXPECT_TRUE(params.get_crop());
  EXPECT_FALSE(params.get_reflect());
  EXPECT_EQ(params.get_reflect_axis(), "X");
  EXPECT_TRUE(params.get_resample());
  EXPECT_TRUE(params.get_isotropic());
  EXPECT_EQ(params.get_spacing(), std::vector<double>({0, 0, 0}));
  EXPECT_TRUE(params.get_fill_holes_tool());
  EXPECT_FALSE(params.get_fill_mesh_holes_tool());
  EXPECT_TRUE(params.get_isolate_tool());
  EXPECT_TRUE(params.get_auto_pad_tool());
  EXPECT_EQ(params.get_padding_amount(), 10);
  EXPECT_TRUE(params.get_antialias_tool());
  EXPECT_EQ(params.get_antialias_iterations(), 10);
  EXPECT_TRUE(params.get_blur_tool());
  EXPECT_DOUBLE_EQ(params.get_blur_amount(), 2.0);
  EXPECT_TRUE(params.get_fast_marching());
  EXPECT_EQ(params.get_groom_output_prefix(), "groomed");
  EXPECT_FALSE(params.get_mesh_smooth());
  EXPECT_EQ(params.get_mesh_smoothing_method(), GroomParameters::GROOM_SMOOTH_VTK_LAPLACIAN_C);
  EXPECT_TRUE(params.get_alignment_enabled());
  EXPECT_EQ(params.get_alignment_method(), GroomParameters::GROOM_ALIGNMENT_CENTER_C);
  EXPECT_TRUE(params.get_use_center());
  EXPECT_FALSE(params.get_use_icp());
  EXPECT_FALSE(params.get_use_landmarks());
  EXPECT_TRUE(params.get_remesh());
  EXPECT_TRUE(params.get_remesh_percent_mode());
  EXPECT_DOUBLE_EQ(params.get_remesh_percent(), 75);
  EXPECT_EQ(params.get_remesh_num_vertices(), 3000);
  EXPECT_TRUE(params.get_groom_all_domains_the_same());
  EXPECT_FALSE(params.get_skip_grooming());
  EXPECT_FALSE(params.get_shared_boundaries_enabled());
  EXPECT_TRUE(params.get_shared_boundaries().empty());

  // set non-default values, save, and read back through a fresh instance
  params.set_crop(false);
  params.set_reflect(true);
  params.set_reflect_column("side");
  params.set_reflect_choice("left");
  params.set_reflect_axis("Y");
  params.set_resample(false);
  params.set_isotropic(false);
  params.set_iso_spacing(0.5);
  params.set_spacing({1.0, 2.0, 3.0});
  params.set_convert_to_mesh(true);
  params.set_fill_holes_tool(false);
  params.set_fill_mesh_holes_tool(true);
  params.set_isolate_tool(false);
  params.set_auto_pad_tool(false);
  params.set_padding_amount(4);
  params.set_antialias_tool(false);
  params.set_antialias_iterations(7);
  params.set_blur_tool(false);
  params.set_blur_amount(1.5);
  params.set_fast_marching(false);
  params.set_groom_output_prefix("out");
  params.set_mesh_smooth(true);
  params.set_mesh_smoothing_method(GroomParameters::GROOM_SMOOTH_VTK_WINDOWED_SINC_C);
  params.set_mesh_vtk_laplacian_iterations(3);
  params.set_mesh_vtk_laplacian_relaxation(0.25);
  params.set_mesh_vtk_windowed_sinc_iterations(6);
  params.set_mesh_vtk_windowed_sinc_passband(0.2);
  params.set_alignment_method(GroomParameters::GROOM_ALIGNMENT_ICP_C);
  params.set_alignment_reference(2);
  params.set_alignment_reference_chosen(3);
  params.set_alignment_subset_size(5);
  params.set_remesh(false);
  params.set_remesh_percent_mode(false);
  params.set_remesh_percent(40);
  params.set_remesh_num_vertices(1234);
  params.set_remesh_gradation(0.5);
  params.set_groom_all_domains_the_same(false);
  params.set_skip_grooming(true);
  params.save_to_project();

  GroomParameters loaded(project);
  EXPECT_FALSE(loaded.get_crop());
  EXPECT_TRUE(loaded.get_reflect());
  EXPECT_EQ(loaded.get_reflect_column(), "side");
  EXPECT_EQ(loaded.get_reflect_choice(), "left");
  EXPECT_EQ(loaded.get_reflect_axis(), "Y");
  EXPECT_FALSE(loaded.get_resample());
  EXPECT_FALSE(loaded.get_isotropic());
  EXPECT_DOUBLE_EQ(loaded.get_iso_spacing(), 0.5);
  EXPECT_EQ(loaded.get_spacing(), std::vector<double>({1.0, 2.0, 3.0}));
  EXPECT_TRUE(loaded.get_convert_to_mesh());
  EXPECT_FALSE(loaded.get_fill_holes_tool());
  EXPECT_TRUE(loaded.get_fill_mesh_holes_tool());
  EXPECT_FALSE(loaded.get_isolate_tool());
  EXPECT_FALSE(loaded.get_auto_pad_tool());
  EXPECT_EQ(loaded.get_padding_amount(), 4);
  EXPECT_FALSE(loaded.get_antialias_tool());
  EXPECT_EQ(loaded.get_antialias_iterations(), 7);
  EXPECT_FALSE(loaded.get_blur_tool());
  EXPECT_DOUBLE_EQ(loaded.get_blur_amount(), 1.5);
  EXPECT_FALSE(loaded.get_fast_marching());
  EXPECT_EQ(loaded.get_groom_output_prefix(), "out");
  EXPECT_TRUE(loaded.get_mesh_smooth());
  EXPECT_EQ(loaded.get_mesh_smoothing_method(), GroomParameters::GROOM_SMOOTH_VTK_WINDOWED_SINC_C);
  EXPECT_EQ(loaded.get_mesh_vtk_laplacian_iterations(), 3);
  EXPECT_DOUBLE_EQ(loaded.get_mesh_vtk_laplacian_relaxation(), 0.25);
  EXPECT_EQ(loaded.get_mesh_vtk_windowed_sinc_iterations(), 6);
  EXPECT_DOUBLE_EQ(loaded.get_mesh_vtk_windowed_sinc_passband(), 0.2);
  EXPECT_TRUE(loaded.get_use_icp());
  EXPECT_FALSE(loaded.get_use_center());
  EXPECT_EQ(loaded.get_alignment_reference(), 2);
  EXPECT_EQ(loaded.get_alignment_reference_chosen(), 3);
  EXPECT_EQ(loaded.get_alignment_subset_size(), 5);
  EXPECT_FALSE(loaded.get_remesh());
  EXPECT_FALSE(loaded.get_remesh_percent_mode());
  EXPECT_DOUBLE_EQ(loaded.get_remesh_percent(), 40);
  EXPECT_EQ(loaded.get_remesh_num_vertices(), 1234);
  EXPECT_DOUBLE_EQ(loaded.get_remesh_gradation(), 0.5);
  EXPECT_FALSE(loaded.get_groom_all_domains_the_same());
  EXPECT_TRUE(loaded.get_skip_grooming());

  // alignment can be turned off independently of the method
  loaded.set_alignment_method(GroomParameters::GROOM_ALIGNMENT_LANDMARK_C);
  EXPECT_TRUE(loaded.get_use_landmarks());
  loaded.set_alignment_enabled(false);
  EXPECT_FALSE(loaded.get_use_landmarks());

  // a malformed spacing falls back to the default
  loaded.set_spacing({1.0, 2.0});
  EXPECT_EQ(loaded.get_spacing(), std::vector<double>({0, 0, 0}));

  loaded.restore_defaults();
  EXPECT_TRUE(loaded.get_crop());
  EXPECT_EQ(loaded.get_groom_output_prefix(), "groomed");
}

//---------------------------------------------------------------------------
TEST(GroomTests, parameters_unknown_keys_removed_test) {
  auto project = std::make_shared<Project>();
  Parameters raw;
  raw.set("crop", false);
  raw.set("not_a_groom_parameter", 42);
  raw.set("mesh_largest_component", true);  // deprecated, silently dropped
  project->set_parameters(Parameters::GROOM_PARAMS, raw);

  GroomParameters params(project);
  auto map = params.get_parameters().get_map();
  EXPECT_EQ(map.count("not_a_groom_parameter"), 0);
  EXPECT_EQ(map.count("mesh_largest_component"), 0);
  EXPECT_FALSE(params.get_crop());
}

//---------------------------------------------------------------------------
TEST(GroomTests, shared_boundaries_parameters_test) {
  using SharedBoundary = GroomParameters::SharedBoundary;

  // string round trip
  SharedBoundary boundary{"femur", "pelvis", 0.25};
  auto parsed = SharedBoundary::from_string(boundary.to_string());
  EXPECT_EQ(parsed.first_domain, "femur");
  EXPECT_EQ(parsed.second_domain, "pelvis");
  EXPECT_DOUBLE_EQ(parsed.tolerance, 0.25);
  EXPECT_THROW(SharedBoundary::from_string("femur|pelvis"), std::runtime_error);

  auto project = std::make_shared<Project>();
  GroomParameters params(project, "femur");
  EXPECT_FALSE(params.is_shared_boundary_domain());

  params.set_shared_boundaries_enabled(true);
  params.add_shared_boundary("femur", "pelvis", 0.1);
  params.add_shared_boundary("pelvis", "sacrum", 0.2);
  params.add_shared_boundary("tibia", "fibula", 0.3);

  // adding boundaries must not turn the feature off
  EXPECT_TRUE(params.get_shared_boundaries_enabled());

  auto boundaries = params.get_shared_boundaries();
  ASSERT_EQ(boundaries.size(), 3);
  EXPECT_EQ(boundaries[1].first_domain, "pelvis");
  EXPECT_EQ(boundaries[1].second_domain, "sacrum");
  EXPECT_DOUBLE_EQ(boundaries[1].tolerance, 0.2);

  EXPECT_TRUE(params.is_shared_boundary_domain());
  params.set_domain_name("sacrum");
  EXPECT_TRUE(params.is_shared_boundary_domain());
  params.set_domain_name("patella");
  EXPECT_FALSE(params.is_shared_boundary_domain());
  params.set_domain_name("pelvis");

  // removal by index; out-of-range is a no-op
  params.remove_shared_boundary(1);
  params.remove_shared_boundary(10);
  boundaries = params.get_shared_boundaries();
  ASSERT_EQ(boundaries.size(), 2);
  EXPECT_EQ(boundaries[0].first_domain, "femur");
  EXPECT_EQ(boundaries[1].first_domain, "tibia");

  // disabling hides membership but keeps the list
  params.set_shared_boundaries_enabled(false);
  EXPECT_FALSE(params.is_shared_boundary_domain());
  EXPECT_EQ(params.get_shared_boundaries().size(), 2);

  params.clear_shared_boundaries();
  EXPECT_TRUE(params.get_shared_boundaries().empty());
}

//---------------------------------------------------------------------------
TEST(GroomTests, shared_boundaries_legacy_migration_test) {
  auto project = std::make_shared<Project>();
  Parameters raw;
  raw.set("shared_boundary", true);
  raw.set("shared_boundary_first_domain", "femur");
  raw.set("shared_boundary_second_domain", "pelvis");
  raw.set("shared_boundary_tolerance", 0.5);
  project->set_parameters(Parameters::GROOM_PARAMS, raw);

  GroomParameters params(project);
  auto boundaries = params.get_shared_boundaries();
  ASSERT_EQ(boundaries.size(), 1);
  EXPECT_EQ(boundaries[0].first_domain, "femur");
  EXPECT_EQ(boundaries[0].second_domain, "pelvis");
  EXPECT_DOUBLE_EQ(boundaries[0].tolerance, 0.5);

  // migrated to the new format, old single-boundary keys removed, still enabled
  auto map = params.get_parameters().get_map();
  EXPECT_EQ(map.count("shared_boundaries"), 1);
  EXPECT_EQ(map.count("shared_boundary_first_domain"), 0);
  EXPECT_TRUE(params.get_shared_boundaries_enabled());

  // a corrupt entry is skipped rather than failing the whole list
  Parameters corrupt;
  corrupt.set("shared_boundaries", "a|b|0.1;garbage;c|d|0.2");
  project->set_parameters(Parameters::GROOM_PARAMS, corrupt);
  GroomParameters corrupt_params(project);
  boundaries = corrupt_params.get_shared_boundaries();
  ASSERT_EQ(boundaries.size(), 2);
  EXPECT_EQ(boundaries[1].first_domain, "c");
}
