#include "Analyze.h"

#include <Groom/GroomParameters.h>
#include <Logging.h>
#include <Profiling.h>
#include <MeshWarper.h>
#include <Particles/ParticleNormalEvaluation.h>
#include <StringUtils.h>

#include <algorithm>
#include <boost/filesystem.hpp>
#include <nlohmann/json.hpp>

using json = nlohmann::ordered_json;

namespace shapeworks {

//---------------------------------------------------------------------------
static double round(double value, int digits = 6) {
  double multiplier = pow(10.0, digits);
  return std::round(value * multiplier) / multiplier;
}

//---------------------------------------------------------------------------
static json get_eigen_vectors(ParticleShapeStatistics* stats) {
  auto values = stats->get_eigen_vectors();

  std::vector<double> vals;
  for (size_t i = values.cols() - 1, ii = 0; i > 0; i--, ii++) {
    auto col = values.col(i);
    for (int j = 0; j < col.size(); j++) {
      vals.push_back(round(col[j]));
    }
  }

  return vals;
}

//---------------------------------------------------------------------------
static json create_line_chart(const std::string& title, const std::string& y_label, const Eigen::VectorXd& y) {
  std::vector<int> x(y.size());
  for (int i = 0; i < x.size(); i++) {
    x[i] = i + 1;
  }

  json chart;
  chart["title"] = title;
  chart["type"] = "line";
  chart["x_label"] = "Number of Modes";
  chart["y_label"] = y_label;
  chart["x"] = x;
  chart["y"] = y;
  return chart;
}

//---------------------------------------------------------------------------
static json create_charts(ParticleShapeStatistics* stats, int max_evaluation_modes) {
  // note: brace-initializing with a single json element yields an object (not an array) on MSVC
  json charts = json::array();
  charts.push_back(create_line_chart("Compactness", "Explained Variance", stats->get_compactness()));

  // generalization and specificity are expensive for large numbers of subjects, so they can be limited or skipped
  if (max_evaluation_modes != 0) {
    charts.push_back(create_line_chart("Generalization", "Generalization",
                                       stats->get_generalization(nullptr, nullptr, max_evaluation_modes)));
    charts.push_back(create_line_chart("Specificity", "Specificity",
                                       stats->get_specificity(nullptr, nullptr, max_evaluation_modes)));
  }
  return charts;
}

//---------------------------------------------------------------------------
static void write_good_bad_angles(json& json_object, ProjectHandle project, Analyze& analyze) {
  const int num_domains = project->get_number_of_domains_per_subject();
  auto shapes = analyze.get_shapes();

  std::vector<Eigen::MatrixXd> particles(num_domains);
  std::vector<Eigen::MatrixXd> normals(num_domains);
  for (int d = 0; d < num_domains; d++) {
    particles[d] = analyze.get_local_particle_system(d).get_matrix();
    normals[d].resize(particles[d].rows(), particles[d].cols());
  }

  // evaluate one shape at a time and release its meshes, so that peak memory doesn't grow with the number of shapes
  for (int i = 0; i < shapes.size(); i++) {
    auto wrappers = shapes[i]->get_groomed_mesh_wrappers();
    for (int d = 0; d < num_domains; d++) {
      normals[d].col(i) = ParticleNormalEvaluation::compute_particle_normals(particles[d].col(i), wrappers[d]);
    }
    shapes[i]->reset_groomed_mesh();
  }

  std::vector<json> good_bad_angles;
  for (int d = 0; d < num_domains; d++) {
    auto angles = ParticleNormalEvaluation::evaluate_particle_normals(particles[d], normals[d]);

    // round angles to 2 decimal places
    for (auto& angle : angles) {
      angle = std::round(angle * 100.0) / 100.0;
    }

    good_bad_angles.push_back(angles);
  }
  json_object["good_bad_angles"] = good_bad_angles;
}

//---------------------------------------------------------------------------
static void write_offline_groups(json& json_object, ProjectHandle project, Analyze& analyze,
                                 boost::filesystem::path base) {
  auto group_names = project->get_group_names();

  std::vector<json> group_jsons;
  for (auto& group_name : group_names) {
    auto group_values = project->get_group_values(group_name);

    // iterate over all pairs of group values
    for (int i = 0; i < group_values.size(); i++) {
      for (int j = i + 1; j < group_values.size(); j++) {
        json group_json;
        group_json["name"] = group_name;
        group_json["group1"] = group_values[i];
        group_json["group2"] = group_values[j];
        analyze.set_group_selection(group_name, group_values[i], group_values[j]);

        std::vector<json> values;
        const int num_steps = 11;
        for (int k = 0; k < num_steps; k++) {
          json value;
          double ratio = k / (num_steps - 1.0);
          value["ratio"] = ratio;
          std::vector<std::string> json_meshes;
          std::vector<std::string> worlds;
          auto shape = analyze.get_group_shape(ratio);
          for (int d = 0; d < project->get_number_of_domains_per_subject(); d++) {
            std::string domain_id = std::to_string(d);
            auto meshes = shape->get_reconstructed_meshes(true);
            auto mesh = meshes.meshes()[d];
            auto name = "group_" + group_name + "_" + group_values[i] + "_" + group_values[j] + "_" +
                        std::to_string(k) + "_" + domain_id;
            std::string vtk_filename = name + ".vtk";
            auto filename = base / boost::filesystem::path(vtk_filename);
            Mesh(mesh->get_poly_data()).write(filename.string());
            json_meshes.push_back(vtk_filename);

            auto particle_filename = name + ".pts";
            worlds.push_back(particle_filename);
            filename = base / boost::filesystem::path(particle_filename);
            Particles::save_particles_file(filename.string(), shape->get_particles().get_world_particles(d));
          }
          value["meshes"] = json_meshes;
          value["particles"] = worlds;
          values.push_back(value);
        }
        group_json["values"] = values;
        group_jsons.push_back(group_json);
      }
    }
  }
  json_object["groups"] = group_jsons;
}

//---------------------------------------------------------------------------
Analyze::Analyze(ProjectHandle project) : project_(project), mesh_manager_(new MeshManager()) {
  SW_LOG("Analyze::Analyze");
  mesh_manager_->set_cache_enabled(false);

  // load data from the project
  update_shapes();

  // compute stats, and the mesh warper only when there are particles to warp
  if (compute_stats()) {
    initialize_mesh_warper();
  }
}

//---------------------------------------------------------------------------
void Analyze::run_offline_analysis(std::string outfile, float range, float steps) {
  TIME_SCOPE("Analyze::run_offline_analysis");
  SW_LOG("ShapeWorks Offline Analysis");
  if (!project_->get_particles_present()) {
    throw std::runtime_error("Project has not been optimized, please run optimize first");
  }

  auto base = boost::filesystem::path(outfile).parent_path();

  json j;

  int half_steps = (steps / 2.0);
  double increment = range / half_steps;

  // eigenvalues are in increasing order; use the largest get_num_modes() of them
  std::vector<double> eigen_vals;
  const int num_eigen_values = static_cast<int>(stats_.get_eigen_values().size());
  for (int i = num_eigen_values - 1; i >= num_eigen_values - get_num_modes(); i--) {
    eigen_vals.push_back(stats_.get_eigen_values()[i]);
  }
  double sum = std::accumulate(eigen_vals.begin(), eigen_vals.end(), 0.0);

  auto domain_names = project_->get_domain_names();
  int num_domains = domain_names.size();
  int num_modes = get_num_modes();
  j["number_of_modes"] = num_modes;
  SW_LOG("number of modes: {}", num_modes);
  j["domains"] = domain_names;

  // output mean shape
  auto mean_shape = get_mean_shape();
  auto meshes = mean_shape->get_reconstructed_meshes(true);
  std::vector<std::string> mean_meshes;
  std::vector<std::string> mean_particles;
  for (int d = 0; d < num_domains; d++) {
    std::string domain_id = std::to_string(d);
    auto mesh = meshes.meshes()[d];
    std::string vtk_filename = "mean_shape_" + domain_id + ".vtk";
    auto filename = base / boost::filesystem::path(vtk_filename);

    Mesh(mesh->get_poly_data()).write(filename.string());
    mean_meshes.push_back(vtk_filename);

    std::string particle_filename = "mean_shape_" + domain_id + ".pts";
    filename = base / boost::filesystem::path(particle_filename);
    auto local_particles = mean_shape->get_particles().get_local_particles(d);
    Particles::save_particles_file(filename.string(), local_particles);
    mean_particles.push_back(particle_filename);
  }
  json mean_meshes_item;
  mean_meshes_item["meshes"] = mean_meshes;
  mean_meshes_item["particle_files"] = mean_particles;
  j["mean"] = mean_meshes_item;

  // export modes
  std::vector<json> modes;
  for (int mode = 0; mode < num_modes; mode++) {
    unsigned int m = stats_.get_eigen_vectors().cols() - (mode + 1);
    json jmode;
    jmode["mode"] = mode + 1;
    double eigen_value = eigen_vals[mode];
    jmode["eigen_value"] = round(eigen_value);
    SW_LOG("eigen value [{}]: {}", mode, eigen_value);

    double cumulation = 0;
    for (size_t i = 0; i <= mode; ++i) {
      cumulation += eigen_vals[i];
    }

    double explained_variance = eigen_vals[mode] / sum * 100;
    double cumulative_explained_variance = cumulation / sum * 100;
    jmode["explained_variance"] = round(explained_variance);
    jmode["cumulative_explained_variance"] = round(cumulative_explained_variance);
    SW_LOG("explained_variance [{}]: {:.2f}", mode, explained_variance);
    SW_LOG("cumulative_explained_variance [{}]: {:.2f}", mode, cumulative_explained_variance);

    double lambda = sqrt(stats_.get_eigen_values()[m]);

    std::vector<json> jmodes;
    for (int i = 1; i <= half_steps; i++) {
      double pca_value = increment * i;
      std::string pca_string = QString::number(pca_value, 'g', 2).toStdString();

      auto process_value = [&](double pca_value_param, std::string prefix) {
        auto shape = get_mode_shape(mode, pca_value_param);
        auto mode_meshes = shape->get_reconstructed_meshes(true);

        json item;
        item["pca_value"] = round(pca_value_param);
        item["lambda"] = round(lambda * pca_value_param);

        std::vector<std::string> items;
        std::vector<std::string> worlds;
        for (int d = 0; d < num_domains; d++) {
          std::string domain_id = std::to_string(d);
          auto mesh = mode_meshes.meshes()[d];
          std::string name =
              "pca_mode_" + std::to_string(mode + 1) + "_domain_" + std::to_string(d) + "_" + prefix + "_" + pca_string;
          std::string vtk_filename = name + ".vtk";
          items.push_back(vtk_filename);

          auto filename = base / boost::filesystem::path(vtk_filename);
          Mesh(mesh->get_poly_data()).write(filename.string());

          auto particle_filename = name + ".pts";
          worlds.push_back(particle_filename);
          filename = base / boost::filesystem::path(particle_filename);
          Particles::save_particles_file(filename.string(), shape->get_particles().get_world_particles(d));
        }
        item["meshes"] = items;
        item["particles"] = worlds;
        jmodes.push_back(item);
      };

      process_value(-pca_value, "minus");
      process_value(pca_value, "plus");
    }
    jmode["pca_values"] = jmodes;
    modes.push_back(jmode);
  }

  j["eigen_vectors"] = get_eigen_vectors(&stats_);
  auto eigen_values = stats_.get_eigen_values();
  // round them
  for (auto& value : eigen_values) {
    value = round(value);
  }
  j["eigen_values"] = eigen_values;
  j["modes"] = modes;
  j["charts"] = create_charts(&stats_, max_evaluation_modes_);

  // the key is always written so that readers can rely on it, empty when the samples are skipped
  std::vector<json> shapes;
  for (int i = 0; write_reconstructed_samples_ && i < shapes_.size(); i++) {
    auto& s = shapes_[i];
    auto shape_meshes = s->get_reconstructed_meshes(true);
    std::vector<std::string> filenames;
    for (int d = 0; d < num_domains; d++) {
      auto mesh = shape_meshes.meshes()[d];
      std::string vtk_filename = "sample_" + std::to_string(i) + "_" + std::to_string(d) + ".vtk";
      auto filename = base / boost::filesystem::path(vtk_filename);
      Mesh(mesh->get_poly_data()).write(filename.string());
      filenames.push_back(vtk_filename);
    }
    shapes.push_back(filenames);
    // release the reconstruction so that only one is held at a time
    s->clear_reconstructed_mesh();
  }
  j["reconstructed_samples"] = shapes;

  write_offline_groups(j, project_, *this, base);

  write_good_bad_angles(j, project_, *this);

  std::ofstream file(outfile);
  if (!file.good()) {
    throw std::runtime_error("Unable to open " + outfile + " for writing");
  }
  file << j.dump(4);
}

//---------------------------------------------------------------------------
ShapeList Analyze::get_shapes() { return shapes_; }

//---------------------------------------------------------------------------
int Analyze::get_num_modes() {
  // There are at most min(N - 1, 3 x particles) modes; with more shapes than particle coordinates
  // there are fewer eigenvectors than shapes (#2703).
  if (!compute_stats()) {
    return 0;
  }
  const int available = static_cast<int>(stats_.get_eigen_values().size());
  return std::max(0, std::min(static_cast<int>(shapes_.size()) - 1, available));
}

//---------------------------------------------------------------------------
Particles Analyze::get_mean_shape_points() {
  SW_DEBUG("get_mean_shape_points");
  if (!compute_stats()) {
    return Particles();
  }

  return convert_from_combined(stats_.get_mean());
}

//---------------------------------------------------------------------------
ShapeHandle Analyze::get_mean_shape() {
  SW_DEBUG("get_mean_shape");
  auto shape_points = get_mean_shape_points();
  ShapeHandle shape = create_shape_from_points(shape_points);

  return shape;
}

//---------------------------------------------------------------------------
Particles Analyze::get_median_shape_points() {
  SW_DEBUG("get_median_shape_points");
  if (!compute_stats()) {
    return Particles();
  }

  int median = stats_.compute_median_shape(-32);  // -32 = median over all shapes (both groups)
  auto shapes = get_shapes();
  if (median < 0 || median >= static_cast<int>(shapes.size())) {
    SW_ERROR("Unable to compute median shape, stats returned an invalid median index");
    return Particles();
  }

  return shapes[median]->get_particles();
}

//---------------------------------------------------------------------------
ShapeHandle Analyze::get_median_shape() {
  SW_DEBUG("get_median_shape");
  auto shape_points = get_median_shape_points();
  return create_shape_from_points(shape_points);
}

//---------------------------------------------------------------------------
Particles Analyze::get_shape_points(int mode, double value) {
  if (!compute_stats() || stats_.get_eigen_vectors().size() <= 1) {
    return Particles();
  }
  const int num_modes = get_num_modes();
  if (num_modes < 1) {
    return Particles();
  }
  if (mode >= num_modes) {
    mode = num_modes - 1;
  }

  unsigned int m = stats_.get_eigen_vectors().cols() - (mode + 1);

  Eigen::VectorXd e = stats_.get_eigen_vectors().col(m);

  double lambda = sqrt(stats_.get_eigen_values()[m]);

  std::vector<double> vals;
  const int num_eigen_values = static_cast<int>(stats_.get_eigen_values().size());
  for (int i = num_eigen_values - 1; i >= num_eigen_values - num_modes; i--) {
    vals.push_back(stats_.get_eigen_values()[i]);
  }
  double sum = std::accumulate(vals.begin(), vals.end(), 0.0);
  double cumulation = 0;
  for (size_t i = 0; i < mode + 1; ++i) {
    cumulation += vals[i];
  }

  auto temp_shape = stats_.get_mean() + (e * (value * lambda));

  return convert_from_combined(temp_shape);
}

//---------------------------------------------------------------------------
ShapeHandle Analyze::get_mode_shape(int mode, double value) {
  return create_shape_from_points(get_shape_points(mode, value));
}

//---------------------------------------------------------------------------
ShapeHandle Analyze::create_shape_from_points(Particles points) {
  ShapeHandle shape = ShapeHandle(new Shape());
  shape->set_mesh_manager(mesh_manager_);
  shape->set_particles(points);
  shape->get_reconstructed_meshes();
  /// shape->set_reconstruction_transforms(reconstruction_transforms_);
  return shape;
}

//---------------------------------------------------------------------------
bool Analyze::update_shapes() {
  int num_subjects = project_->get_number_of_subjects();

  auto subjects = project_->get_subjects();

  SW_LOG("number of subjects: {}", num_subjects);

  auto domain_names = project_->get_domain_names();

  for (int i = 0; i < num_subjects; i++) {
    auto shape = std::make_shared<Shape>();
    shape->set_mesh_manager(mesh_manager_);
    shape->set_subject(subjects[i]);

    auto locals = subjects[i]->get_local_particle_filenames();
    auto worlds = subjects[i]->get_world_particle_filenames();
    auto landmark_files = subjects[i]->get_landmarks_filenames();
    auto constraints_files = subjects[i]->get_constraints_filenames();

    if (!shape->import_local_point_files(locals)) {
      return false;
    }
    if (!shape->import_global_point_files(worlds)) {
      return false;
    }
    if (!shape->import_landmarks_files(landmark_files)) {
      return false;
    }
    if (!shape->import_constraints(constraints_files)) {
      return false;
    }

    // add to landmark definitions if landmark files contain more landmarks than the project definitions
    auto landmarks = shape->landmarks();
    for (int row = 0; row < landmarks.rows(); row++) {
      int domain_id = landmarks(row, 0);
      int point_id = landmarks(row, 1);
      auto landmark_definitions = project_->get_landmarks(domain_id);
      while (point_id >= landmark_definitions.size()) {
        project_->new_landmark(domain_id);
        landmark_definitions = project_->get_landmarks(domain_id);
      }
    }

    // set reference domain
    auto transform = shape->get_groomed_transform(domain_names.size());
    shape->set_particle_transform(transform);
    shape->set_alignment_type(AlignmentType::Global);

    shapes_.push_back(shape);
  }

  // Compute mean groomed centroid per domain across all shapes.
  // Only applies when grooming alignment was NOT performed (pre-aligned data).
  // This restores world-space positioning after Procrustes centers everything to the origin.
  GroomParameters groom_params(project_);
  bool has_grooming_alignment = groom_params.get_alignment_enabled() && !groom_params.get_skip_grooming();
  if (!has_grooming_alignment) {
    unsigned int num_domains = domain_names.size();
    std::vector<Eigen::Vector3d> centroid_sum(num_domains, Eigen::Vector3d::Zero());
    int centroid_count = 0;
    for (auto& shape : shapes_) {
      auto centroids = shape->get_groomed_centroids();
      // release the groomed meshes loaded for the centroid, so they aren't all held at once
      shape->reset_groomed_mesh();
      for (unsigned int d = 0; d < num_domains && d < centroids.size(); d++) {
        centroid_sum[d] += centroids[d];
      }
      centroid_count++;
    }
    if (centroid_count > 0) {
      std::vector<Eigen::Vector3d> mean_centroids(num_domains);
      for (unsigned int d = 0; d < num_domains; d++) {
        mean_centroids[d] = centroid_sum[d] / centroid_count;
      }
      for (auto& shape : shapes_) {
        shape->set_groomed_centroids(mean_centroids);
      }
    }
  }

  SW_DEBUG("Successfully loaded shapes");

  return true;
}

//---------------------------------------------------------------------------
bool Analyze::compute_stats() {
  TIME_SCOPE("Analyze::compute_stats");
  if (stats_ready_) {
    return true;
  }

  SW_LOG("Computing stats...");

  std::vector<Eigen::VectorXd> points;
  std::vector<int> group_ids;

  bool groups_enabled = selected_group_ != "";

  group1_list_.clear();
  group2_list_.clear();

  SW_LOG("number of shapes: {}", shapes_.size());
  for (auto& shape : shapes_) {
    SW_LOG("shape: {}", shape->get_subject()->get_display_name());
    if (groups_enabled) {
      auto value = shape->get_subject()->get_group_value(selected_group_);
      if (value == group1_) {
        points.push_back(shape->get_global_correspondence_points());
        group_ids.push_back(1);
        group1_list_.push_back(shape);
      } else if (value == group2_) {
        points.push_back(shape->get_global_correspondence_points());
        group_ids.push_back(2);
        group2_list_.push_back(shape);
      } else {
        // we don't include this shape in the analysis since it is in neither selected group
        // we only do pairs for this analysis
      }
    } else {
      points.push_back(shape->get_global_correspondence_points());
      group_ids.push_back(1);
    }
  }

  if (points.empty()) {
    SW_WARN("No points");
    return false;
  }

  // consistency check
  size_t point_size = points[0].size();
  for (auto&& p : points) {
    if (p.size() != point_size) {
      SW_ERROR("Inconsistency in data, particle files must contain the same number of points");
      return false;
    }
  }

  if (point_size == 0) {
    SW_WARN("No particles");
    return false;
  }

  stats_.import_points(points, group_ids);
  stats_.compute_modes();

  stats_ready_ = true;
  SW_LOG("Computed stats successfully");
  return true;
}

//---------------------------------------------------------------------------
Particles Analyze::convert_from_combined(const Eigen::VectorXd& points) {
  Particles particles;
  if (shapes_.empty()) {
    return particles;
  }
  auto base = shapes_[0]->get_particles();

  auto worlds = base.get_world_particles();
  int idx = 0;
  for (int d = 0; d < worlds.size(); d++) {
    Eigen::VectorXd new_world(worlds[d].size());
    for (int i = 0; i < worlds[d].size(); i++) {
      new_world[i] = points[idx++];
    }
    particles.set_world_particles(d, new_world);
    particles.set_local_particles(d, new_world);
  }

  return particles;
}

//---------------------------------------------------------------------------
void Analyze::initialize_mesh_warper() {
  int median = stats_.compute_median_shape(-32);  //-32 = both groups

  if (median < 0 || median >= get_shapes().size()) {
    SW_ERROR("Unable to set reference mesh, stats returned invalid median index");
    return;
  }
  std::shared_ptr<Shape> median_shape = get_shapes()[median];

  auto mesh_group = median_shape->get_groomed_meshes(true);

  if (!mesh_group.valid()) {
    SW_ERROR("Unable to set reference mesh, groomed mesh is unavailable");
    return;
  }
  auto meshes = mesh_group.meshes();
  for (int i = 0; i < mesh_group.meshes().size(); i++) {
    Eigen::VectorXd particles = median_shape->get_particles().get_local_particles(i);
    Eigen::MatrixXd points = Eigen::Map<const Eigen::VectorXd>((double*)particles.data(), particles.size());
    points.resize(3, points.size() / 3);
    points.transposeInPlace();

    auto poly_data = meshes[i]->get_poly_data();
    Mesh mesh(poly_data);
    median_shape->get_constraints(i).clipMesh(mesh);

    mesh_manager_->get_mesh_warper(i)->set_reference_mesh(mesh.getVTKMesh(), points);
  }
}

//---------------------------------------------------------------------------
int Analyze::get_num_subjects() { return shapes_.size(); }

//---------------------------------------------------------------------------
Eigen::VectorXd Analyze::get_subject_features(int subject, std::string feature_name) {
  if (subject >= shapes_.size()) {
    return Eigen::VectorXd();
  }

  auto shape = shapes_[subject];
  auto particles = shape->get_particles();
  auto points = particles.get_world_points(0);

  auto reconstructed_meshes = shape->get_reconstructed_meshes(true);

  shape->load_feature(DisplayMode::Reconstructed, feature_name);
  return shape->get_point_features(feature_name);
}

//---------------------------------------------------------------------------
int Analyze::get_num_particles() {
  if (shapes_.empty()) {
    return 0;
  }
  auto particles = shapes_[0]->get_particles();
  return particles.get_combined_local_particles().size() / 3;
}

//---------------------------------------------------------------------------
void Analyze::set_group_selection(std::string group_name, std::string group1, std::string group2) {
  selected_group_ = group_name;
  group1_ = group1;
  group2_ = group2;
  stats_ready_ = false;
  compute_stats();
}

//---------------------------------------------------------------------------
ParticleSystemEvaluation Analyze::get_local_particle_system(int domain) {
  Eigen::MatrixXd matrix;
  int num_shapes = shapes_.size();
  int num_total_particles = get_num_particles();
  if (num_shapes == 0 || num_total_particles == 0) {
    return ParticleSystemEvaluation{matrix};
  }

  int num_particles_domain = shapes_[0]->get_particles().get_local_particles(domain).size() / 3;
  matrix.resize(num_particles_domain * 3, num_shapes);

  for (int i = 0; i < num_shapes; i++) {
    auto particles = shapes_[i]->get_particles().get_local_particles(domain);
    for (int j = 0; j < num_particles_domain; j++) {
      matrix(j * 3 + 0, i) = particles[j * 3 + 0];
      matrix(j * 3 + 1, i) = particles[j * 3 + 1];
      matrix(j * 3 + 2, i) = particles[j * 3 + 2];
    }
  }

  return ParticleSystemEvaluation{matrix};
}

//---------------------------------------------------------------------------
Particles Analyze::get_group_shape_particles(double ratio) {
  if (!compute_stats()) {
    return Particles();
  }

  auto particles = stats_.get_group1_mean() + (stats_.get_group_difference() * ratio);

  return convert_from_combined(particles);
}
//---------------------------------------------------------------------------
ShapeHandle Analyze::get_group_shape(double ratio) {
  auto shape_points = get_group_shape_particles(ratio);
  ShapeHandle shape = create_shape_from_points(shape_points);
  return shape;
}

}  // namespace shapeworks
