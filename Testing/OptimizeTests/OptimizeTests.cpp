#include <Eigen/Eigen>
#include <Mesh/MeshUtils.h>
#include <Optimize/OptimizeParameters.h>
#include <Project/Project.h>
#include <itkApproximateSignedDistanceMapImageFilter.h>
#include <itkImageFileReader.h>
#include <itkImageFileWriter.h>

#include <vtkFloatArray.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "../Testing.h"
#include "Libs/Optimize/Constraints/PlaneConstraint.h"
#include "Libs/Optimize/Domain/Surface.h"
#include "Libs/Optimize/Function/DisentangledCorrespondenceFunction.h"
#include "Libs/Optimize/Function/EarlyStop/EarlyStopping.h"
#include "Libs/Optimize/Function/EarlyStop/MorphologicalDeviationScore.h"
#include "Optimize.h"
#include "OptimizeParameterFile.h"
#include "ParticleShapeStatistics.h"
#include "StringUtils.h"

using namespace shapeworks;

//---------------------------------------------------------------------------
static void prep_temp(std::string data, std::string name) {
  TestUtils::Instance().prep_temp(std::string(TEST_DATA_DIR) + "/optimize/shared", "shared");
  TestUtils::Instance().prep_temp(std::string(TEST_DATA_DIR) + data, name);
}

//---------------------------------------------------------------------------
static bool check_constraint_violations(Optimize& app, double slack) {
  // Check that points don't violate the constraints
  size_t domains_per_shape = app.GetSampler()->GetParticleSystem()->GetDomainsPerShape();
  size_t num_doms = app.GetSampler()->GetParticleSystem()->GetNumberOfDomains();

  std::vector<std::vector<itk::FixedArray<double, 3>>> lists;

  for (size_t domain = 0; domain < num_doms; domain++) {
    std::vector<itk::FixedArray<double, 3>> list;
    for (auto k = 0; k < app.GetSampler()->GetParticleSystem()->GetPositions(domain)->GetSize(); k++) {
      list.push_back(app.GetSampler()->GetParticleSystem()->GetPositions(domain)->Get(k));
    }
    lists.push_back(list);
  }

  bool good = true;
  std::vector<std::string> types;
  types.push_back("plane");
  types.push_back("free form");
  for (size_t domain = 0; domain < num_doms; domain++) {
    for (size_t i = 0; i < lists[domain].size(); i++) {
      itk::FixedArray<double, 3> p = lists[domain][i];

      auto violation_report_data =
          app.GetSampler()->GetParticleSystem()->GetDomain(domain)->GetConstraints()->violationReportData(p);

      for (int j = 0; j < 2; j++) {
        for (int k = 0; k < violation_report_data[j].size(); k++) {
          if (violation_report_data[j][k] > slack) {
            std::cout << "VIOLATION: Shape# " << int(domain / domains_per_shape) << " domain# "
                      << domain % domains_per_shape << " point# " << i << " " << types[j] << " constraint " << k
                      << " of magnitude " << violation_report_data[j][k] << " by point " << p << std::endl;
          }
          // else std::cout << "Good point: Shape# " << int(domain/domains_per_shape) << " domain# "
          // << domain%domains_per_shape  << " point# " << i << " " << types[j] << " constraint "
          // << k << " with evaluation " << violation_report_data[j][k] << " by point "
          // << p << std::endl;
          if (violation_report_data[j][k] > slack) {
            good = false;
          }
        }
      }
    }
  }
  return good;
};

//---------------------------------------------------------------------------
TEST(OptimizeTests, sample) {
  prep_temp("/optimize/sphere", "sample");

  // make sure we clean out at least one necessary file to make sure we re-run
  std::remove("optimize_particles/sphere10_DT_world.particles");

  // run with parameter file
  Optimize app;
  ProjectHandle project = std::make_shared<Project>();
  ASSERT_TRUE(project->load("optimize.swproj"));
  OptimizeParameters params(project);
  ASSERT_TRUE(params.set_up_optimize(&app));
  app.Run();

  // compute stats
  ParticleShapeStatistics stats;
  stats.read_point_files("analyze.xml");
  stats.compute_modes();
  stats.principal_component_projections();

  // print out eigenvalues (for debugging)
  auto values = stats.get_eigen_values();
  for (int i = 0; i < values.size(); i++) {
    std::cerr << "Eigenvalue " << i << " : " << values[i] << "\n";
  }

  // check the first mode of variation.
  // If Procrustes scaling is working, this should be small.
  // Otherwise it is quite large (>4000).
  double value = values[values.size() - 1];
  ASSERT_LT(value, 100);
}

//---------------------------------------------------------------------------
TEST(OptimizeTests, missing_optimize_parameters_test) {
  prep_temp("/optimize/sphere", "missing_optimize_parameters");

  ProjectHandle project = std::make_shared<Project>();
  ASSERT_TRUE(project->load("optimize.swproj"));

  // the project defines optimize parameters
  OptimizeParameters params_with(project);
  EXPECT_TRUE(params_with.has_optimize_parameters());

  // clearing them means defaults will be used
  project->clear_parameters(Parameters::OPTIMIZE_PARAMS);
  OptimizeParameters params_without(project);
  EXPECT_FALSE(params_without.has_optimize_parameters());
}

//---------------------------------------------------------------------------
TEST(OptimizeTests, open_mesh_test) {
  prep_temp("/optimize/hemisphere", "open_mesh_test");

  // make sure we clean out at least one necessary file to make sure we re-run
  std::remove("optimize_particles/hemisphere00_world.particles");

  // run with parameter file
  Optimize app;
  ProjectHandle project = std::make_shared<Project>();
  ASSERT_TRUE(project->load("optimize.swproj"));
  OptimizeParameters params(project);
  ASSERT_TRUE(params.set_up_optimize(&app));
  app.Run();

  // compute stats
  ParticleShapeStatistics stats;
  stats.read_point_files("analyze.xml");
  stats.compute_modes();
  stats.principal_component_projections();

  // print out eigenvalues (for debugging)
  auto values = stats.get_eigen_values();
  for (int i = 0; i < values.size(); i++) {
    std::cerr << "Eigenvalue " << i << " : " << values[i] << "\n";
  }

  // check the first mode of variation.
  // If Procrustes scaling is working, this should be small.
  // Otherwise it is quite large (>4000).
  double value = values[values.size() - 1];
  ASSERT_LT(value, 100);
}

//---------------------------------------------------------------------------
TEST(OptimizeTests, fixed_domain) {
  prep_temp("/optimize/fixed_domain", "fixed_domain");

  // make sure we clean out the output file of interest
  std::remove("optimize_particles/sphere40_DT_world.particles");

  // run with parameter file
  Optimize app;
  ProjectHandle project = std::make_shared<Project>();
  ASSERT_TRUE(project->load("optimize.swproj"));
  OptimizeParameters params(project);
  ASSERT_TRUE(params.set_up_optimize(&app));
  app.Run();

  // compute stats
  ParticleShapeStatistics stats;
  stats.read_point_files("analyze.xml");
  stats.compute_modes();
  stats.principal_component_projections();

  // print out eigenvalues (for debugging)
  auto values = stats.get_eigen_values();
  for (int i = 0; i < values.size(); i++) {
    std::cerr << "Eigenvalue " << i << " : " << values[i] << "\n";
  }

  // check the first mode of variation.
  // Procrustes scaling is off for this fixed domain case, so it should be quite large. (>5000)
  // If the new non-fixed domain doesn't optimize, the value will be about 2800
  double value = values[values.size() - 1];
  ASSERT_GT(value, 5000);
}

//---------------------------------------------------------------------------
// #2275: the progress/time estimate (total_particle_iterations_) assumed every domain starts from a
// single seed particle and doubles at each split.  When a domain is seeded with initial points (as
// with initial landmarks or fixed domains) it starts with many particles and does fewer splits, so
// the estimate overcounted.  Verify the estimate matches the iterations actually performed, which is
// what keeps the progress bar and time estimate accurate.
TEST(OptimizeTests, initial_points_iteration_estimate) {
  prep_temp("/optimize/fixed_domain", "estimate");

  Optimize app;
  ProjectHandle project = std::make_shared<Project>();
  ASSERT_TRUE(project->load("optimize.swproj"));
  OptimizeParameters params(project);
  ASSERT_TRUE(params.set_up_optimize(&app));
  ASSERT_TRUE(app.Run());

  // The accumulated iterations should exactly reach the pre-computed estimate (progress hits 100%).
  ASSERT_GT(app.GetTotalParticleIterations(), 0);
  ASSERT_EQ(app.GetCompletedParticleIterations(), app.GetTotalParticleIterations());
}

//---------------------------------------------------------------------------
// #2192: when using fixed domains, the requested number of particles must match
// the existing (original) particle count.  A mismatch should be reported as an
// error rather than silently producing a broken model.
TEST(OptimizeTests, fixed_domain_particle_count_mismatch) {
  prep_temp("/optimize/fixed_domain", "fixed_domain_particle_count_mismatch");

  Optimize app;
  ProjectHandle project = std::make_shared<Project>();
  ASSERT_TRUE(project->load("optimize.swproj"));
  OptimizeParameters params(project);

  // the fixed shapes have 32 particles; request a different count
  params.set_number_of_particles({64});

  // set_up_optimize should refuse the inconsistent configuration
  EXPECT_THROW(params.set_up_optimize(&app), std::invalid_argument);
}

//---------------------------------------------------------------------------
TEST(OptimizeTests, fixed_domain_procrustes) {
  prep_temp("/optimize/fixed_domain", "fixed_domain_procrustes");

  // make sure we clean out the output file of interest
  std::remove("optimize_particles/sphere40_DT_world.particles");

  // Load the same project as fixed_domain but enable Procrustes with scaling
  Optimize app;
  ProjectHandle project = std::make_shared<Project>();
  ASSERT_TRUE(project->load("optimize.swproj"));
  OptimizeParameters params(project);
  params.set_use_procrustes(true);
  params.set_procrustes_interval(3);
  params.set_use_procrustes_scaling(true);
  params.set_use_procrustes_rotation_translation(true);
  ASSERT_TRUE(params.set_up_optimize(&app));
  bool success = app.Run();
  ASSERT_TRUE(success);

  // compute stats
  ParticleShapeStatistics stats;
  stats.read_point_files("analyze.xml");
  stats.compute_modes();
  stats.principal_component_projections();

  // print out eigenvalues (for debugging)
  auto values = stats.get_eigen_values();
  for (int i = 0; i < values.size(); i++) {
    std::cerr << "Eigenvalue " << i << " : " << values[i] << "\n";
  }

  // Fixed shapes keep their existing Procrustes transforms (identity in this test).
  // Only the new shape (sphere40) gets a Procrustes transform computed via OPA against
  // the fixed mean. Since the test fixed shapes have identity transforms with different
  // scales, the eigenvalue will be large (scale variation is not normalized).
  // In a real pipeline, fixed shapes would have proper Procrustes transforms from their
  // original optimization. Here we just verify the optimization completes successfully.
  double value = values[values.size() - 1];
  ASSERT_GT(value, 0.0);
}

//---------------------------------------------------------------------------
// Test that multiple new (non-fixed) shapes don't interact with each other.
// Running two new shapes together with fixed shapes should produce the same
// result as running each new shape individually with the same fixed shapes.
TEST(OptimizeTests, fixed_domain_independence) {
  // Helper lambda: run optimization with specified fixed/excluded/new configuration
  // Returns local particles for each domain, indexed by domain index in the project
  auto run_optimize = [](const std::string& temp_name, const std::vector<bool>& is_fixed,
                         const std::vector<bool>& is_excluded) -> std::vector<std::vector<itk::Point<double>>> {
    prep_temp("/optimize/fixed_domain", temp_name);

    Optimize app;
    ProjectHandle project = std::make_shared<Project>();
    EXPECT_TRUE(project->load("optimize.swproj"));

    // Reconfigure which subjects are fixed/excluded
    auto subjects = project->get_subjects();
    for (int i = 0; i < subjects.size(); i++) {
      subjects[i]->set_fixed(is_fixed[i]);
      subjects[i]->set_excluded(is_excluded[i]);
    }

    OptimizeParameters params(project);
    EXPECT_TRUE(params.set_up_optimize(&app));
    bool success = app.Run();
    EXPECT_TRUE(success);

    return app.GetLocalPoints();
  };

  // Project has 4 shapes: sphere10, sphere20, sphere30, sphere40
  // Run A: sphere10,20 fixed; sphere30,40 both new
  auto points_together = run_optimize("fixed_domain_indep_together", {true, true, false, false},  // is_fixed
                                      {false, false, false, false}                                // is_excluded
  );

  // Run B: sphere10,20 fixed; sphere30 new; sphere40 excluded
  auto points_30_alone = run_optimize("fixed_domain_indep_30", {true, true, false, false},  // is_fixed
                                      {false, false, false, true}  // is_excluded: sphere40 excluded
  );

  // Run C: sphere10,20 fixed; sphere40 new; sphere30 excluded
  auto points_40_alone = run_optimize("fixed_domain_indep_40", {true, true, false, false},  // is_fixed
                                      {false, false, true, false}  // is_excluded: sphere30 excluded
  );

  // In run A (together), domains are: 0=sphere10, 1=sphere20, 2=sphere30, 3=sphere40
  // In run B (30 alone), domains are: 0=sphere10, 1=sphere20, 2=sphere30
  // In run C (40 alone), domains are: 0=sphere10, 1=sphere20, 2=sphere40

  // Compare sphere30 particles: run A domain 2 vs run B domain 2
  ASSERT_EQ(points_together[2].size(), points_30_alone[2].size());
  for (int i = 0; i < points_together[2].size(); i++) {
    for (int d = 0; d < 3; d++) {
      EXPECT_NEAR(points_together[2][i][d], points_30_alone[2][i][d], 1e-6)
          << "sphere30 particle " << i << " dim " << d << " differs";
    }
  }

  // Compare sphere40 particles: run A domain 3 vs run C domain 2
  ASSERT_EQ(points_together[3].size(), points_40_alone[2].size());
  for (int i = 0; i < points_together[3].size(); i++) {
    for (int d = 0; d < 3; d++) {
      EXPECT_NEAR(points_together[3][i][d], points_40_alone[2][i][d], 1e-6)
          << "sphere40 particle " << i << " dim " << d << " differs";
    }
  }

  std::cerr << "Fixed domain independence test passed: new shapes produce identical "
            << "results whether run together or individually\n";
}

//---------------------------------------------------------------------------
TEST(OptimizeTests, fixed_mesh_domain_test) {
  prep_temp("/optimize/fixed_mesh_domain", "fixed_mesh_domain");

  // make sure we clean out the output file of interest
  std::remove("optimize_particles/id0002_ss3_world.particles");

  // run with parameter file
  Optimize app;
  ProjectHandle project = std::make_shared<Project>();
  ASSERT_TRUE(project->load("optimize.swproj"));
  OptimizeParameters params(project);
  ASSERT_TRUE(params.set_up_optimize(&app));
  app.Run();

  // compute stats
  ParticleShapeStatistics stats;
  stats.read_point_files("analyze.xml");
  stats.compute_modes();
  stats.principal_component_projections();

  // print out eigenvalues (for debugging)
  auto values = stats.get_eigen_values();
  for (int i = 0; i < values.size(); i++) {
    std::cerr << "Eigenvalue " << i << " : " << values[i] << "\n";
  }

  // check the first mode of variation.
  double value = values[values.size() - 1];
  ASSERT_GT(value, 250);
}

//---------------------------------------------------------------------------
TEST(OptimizeTests, use_normals_test) {
  prep_temp("/optimize/use_normals", "use_normals");

  // make sure we clean out at least one output file
  std::remove("optimize_particles/sphere10_DT_world.particles");

  // run with parameter file
  Optimize app;
  ProjectHandle project = std::make_shared<Project>();
  ASSERT_TRUE(project->load("optimize.swproj"));
  OptimizeParameters params(project);
  ASSERT_TRUE(params.set_up_optimize(&app));
  app.Run();

  // compute stats
  ParticleShapeStatistics stats;
  stats.read_point_files("analyze.xml");
  stats.compute_modes();
  stats.principal_component_projections();

  // print out eigenvalues (for debugging)
  auto values = stats.get_eigen_values();
  for (int i = 0; i < values.size(); i++) {
    std::cerr << "Eigenvalue " << i << " : " << values[i] << "\n";
  }

  // Check the modes of variation.  The first mode should contain almost all the variation and the 2nd
  // and higher modes should contain very little
  ASSERT_GT(values[values.size() - 1], 2500);
  ASSERT_LT(values[values.size() - 2], 300);
}

//---------------------------------------------------------------------------
TEST(OptimizeTests, mesh_use_normals_test) {
  prep_temp("/optimize/mesh_use_normals", "mesh_use_normals");

  // make sure we clean out at least one output file
  std::remove("optimize_particles/sphere_00_world.particles");

  // run with parameter file
  Optimize app;
  ProjectHandle project = std::make_shared<Project>();
  ASSERT_TRUE(project->load("optimize.swproj"));
  OptimizeParameters params(project);
  ASSERT_TRUE(params.set_up_optimize(&app));
  app.Run();

  // compute stats
  ParticleShapeStatistics stats;
  stats.read_point_files("analyze.xml");
  stats.compute_modes();
  stats.principal_component_projections();

  // print out eigenvalues (for debugging)
  auto values = stats.get_eigen_values();
  for (int i = 0; i < values.size(); i++) {
    std::cerr << "Eigenvalue " << i << " : " << values[i] << "\n";
  }

  // Check the modes of variation.  The first mode should contain almost all the variation and the 2nd
  // and higher modes should contain very little
  ASSERT_GT(values[values.size() - 1], 750.0);
  ASSERT_LT(values[values.size() - 2], 10);
}

//---------------------------------------------------------------------------
//! Give every mesh a scalar field and optimize with it as an attribute
static ProjectHandle prep_mesh_scalar_project() {
  ProjectHandle project = std::make_shared<Project>();
  if (!project->load("optimize.swproj")) {
    return nullptr;
  }

  for (auto& subject : project->get_subjects()) {
    std::vector<std::string> filenames;
    for (const auto& filename : subject->get_groomed_filenames()) {
      Mesh mesh = MeshUtils::threadSafeReadMesh(filename);

      // deliberately a float field: that is how scalars usually arrive on a mesh
      auto height = vtkSmartPointer<vtkFloatArray>::New();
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
    subject->set_groomed_filenames(filenames);
  }
  project->update_subjects();

  return project;
}

//---------------------------------------------------------------------------
TEST(OptimizeTests, mesh_scalars_test) {
  prep_temp("/optimize/mesh_use_normals", "mesh_scalars");

  auto project = prep_mesh_scalar_project();
  ASSERT_TRUE(project != nullptr);

  OptimizeParameters params(project);
  params.set_field_attributes({"height"});
  params.set_field_attribute_weights({1.0});
  params.set_number_of_particles({32});
  params.set_optimization_iterations(20);

  Optimize app;
  ASSERT_TRUE(params.set_up_optimize(&app));

  // a scalar attribute is matched through the mesh-based correspondence path
  ASSERT_TRUE(app.GetUseMeshBasedAttributes());
  ASSERT_EQ(app.GetAttributesPerDomain()[0], 1);

  ASSERT_TRUE(app.Run());

  auto points = app.GetLocalPoints();
  ASSERT_EQ(points.size(), 4);
  for (const auto& shape : points) {
    ASSERT_EQ(shape.size(), 32);
  }
}

//---------------------------------------------------------------------------
TEST(OptimizeTests, mesh_scalars_missing_field_test) {
  prep_temp("/optimize/mesh_use_normals", "mesh_scalars_missing_field");

  auto project = prep_mesh_scalar_project();
  ASSERT_TRUE(project != nullptr);

  OptimizeParameters params(project);
  params.set_field_attributes({"not_a_field"});
  params.set_field_attribute_weights({1.0});
  params.set_number_of_particles({32});

  // a field the meshes don't carry has to be reported, not interpolated as garbage
  Optimize app;
  ASSERT_THROW(params.set_up_optimize(&app), std::invalid_argument);
}

//---------------------------------------------------------------------------
//! Optimize spheres that carry a patch field at a different place on each shape.  Returns the spread
//! across the shapes of the field under each particle, averaged over the particles, or -1 on failure.
static double run_mesh_patch_optimization(const std::string& name, bool use_field) {
  prep_temp("/optimize/mesh_use_normals", name);

  ProjectHandle project = std::make_shared<Project>();
  if (!project->load("optimize.swproj")) {
    return -1.0;
  }

  const double degrees = std::acos(-1.0) / 180.0;
  const double width = 25.0 * degrees;

  std::vector<Mesh> meshes;
  for (auto& subject : project->get_subjects()) {
    Mesh mesh = MeshUtils::threadSafeReadMesh(subject->get_groomed_filenames()[0]);

    // the spheres are centered on the origin: move the patch around them from shape to shape
    const double angle = (-30.0 + 20.0 * meshes.size()) * degrees;
    const Eigen::Vector3d patch_center(std::sin(angle), 0.0, std::cos(angle));

    auto patch = vtkSmartPointer<vtkFloatArray>::New();
    patch->SetName("patch");
    patch->SetNumberOfValues(mesh.numPoints());
    for (int i = 0; i < mesh.numPoints(); i++) {
      auto point = mesh.getPoint(i);
      const Eigen::Vector3d direction = Eigen::Vector3d(point[0], point[1], point[2]).normalized();
      const double separation = std::acos(std::clamp(direction.dot(patch_center), -1.0, 1.0));
      patch->SetValue(i, std::exp(-0.5 * (separation / width) * (separation / width)));
    }
    mesh.setField("patch", patch, Mesh::Point);

    std::string filename = "sphere_patch_" + std::to_string(meshes.size()) + ".vtk";
    mesh.write(filename);
    subject->set_original_filenames({filename});
    subject->set_groomed_filenames({filename});
    meshes.push_back(mesh);
  }
  project->update_subjects();

  OptimizeParameters params(project);
  if (use_field) {
    params.set_field_attributes({"patch"});
    params.set_field_attribute_weights({100.0});
  }
  params.set_use_normals({false});
  params.set_number_of_particles({32});

  Optimize app;
  if (!params.set_up_optimize(&app) || !app.Run()) {
    return -1.0;
  }

  auto points = app.GetLocalPoints();
  const size_t num_particles = points[0].size();
  double total = 0.0;
  for (size_t j = 0; j < num_particles; j++) {
    Eigen::VectorXd values(points.size());
    for (size_t shape = 0; shape < points.size(); shape++) {
      values[shape] = meshes[shape].getFieldValue("patch", meshes[shape].closestPointId(points[shape][j]));
    }
    total += std::sqrt((values.array() - values.mean()).square().mean());
  }
  return total / num_particles;
}

//---------------------------------------------------------------------------
TEST(OptimizeTests, mesh_scalars_follow_field_test) {
  // a sphere says nothing about where the patch is, so only the field can line the particles up on it
  const double without_field = run_mesh_patch_optimization("mesh_scalars_patch_off", false);
  const double with_field = run_mesh_patch_optimization("mesh_scalars_patch_on", true);
  std::cerr << "Spread of the field under a particle: " << without_field << " without the attribute, "
            << with_field << " with it\n";

  ASSERT_GT(without_field, 0.0);
  ASSERT_GE(with_field, 0.0);
  ASSERT_LT(with_field, 0.5 * without_field);
}

//---------------------------------------------------------------------------
TEST(OptimizeTests, embedded_python_test) {
  prep_temp("/simple", "embedded_python");

  // disable test on windows
  // Note that this test works fine on native windows, but something about GitHub Actions Runner is causing
  // An error when importing numpy.  For now, we are just going to skip this test on windows
#ifdef _WIN32
  GTEST_SKIP() << "Skipping embedded_python_test on Windows";
#endif

  // run with parameter file
  std::string paramfile = std::string("python_embedded.xml");
  Optimize app;
  OptimizeParameterFile param;
  ASSERT_TRUE(param.load_parameter_file(paramfile.c_str(), &app));
  bool result = app.Run();

  ASSERT_TRUE(result);
}

//---------------------------------------------------------------------------
TEST(OptimizeTests, project_test) {
  prep_temp("/optimize/sphere", "project");

  // make sure we clean out at least one necessary file to make sure we re-run
  std::remove("optimize_particles/sphere10_DT_world.particles");

  Optimize app;

  // set up optimizer from project
  ProjectHandle project = std::make_shared<Project>();
  project->load("optimize.xlsx");
  OptimizeParameters params(project);
  params.set_up_optimize(&app);

  // run optimize
  bool success = app.Run();
  ASSERT_TRUE(success);

  // compute stats
  ParticleShapeStatistics stats;
  stats.read_point_files("analyze.xml");
  stats.compute_modes();
  stats.principal_component_projections();

  // print out eigenvalues (for debugging)
  auto values = stats.get_eigen_values();
  for (int i = 0; i < values.size(); i++) {
    std::cerr << "Eigenvalue " << i << " : " << values[i] << "\n";
  }

  // check the first mode of variation.
  // If Procrustes scaling is working, this should be small.
  // Otherwise it is quite large (>4000).
  double value = values[values.size() - 1];
  ASSERT_LT(value, 100);
}

//---------------------------------------------------------------------------
TEST(OptimizeTests, contour_domain_test) {
  prep_temp("/optimize/supershapes_2d", "contour_domain");

  // make sure we clean out at least one output file
  std::remove("optimize_particles/ss_0_groomed_world.particles");

  // run with parameter file
  Optimize app;
  ProjectHandle project = std::make_shared<Project>();
  ASSERT_TRUE(project->load("optimize.swproj"));
  OptimizeParameters params(project);
  ASSERT_TRUE(params.set_up_optimize(&app));
  app.Run();

  // compute stats
  ParticleShapeStatistics stats;
  stats.read_point_files("analyze.xml");
  stats.compute_modes();
  stats.principal_component_projections();

  // print out eigenvalues (for debugging)
  auto values = stats.get_eigen_values();
  for (int i = 0; i < values.size(); i++) {
    std::cerr << "Eigenvalue " << i << " : " << values[i] << "\n";
  }

  // Check the modes of variation.  The first mode should contain almost all the variation and the 2nd
  // and higher modes should contain very little
  ASSERT_GT(values[values.size() - 1], 2000.0);
  ASSERT_LT(values[values.size() - 2], 1.0);
}

//---------------------------------------------------------------------------
// #2377: a contour stored as a VTK polyline (a single line cell with more than two points)
// was misdetected as a mesh and crashed optimization. Verify it is treated as a contour
// and optimizes successfully.
TEST(OptimizeTests, contour_polyline_test) {
  prep_temp("/optimize/contour_polyline", "contour_polyline");

  Optimize app;
  ProjectHandle project = std::make_shared<Project>();
  ASSERT_TRUE(project->load("optimize.swproj"));
  OptimizeParameters params(project);
  ASSERT_TRUE(params.set_up_optimize(&app));
  ASSERT_TRUE(app.Run());

  // each polyline domain should be treated as a contour and receive the requested particles
  auto ps = app.GetSampler()->GetParticleSystem();
  ASSERT_EQ(ps->GetNumberOfDomains(), 3);
  for (size_t d = 0; d < ps->GetNumberOfDomains(); d++) {
    EXPECT_EQ(ps->GetDomain(d)->GetDomainType(), DomainType::Contour);
    EXPECT_EQ(ps->GetPositions(d)->GetSize(), 16);
  }
}

//---------------------------------------------------------------------------
TEST(OptimizeTests, procrustes_disabled_test) {
  prep_temp("/optimize/procrustes", "procrustes_disabled_test");

  ProjectHandle project = std::make_shared<Project>();
  project->load("procrustes.swproj");
  OptimizeParameters params(project);
  params.set_use_procrustes(false);

  Optimize app;
  params.set_up_optimize(&app);

  // run optimize
  bool success = app.Run();
  ASSERT_TRUE(success);

  // compute stats
  ParticleShapeStatistics stats(project);
  stats.compute_modes();
  stats.principal_component_projections();

  // print out eigenvalues (for debugging)
  auto values = stats.get_eigen_values();
  for (int i = 0; i < values.size(); i++) {
    std::cerr << "Eigenvalue " << i << " : " << values[i] << "\n";
  }
  ASSERT_GT(values[values.size() - 1], 700.0);
}

//---------------------------------------------------------------------------
TEST(OptimizeTests, procrustes_no_scale_test) {
  prep_temp("/optimize/procrustes", "procrustes_no_scale_test");

  ProjectHandle project = std::make_shared<Project>();
  project->load("procrustes.swproj");
  OptimizeParameters params(project);
  params.set_use_procrustes(true);
  params.set_use_procrustes_rotation_translation(true);
  params.set_use_procrustes_scaling(false);

  Optimize app;
  params.set_up_optimize(&app);

  // run optimize
  bool success = app.Run();
  ASSERT_TRUE(success);

  // compute stats
  ParticleShapeStatistics stats(project);
  stats.compute_modes();
  stats.principal_component_projections();

  // print out eigenvalues (for debugging)
  auto values = stats.get_eigen_values();
  for (int i = 0; i < values.size(); i++) {
    std::cerr << "Eigenvalue " << i << " : " << values[i] << "\n";
  }
  ASSERT_GT(values[values.size() - 1], 150.0);
  ASSERT_LT(values[values.size() - 1], 205.0);
}

//---------------------------------------------------------------------------
TEST(OptimizeTests, procrustes_both_enabled_test) {
  prep_temp("/optimize/procrustes", "procrustes_both_enabled_test");

  ProjectHandle project = std::make_shared<Project>();
  project->load("procrustes.swproj");
  OptimizeParameters params(project);
  params.set_use_procrustes(true);
  params.set_use_procrustes_rotation_translation(true);
  params.set_use_procrustes_scaling(true);

  Optimize app;
  params.set_up_optimize(&app);

  // run optimize
  bool success = app.Run();
  ASSERT_TRUE(success);

  // compute stats
  ParticleShapeStatistics stats(project);
  stats.compute_modes();
  stats.principal_component_projections();

  // print out eigenvalues (for debugging)
  auto values = stats.get_eigen_values();
  for (int i = 0; i < values.size(); i++) {
    std::cerr << "Eigenvalue " << i << " : " << values[i] << "\n";
  }
  // should be tiny with all of procrustes enabled
  ASSERT_LT(values[values.size() - 1], 2.0);
}

//---------------------------------------------------------------------------
TEST(OptimizeTests, procrustes_scale_only_test) {
  prep_temp("/optimize/procrustes", "procrustes_scale_only_test");

  ProjectHandle project = std::make_shared<Project>();
  project->load("procrustes.swproj");
  OptimizeParameters params(project);
  params.set_use_procrustes(true);
  params.set_use_procrustes_rotation_translation(false);
  params.set_use_procrustes_scaling(true);

  Optimize app;
  params.set_up_optimize(&app);

  // run optimize
  bool success = app.Run();
  ASSERT_TRUE(success);

  // compute stats
  ParticleShapeStatistics stats(project);
  stats.compute_modes();
  stats.principal_component_projections();

  // print out eigenvalues (for debugging)
  auto values = stats.get_eigen_values();
  for (int i = 0; i < values.size(); i++) {
    std::cerr << "Eigenvalue " << i << " : " << values[i] << "\n";
  }
  // wide bounds: the result shifts ~15% between optimized and unoptimized (coverage) builds
  ASSERT_GT(values[values.size() - 1], 100.0);
  ASSERT_LT(values[values.size() - 1], 500.0);
}

// TODO Move this to mesh tests?
//---------------------------------------------------------------------------
TEST(OptimizeTests, mesh_geodesics_test) {
  const std::string sphere_mesh_path = std::string(TEST_DATA_DIR) + "/sphere_highres.ply";
  const auto sw_mesh = MeshUtils::threadSafeReadMesh(sphere_mesh_path);
  Surface mesh(sw_mesh.getVTKMesh(), true, 1000000);

  auto polar2cart = [](double theta, double phi) {
    const double x = sin(theta) * cos(phi);
    const double y = sin(theta) * sin(phi);
    const double z = cos(theta);
    const itk::Point<double, 3> pt({x, y, z});
    return pt;
  };

  // sample a bunch of points (deterministically) on the sphere and check whether the returned
  // geodesic distance is close to the analytically computed value
  for (int i = 0; i < 100; i++) {
    for (int j = 0; j < 100; j++) {
      const double theta0 = M_2PI * (i % 10) / 10.0;
      const double phi0 = M_2PI * (i / 10) / 10.0;
      const double theta1 = M_2PI * (j % 10) / 10.0;
      const double phi1 = M_2PI * (j / 10) / 10.0;

      const auto pt_a = polar2cart(theta0, phi0);
      const auto pt_b = polar2cart(theta1, phi1);
      const double a_dot_b = std::max(std::min(dot_product(pt_a.GetVnlVector(), pt_b.GetVnlVector()), 1.0), -1.0);

      const double computed = mesh.compute_distance(pt_a, -1, pt_b, -1);
      const double truth = acos(a_dot_b);

      // std::cerr << "Geodesics test: " << computed << " " << truth << "\n";
      ASSERT_NEAR(computed, truth, 0.06);
    }
  }
}

// Constraint tests
//---------------------------------------------------------------------------
TEST(OptimizeTests, cutting_plane_test) {
  prep_temp("/optimize/cutting_plane_multi", "cutting_plane_test");

  // make sure we clean out at least one output file
  std::remove("optimize_particles/sphere10_DT_world.particles");

  auto start = shapeworks::ShapeWorksUtils::now();

  // run with parameter file
  Optimize app;
  ProjectHandle project = std::make_shared<Project>();
  ASSERT_TRUE(project->load("optimize.swproj"));
  OptimizeParameters params(project);
  ASSERT_TRUE(params.set_up_optimize(&app));
  app.Run();

  // compute stats
  ParticleShapeStatistics stats;
  stats.read_point_files("analyze.xml");
  stats.compute_modes();
  stats.principal_component_projections();

  bool good = check_constraint_violations(app, 1.5e-1);

  auto end = shapeworks::ShapeWorksUtils::now();
  std::cout << "Time taken to run cutting_plane optimize test: "
            << shapeworks::ShapeWorksUtils::elapsed(start, end, false) << "sec \n";

  ASSERT_TRUE(good);
}

//---------------------------------------------------------------------------
// Editing a cutting plane's center/normal (e.g. in the Studio table) rebuilds its defining points
// via updatePointsFromPlane().  Verify that the edited center/normal survive a round-trip back through
// updatePlaneFromPoints() (the derivation used everywhere else).
TEST(OptimizeTests, plane_constraint_update_points_from_plane) {
  PlaneConstraint plane;

  // start from three points defining an arbitrary plane
  plane.points() = {Eigen::Vector3d(1, 0, 0), Eigen::Vector3d(0, 1, 0), Eigen::Vector3d(0, 0, 1)};
  plane.updatePlaneFromPoints();

  // edit the center and normal, then rebuild the defining points
  const Eigen::Vector3d new_center(3.0, -2.0, 5.0);
  const Eigen::Vector3d new_normal = Eigen::Vector3d(1.0, 2.0, -2.0).normalized();
  plane.setPlanePoint(new_center);
  plane.setPlaneNormal(new_normal);
  plane.updatePointsFromPlane();

  ASSERT_EQ(plane.points().size(), 3);

  // re-derive center/normal from the rebuilt points and confirm they match the edited values
  plane.updatePlaneFromPoints();
  ASSERT_TRUE(plane.getPlanePoint().isApprox(new_center, 1e-6));
  // normal direction must be preserved (not flipped)
  ASSERT_NEAR(plane.getPlaneNormal().normalized().dot(new_normal), 1.0, 1e-6);
}

//---------------------------------------------------------------------------
// Editing the center/normal in the Studio table should move the plane while preserving the shape of
// the three user-placed defining points (setPlaneCenter translates, setPlaneNormalDirection rotates).
TEST(OptimizeTests, plane_constraint_edit_preserves_point_shape) {
  // a deliberately non-equilateral triangle
  const std::vector<Eigen::Vector3d> original = {Eigen::Vector3d(0, 0, 0), Eigen::Vector3d(4, 0, 0),
                                                 Eigen::Vector3d(0, 1, 0)};

  // the three squared edge lengths characterize the triangle's shape/size
  auto edge_lengths = [](const std::vector<Eigen::Vector3d>& p) {
    return Eigen::Vector3d((p[1] - p[0]).norm(), (p[2] - p[1]).norm(), (p[0] - p[2]).norm());
  };
  const Eigen::Vector3d original_edges = edge_lengths(original);

  // --- center edit: translate ---
  {
    PlaneConstraint plane;
    plane.points() = original;
    plane.updatePlaneFromPoints();
    const Eigen::Vector3d old_normal = plane.getPlaneNormal();

    const Eigen::Vector3d new_center(10.0, -5.0, 7.0);
    plane.setPlaneCenter(new_center);
    plane.updatePlaneFromPoints();

    ASSERT_TRUE(plane.getPlanePoint().isApprox(new_center, 1e-6));             // center applied
    ASSERT_TRUE(edge_lengths(plane.points()).isApprox(original_edges, 1e-6));  // shape preserved
    ASSERT_NEAR(plane.getPlaneNormal().dot(old_normal), 1.0, 1e-6);            // normal unchanged
  }

  // --- normal edit: rotate ---
  {
    PlaneConstraint plane;
    plane.points() = original;
    plane.updatePlaneFromPoints();
    const Eigen::Vector3d old_center = plane.getPlanePoint();

    const Eigen::Vector3d new_normal = Eigen::Vector3d(1.0, 1.0, 1.0).normalized();
    // pass a non-unit vector to confirm it is normalized internally
    plane.setPlaneNormalDirection(2.0 * new_normal);
    plane.updatePlaneFromPoints();

    ASSERT_NEAR(plane.getPlaneNormal().normalized().dot(new_normal), 1.0, 1e-6);  // normal applied
    ASSERT_TRUE(plane.getPlanePoint().isApprox(old_center, 1e-6));                // center preserved
    ASSERT_TRUE(edge_lengths(plane.points()).isApprox(original_edges, 1e-6));     // shape preserved
  }
}

//---------------------------------------------------------------------------
TEST(OptimizeTests, ffc_test) {
  prep_temp("/optimize/ffc", "ffc_test");

  // make sure we clean out at least one output file
  std::remove("optimize_particles/sphere10_DT_world.particles");

  // run with parameter file
  Optimize app;
  ProjectHandle project = std::make_shared<Project>();
  ASSERT_TRUE(project->load("optimize.xlsx"));
  OptimizeParameters params(project);
  ASSERT_TRUE(params.set_up_optimize(&app));
  app.Run();

  // compute stats
  ParticleShapeStatistics stats;
  stats.read_point_files("analyze.xml");
  stats.compute_modes();
  stats.principal_component_projections();

  bool good = check_constraint_violations(app, 1.0);

  ASSERT_TRUE(good);
}

//---------------------------------------------------------------------------
TEST(OptimizeTests, multi_domain_constraint) {
  prep_temp("/optimize/multidomain_constraints", "multi_domain_constraint");

  // make sure we clean out at least one output file
  std::remove("optimize_particles/sphere10_DT_world.particles");
  std::remove("optimize_particles/sphere10_DT_50_world.particles");

  // run with parameter file
  Optimize app;
  ProjectHandle project = std::make_shared<Project>();
  ASSERT_TRUE(project->load("optimize.swproj"));
  OptimizeParameters params(project);
  ASSERT_TRUE(params.set_up_optimize(&app));
  app.Run();

  // compute stats
  ParticleShapeStatistics stats;
  stats.read_point_files("analyze.xml");
  stats.compute_modes();
  stats.principal_component_projections();

  bool good = check_constraint_violations(app, 9.5e-1);

  ASSERT_TRUE(good);
}

//---------------------------------------------------------------------------
TEST(OptimizeTests, mesh_ffc_test) {
  prep_temp("/optimize/mesh_constraints", "mesh_ffc_test");

  // make sure we clean out at least one output file
  std::remove("optimize_particles/sphere10_world.particles");
  std::remove("optimize_particles/sphere20_world.particles");
  std::remove("optimize_particles/sphere30_world.particles");
  std::remove("optimize_particles/sphere40_world.particles");

  // run with parameter file
  Optimize app;
  ProjectHandle project = std::make_shared<Project>();
  ASSERT_TRUE(project->load("optimize.swproj"));
  OptimizeParameters params(project);
  ASSERT_TRUE(params.set_up_optimize(&app));
  app.Run();

  // compute stats
  ParticleShapeStatistics stats;
  stats.read_point_files("analyze.xml");
  stats.compute_modes();
  stats.principal_component_projections();

  // print out eigenvalues (for debugging)
  auto values = stats.get_eigen_values();
  for (int i = 0; i < values.size(); i++) {
    std::cerr << "Eigenvalue " << i << " : " << values[i] << "\n";
  }

  bool good = check_constraint_violations(app, 4.0e-1);
  ASSERT_TRUE(good);
}

//---------------------------------------------------------------------------
TEST(OptimizeTests, mesh_ffc_test_aug_lag) {
  prep_temp("/optimize/mesh_constraints_aug_lag", "mesh_ffc_test_aug_lag");

  // make sure we clean out at least one output file
  std::remove("optimize_particles/sphere10_world.particles");
  std::remove("optimize_particles/sphere20_world.particles");
  std::remove("optimize_particles/sphere30_world.particles");
  std::remove("optimize_particles/sphere40_world.particles");

  // run with parameter file
  Optimize app;
  ProjectHandle project = std::make_shared<Project>();
  ASSERT_TRUE(project->load("optimize.swproj"));
  OptimizeParameters params(project);
  ASSERT_TRUE(params.set_up_optimize(&app));
  app.Run();

  // compute stats
  ParticleShapeStatistics stats;
  stats.read_point_files("analyze.xml");
  stats.compute_modes();
  stats.principal_component_projections();

  // print out eigenvalues (for debugging)
  auto values = stats.get_eigen_values();
  for (int i = 0; i < values.size(); i++) {
    std::cerr << "Eigenvalue " << i << " : " << values[i] << "\n";
  }

  bool good = check_constraint_violations(app, 20.0e-1);
  ASSERT_TRUE(good);
}

//---------------------------------------------------------------------------
TEST(OptimizeTests, vtk_output) {
  prep_temp("/optimize/sphere", "vtk_output");

  // make sure we clean out at least one necessary file to make sure we re-run
  std::remove("vtk_output_particles/sphere10_DT_world.vtk");

  // run with parameter file
  Optimize app;
  ProjectHandle project = std::make_shared<Project>();
  ASSERT_TRUE(project->load("vtk_output.swproj"));
  OptimizeParameters params(project);
  ASSERT_TRUE(params.set_up_optimize(&app));
  app.Run();

  // compute stats
  ParticleShapeStatistics stats;
  stats.read_point_files("analyze_vtk_output.xml");
  stats.compute_modes();
  stats.principal_component_projections();

  // print out eigenvalues (for debugging)
  auto values = stats.get_eigen_values();
  for (int i = 0; i < values.size(); i++) {
    std::cerr << "Eigenvalue " << i << " : " << values[i] << "\n";
  }

  // check the first mode of variation.
  // If Procrustes scaling is working, this should be small.
  // Otherwise it is quite large (>4000).
  double value = values[values.size() - 1];
  ASSERT_LT(value, 100);
}

//---------------------------------------------------------------------------
TEST(OptimizeTests, registration_initialization) {
  const std::vector<std::string> shapes = {"ellipsoid_00.DT.nrrd", "ellipsoid_01.DT.nrrd", "ellipsoid_02.DT.nrrd"};
  const int num_particles = 32;

  std::vector<std::string> paths;
  for (const auto& shape : shapes) {
    paths.push_back(std::string(TEST_DATA_DIR) + "/" + shape);
  }

  Optimize app;
  app.SetDomainsPerShape(1);
  app.SetNumberOfParticles({num_particles});
  app.SetOptimizationIterations(50);
  app.SetIterationsPerSplit(50);
  app.SetFileOutputEnabled(false);
  app.SetInitializationMode(Optimize::InitializationMode::Registration);

  for (const auto& path : paths) {
    app.AddImage(Image(path).getITKImage(), StringUtils::getFilename(path));
  }
  app.SetDomainPaths(paths);

  ASSERT_TRUE(app.Run());

  // a reference must have been chosen from the shapes provided
  const int reference = app.GetRegistrationReference();
  ASSERT_GE(reference, 0);
  ASSERT_LT(reference, static_cast<int>(shapes.size()));

  // every shape must end up with the full, matching set of particles
  auto* system = app.GetSampler()->GetParticleSystem();
  ASSERT_EQ(system->GetNumberOfDomains(), shapes.size());
  for (unsigned int domain = 0; domain < system->GetNumberOfDomains(); domain++) {
    ASSERT_EQ(system->GetNumberOfParticles(domain), num_particles);
  }

  // and those particles must lie on their own shape's surface
  for (unsigned int domain = 0; domain < shapes.size(); domain++) {
    Image dt(paths[domain]);
    double worst = 0.0;
    for (auto k = 0; k < system->GetNumberOfParticles(domain); k++) {
      auto position = system->GetPosition(k, domain);
      worst = std::max(worst, std::abs(static_cast<double>(dt.evaluate(Point({position[0], position[1], position[2]})))));
    }
    ASSERT_LT(worst, 1.0) << "domain " << domain << " has particles off its surface";
  }
}

//---------------------------------------------------------------------------
TEST(OptimizeTests, registration_initialization_parameters) {
  prep_temp("/optimize/sphere", "registration_initialization_parameters");

  ProjectHandle project = std::make_shared<Project>();
  ASSERT_TRUE(project->load("optimize.swproj"));

  // the historical behavior stays the default
  {
    Optimize app;
    OptimizeParameters params(project);
    ASSERT_EQ(params.get_initialization_mode(), "split");
    ASSERT_EQ(params.get_registration_grid_size(), 128);  // default preserved
    ASSERT_TRUE(params.set_up_optimize(&app));
    ASSERT_EQ(app.GetInitializationMode(), Optimize::InitializationMode::Split);
  }

  // the grid size round-trips through the project
  {
    OptimizeParameters params(project);
    params.set_registration_grid_size(96);
    ASSERT_EQ(params.get_registration_grid_size(), 96);
    params.set_registration_grid_size(128);  // restore for the checks below
  }

  // asking for registration in the project turns it on for the optimizer
  {
    Optimize app;
    OptimizeParameters params(project);
    params.set_initialization_mode("registration");
    params.set_registration_transform_type("Affine");
    params.set_registration_band(7.5);
    ASSERT_TRUE(params.set_up_optimize(&app));
    ASSERT_EQ(app.GetInitializationMode(), Optimize::InitializationMode::Registration);
  }

  // registration supplies the initial particles, so it cannot be combined with landmarks
  {
    Optimize app;
    OptimizeParameters params(project);
    params.set_initialization_mode("registration");
    params.set_use_landmarks(true);
    ASSERT_THROW(params.set_up_optimize(&app), std::invalid_argument);
  }

  // an unrecognized mode is rejected rather than silently falling back
  {
    Optimize app;
    OptimizeParameters params(project);
    params.set_initialization_mode("nonsense");
    ASSERT_THROW(params.set_up_optimize(&app), std::invalid_argument);
  }
}

//---------------------------------------------------------------------------
// A single shape is its own registration reference, so no particles are ever transferred.  The
// correspondence matrices are suspended while particles are spread over the reference, and nothing
// else would size them afterwards, so this used to index out of bounds (see ResyncObservers).
TEST(OptimizeTests, registration_initialization_single_shape) {
  const std::string path = std::string(TEST_DATA_DIR) + "/ellipsoid_00.DT.nrrd";
  const int num_particles = 16;

  Optimize app;
  app.SetDomainsPerShape(1);
  app.SetNumberOfParticles({num_particles});
  app.SetOptimizationIterations(10);
  app.SetIterationsPerSplit(10);
  app.SetFileOutputEnabled(false);
  app.SetInitializationMode(Optimize::InitializationMode::Registration);
  app.AddImage(Image(path).getITKImage(), StringUtils::getFilename(path));
  app.SetDomainPaths({path});

  ASSERT_TRUE(app.Run());

  auto* system = app.GetSampler()->GetParticleSystem();
  ASSERT_EQ(system->GetNumberOfDomains(), 1);
  ASSERT_EQ(system->GetNumberOfParticles(0), num_particles);

  // the single shape is the reference, so it must be the one chosen
  ASSERT_EQ(app.GetRegistrationReference(), 0);
}

//---------------------------------------------------------------------------
/// @brief Fraction of the total variance explained by the first PCA mode of the given shapes.
static double first_mode_fraction(const std::vector<std::vector<itk::Point<double>>>& shapes) {
  Eigen::MatrixXd values(shapes.size(), shapes[0].size() * 3);
  for (size_t shape = 0; shape < shapes.size(); shape++) {
    for (size_t particle = 0; particle < shapes[shape].size(); particle++) {
      for (int component = 0; component < 3; component++) {
        values(shape, particle * 3 + component) = shapes[shape][particle][component];
      }
    }
  }

  values.rowwise() -= values.colwise().mean();
  Eigen::VectorXd variances = values.jacobiSvd().singularValues().array().square();
  return variances[0] / variances.sum();
}

//---------------------------------------------------------------------------
// Disentangled spatiotemporal SSM (#2122).  Each subject in this dataset is an ellipsoid observed
// at eight time points.  Its X radius is fixed per subject, while its Y radius follows a trajectory
// that every subject shares, so within any single time point the subjects differ only in X radius.
// That is a single linear mode, and correspondence across subjects is good exactly when the first
// mode explains nearly all of the variance at every time point.
TEST(OptimizeTests, disentangled_spatiotemporal_test) {
  prep_temp("/optimize/disentangled_spatiotemporal", "disentangled_spatiotemporal");

  Optimize app;
  ProjectHandle project = std::make_shared<Project>();
  ASSERT_TRUE(project->load("disentangled.swproj"));
  OptimizeParameters params(project);
  ASSERT_TRUE(params.set_up_optimize(&app));
  ASSERT_TRUE(app.Run());

  // the disentangled objective has to have been used, not silently replaced by ensemble entropy
  ASSERT_EQ(app.GetSampler()->GetCorrespondenceMode(), CorrespondenceMode::DisentagledEnsembleEntropy);

  auto points = app.GetGlobalPoints();
  const int num_time_points = app.GetDomainsPerShape();
  const int num_subjects = points.size() / num_time_points;
  ASSERT_EQ(num_time_points, 8);
  ASSERT_EQ(num_subjects, 8);

  for (int time_point = 0; time_point < num_time_points; time_point++) {
    std::vector<std::vector<itk::Point<double>>> shapes;
    for (int subject = 0; subject < num_subjects; subject++) {
      shapes.push_back(points[subject * num_time_points + time_point]);
    }

    // ~0.99 when correspondence is good, and below 0.2 once it is lost
    double fraction = first_mode_fraction(shapes);
    std::cerr << "Time point " << time_point << " first mode fraction: " << fraction << "\n";
    ASSERT_GT(fraction, 0.95);
  }
}

//---------------------------------------------------------------------------
TEST(OptimizeTests, disentangled_clone_keeps_energy_mode) {
  // The optimizer evaluates clones, so a clone that drops the mode silently runs mean energy
  auto function = DisentangledCorrespondenceFunction::New();

  function->UseEntropy();
  auto entropy_clone = std::dynamic_pointer_cast<DisentangledCorrespondenceFunction>(function->clone());
  ASSERT_TRUE(entropy_clone);
  ASSERT_FALSE(entropy_clone->GetUseMeanEnergy());

  function->UseMeanenergy();
  auto mean_energy_clone = std::dynamic_pointer_cast<DisentangledCorrespondenceFunction>(function->clone());
  ASSERT_TRUE(mean_energy_clone);
  ASSERT_TRUE(mean_energy_clone->GetUseMeanEnergy());
}

//---------------------------------------------------------------------------
// The per-subject objective matrix was sized by the number of subjects rather than the number of
// time points, so a dataset with more time points than subjects used to abort.
TEST(OptimizeTests, disentangled_spatiotemporal_extra_time_points_test) {
  prep_temp("/optimize/disentangled_spatiotemporal", "disentangled_spatiotemporal_extra_time_points");

  Optimize app;
  ProjectHandle project = std::make_shared<Project>();
  ASSERT_TRUE(project->load("disentangled_extra_time_points.swproj"));
  OptimizeParameters params(project);
  ASSERT_TRUE(params.set_up_optimize(&app));
  ASSERT_TRUE(app.Run());

  ASSERT_EQ(app.GetDomainsPerShape(), 8);
  ASSERT_EQ(app.GetGlobalPoints().size(), 4 * 8);
}


//---------------------------------------------------------------------------
TEST(OptimizeTests, early_stopping_requires_control_shapes) {
  EarlyStopping early_stopping;
  early_stopping.SetConfigParams(10, 5, 0.1, EarlyStoppingStrategy::RelativeDifference, 0.2, false, "", 100);

  auto particle_system = ParticleSystem::New();
  particle_system->SetDomainsPerShape(1);

  // no fixed domains means there is nothing to build the reference model from
  EXPECT_FALSE(early_stopping.SetControlShapes(particle_system.GetPointer()));

  // before warmup, update is a no-op
  EXPECT_NO_THROW(early_stopping.update(50, particle_system.GetPointer()));
  // after warmup, updating without control shapes is an error
  EXPECT_THROW(early_stopping.update(200, particle_system.GetPointer()), std::runtime_error);
  EXPECT_FALSE(early_stopping.ShouldStop());
}

//---------------------------------------------------------------------------
// Run the fixed_domain project (three fixed shapes as controls, one new shape) with early stopping
// and return the number of optimization iterations performed.
static unsigned int run_fixed_domain_with_early_stopping(const std::string& name, EarlyStoppingConfig config) {
  prep_temp("/optimize/fixed_domain", name);
  Optimize app;
  ProjectHandle project = std::make_shared<Project>();
  EXPECT_TRUE(project->load("optimize.swproj"));
  OptimizeParameters params(project);
  EXPECT_TRUE(params.set_up_optimize(&app));
  app.SetEarlyStoppingConfig(config);
  app.Run();
  return app.GetSampler()->GetOptimizer()->get_number_of_iterations();
}

//---------------------------------------------------------------------------
TEST(OptimizeTests, early_stopping_relative_difference) {
  EarlyStoppingConfig config;
  config.enabled = true;
  config.frequency = 10;
  config.warmup_iters = 0;
  config.strategy = EarlyStoppingStrategy::RelativeDifference;
  config.threshold = 1e6;  // any change counts as converged, so it stops at the second check
  config.enable_logging = true;

  auto iterations = run_fixed_domain_with_early_stopping("early_stopping_relative_difference", config);
  std::cerr << "Early stopping (relative difference) stopped after " << iterations << " iterations\n";
  ASSERT_LT(iterations, 100);
}

//---------------------------------------------------------------------------
TEST(OptimizeTests, early_stopping_exponential_moving_average) {
  EarlyStoppingConfig config;
  config.enabled = true;
  config.frequency = 10;
  config.warmup_iters = 0;
  config.strategy = EarlyStoppingStrategy::ExponentialMovingAverage;
  config.threshold = 1e6;
  config.enable_logging = true;

  auto iterations = run_fixed_domain_with_early_stopping("early_stopping_ema", config);
  std::cerr << "Early stopping (EMA) stopped after " << iterations << " iterations\n";
  ASSERT_LT(iterations, 100);
}

//---------------------------------------------------------------------------
TEST(OptimizeTests, early_stopping_not_triggered) {
  // an unreachable threshold must not stop the optimization early
  EarlyStoppingConfig config;
  config.enabled = true;
  config.frequency = 50;
  config.warmup_iters = 0;
  config.threshold = 0.0;

  auto iterations = run_fixed_domain_with_early_stopping("early_stopping_not_triggered", config);
  ASSERT_GE(iterations, 1000);
}

//---------------------------------------------------------------------------
TEST(OptimizeTests, morphological_deviation_score_dominant_mode) {
  // Control shapes that vary almost entirely along one direction: the first mode alone explains
  // more than the 95% retained-variance ratio. The model must still fit (it used to retain zero
  // components and silently disable early stopping).
  Eigen::MatrixXd controls(4, 6);
  controls << 1.0, 1.0, 1.0, 1.0, 1.0, 1.0,  //
      2.0, 2.0, 2.0, 2.0, 2.0, 2.01,          //
      3.0, 3.0, 3.0, 3.0, 3.01, 3.0,          //
      4.0, 4.0, 4.0, 4.01, 4.0, 4.0;

  MorphologicalDeviationScore score;
  ASSERT_TRUE(score.SetControlShapes(controls));

  // a shape on the dominant mode scores much lower than one off it
  Eigen::MatrixXd tests(2, 6);
  tests << 2.5, 2.5, 2.5, 2.5, 2.5, 2.5,  //
      2.5, 2.5, 2.5, 2.5, 3.5, 2.5;
  Eigen::VectorXd scores = score.GetMorphoDevScore(tests);
  ASSERT_EQ(scores.size(), 2);
  EXPECT_LT(scores[0], scores[1]);

  EXPECT_EQ(score.GetPCACoefficients(tests).rows(), 2);
  EXPECT_THROW(score.SetRetainedVarianceRatio(0.0), std::invalid_argument);
}
