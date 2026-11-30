
#include <Project/DeepSSMParameters.h>
#include <Project/Project.h>

#include "Testing.h"

using namespace shapeworks;

//---------------------------------------------------------------------------
static void compare_projects(ProjectHandle p1, ProjectHandle p2) {
  ASSERT_EQ(p1->get_subjects().size(), p2->get_subjects().size());
  for (int i = 0; i < p1->get_subjects().size(); i++) {
    auto s1 = p1->get_subjects()[i];
    auto s2 = p2->get_subjects()[i];
    EXPECT_EQ(s1->get_original_filenames(), s2->get_original_filenames());
    EXPECT_EQ(s1->get_groomed_filenames(), s2->get_groomed_filenames());
    EXPECT_EQ(s1->get_landmarks_filenames(), s2->get_landmarks_filenames());
    EXPECT_EQ(s1->get_local_particle_filenames(), s2->get_local_particle_filenames());
    EXPECT_EQ(s1->get_world_particle_filenames(), s2->get_world_particle_filenames());
    EXPECT_EQ(s1->get_constraints_filenames(), s2->get_constraints_filenames());
    EXPECT_EQ(s1->get_number_of_domains(), s2->get_number_of_domains());
    EXPECT_EQ(s1->get_feature_filenames(), s2->get_feature_filenames());

    EXPECT_EQ(s1->get_groomed_transforms(), s2->get_groomed_transforms());
    EXPECT_EQ(s1->get_procrustes_transforms(), s2->get_procrustes_transforms());
    EXPECT_EQ(s1->get_group_values(), s2->get_group_values());

    EXPECT_EQ(s1->get_extra_values(), s2->get_extra_values());
    EXPECT_EQ(s1->get_table_values(), s2->get_table_values());
    EXPECT_EQ(s1->get_display_name(), s2->get_display_name());
  }

  for (auto params : {Parameters::OPTIMIZE_PARAMS, Parameters::GROOM_PARAMS, Parameters::ANALYSIS_PARAMS,
                      Parameters::DEEPSSM_PARAMS, Parameters::PROJECT_PARAMS, Parameters::STUDIO_PARAMS}) {
    EXPECT_EQ(p1->get_parameters(params).get_map(), p2->get_parameters(params).get_map());
  }
}

//---------------------------------------------------------------------------
TEST(ProjectTests, conversion_to_json_test) {
  TestUtils::Instance().prep_temp(std::string(TEST_DATA_DIR) + "/project", "project_convert_to_json_test");

  ProjectHandle project = std::make_shared<Project>();
  project->load("excel_read.xlsx");
  project->save("json_write.swproj");

  ProjectHandle project_compare1 = std::make_shared<Project>();
  project_compare1->load("excel_read.xlsx");
  ProjectHandle project_compare2 = std::make_shared<Project>();
  project_compare2->load("json_write.swproj");

  compare_projects(project_compare1, project_compare2);
}

//---------------------------------------------------------------------------
// #1985: columns that are blank for every subject (e.g. an orphan "world_particles_ghost"
// header left over from a copy/pasted spreadsheet) should be ignored, not turned into a
// phantom domain or a blank file read.
TEST(ProjectTests, ignore_blank_columns_test) {
  TestUtils::Instance().prep_temp(std::string(TEST_DATA_DIR) + "/project", "project_ignore_blank_columns_test");

  ProjectHandle project = std::make_shared<Project>();
  project->load("ignore_blank_columns.swproj");

  // the all-blank "ghost" domain should be dropped, leaving only the real domains
  auto domain_names = project->get_domain_names();
  ASSERT_EQ(domain_names.size(), 2);
  EXPECT_EQ(domain_names[0], "femur");
  EXPECT_EQ(domain_names[1], "pelvis");

  auto subjects = project->get_subjects();
  ASSERT_EQ(subjects.size(), 2);
  for (auto& subject : subjects) {
    EXPECT_EQ(subject->get_number_of_domains(), 2);

    // no blank filenames should be produced from the ghost columns
    EXPECT_EQ(subject->get_original_filenames().size(), 2);
    EXPECT_EQ(subject->get_groomed_filenames().size(), 2);
    EXPECT_EQ(subject->get_local_particle_filenames().size(), 2);
    ASSERT_EQ(subject->get_world_particle_filenames().size(), 2);
    for (const auto& filename : subject->get_world_particle_filenames()) {
      EXPECT_FALSE(filename.empty());
    }

    // the all-blank extra column should be ignored
    EXPECT_EQ(subject->get_extra_values().count("custom_blank"), 0u);
    // the populated group column is preserved
    EXPECT_EQ(subject->get_group_values().count("side"), 1u);
  }
}

//---------------------------------------------------------------------------
// #2455: after a failed/aborted optimization, the project should not be left referencing
// particle files that were never written. clear_particle_filenames() clears them for
// non-fixed subjects (fixed subjects keep their pre-existing input particles).
TEST(ProjectTests, clear_particle_filenames_test) {
  TestUtils::Instance().prep_temp(std::string(TEST_DATA_DIR) + "/project", "project_clear_particle_filenames_test");

  ProjectHandle project = std::make_shared<Project>();
  project->load("json_read.swproj");

  auto& subjects = project->get_subjects();
  ASSERT_GE(subjects.size(), 2);

  // mark the first subject fixed; its particles are pre-existing inputs and must be kept
  subjects[0]->set_fixed(true);
  ASSERT_FALSE(subjects[1]->get_world_particle_filenames().empty());

  project->clear_particle_filenames();

  // the fixed subject keeps its particle filenames
  EXPECT_FALSE(subjects[0]->get_local_particle_filenames().empty());
  EXPECT_FALSE(subjects[0]->get_world_particle_filenames().empty());

  // non-fixed subjects are cleared
  for (size_t i = 1; i < subjects.size(); i++) {
    EXPECT_TRUE(subjects[i]->get_local_particle_filenames().empty());
    EXPECT_TRUE(subjects[i]->get_world_particle_filenames().empty());
  }

  // and a saved+reloaded project no longer references the missing particle files
  project->save("cleared.swproj");
  ProjectHandle reloaded = std::make_shared<Project>();
  reloaded->load("cleared.swproj");
  auto reloaded_subjects = reloaded->get_subjects();
  ASSERT_EQ(reloaded_subjects.size(), subjects.size());
  for (size_t i = 1; i < reloaded_subjects.size(); i++) {
    EXPECT_TRUE(reloaded_subjects[i]->get_local_particle_filenames().empty());
    EXPECT_TRUE(reloaded_subjects[i]->get_world_particle_filenames().empty());
  }
}

//---------------------------------------------------------------------------
TEST(ProjectTests, conversion_to_excel_test) {
  TestUtils::Instance().prep_temp(std::string(TEST_DATA_DIR) + "/project", "project_convert_to_excel_test");

  ProjectHandle project = std::make_shared<Project>();
  project->load("json_read.swproj");
  project->save("excel_write.xlsx");

  ProjectHandle project_compare1 = std::make_shared<Project>();
  project_compare1->load("json_read.swproj");
  ProjectHandle project_compare2 = std::make_shared<Project>();
  project_compare2->load("excel_write.xlsx");

  compare_projects(project_compare1, project_compare2);
}

//---------------------------------------------------------------------------
TEST(ProjectTests, deepssm_parameters_test) {
  auto project = std::make_shared<Project>();
  DeepSSMParameters params(project);

  // defaults on an empty project
  EXPECT_DOUBLE_EQ(params.get_training_split(), 60);
  EXPECT_DOUBLE_EQ(params.get_validation_split(), 20);
  EXPECT_DOUBLE_EQ(params.get_testing_split(), 20);
  EXPECT_EQ(params.get_aug_num_samples(), 3);
  EXPECT_EQ(params.get_aug_num_dims(), 3);
  EXPECT_DOUBLE_EQ(params.get_aug_percent_variability(), 0.95);
  EXPECT_EQ(params.get_aug_sampler_type(), DeepSSMParameters::DEEPSSM_SAMPLER_GAUSSIAN_C);
  EXPECT_EQ(params.get_training_epochs(), 100);
  EXPECT_DOUBLE_EQ(params.get_training_learning_rate(), 0.001);
  EXPECT_TRUE(params.get_training_decay_learning_rate());
  EXPECT_TRUE(params.get_training_fine_tuning());
  EXPECT_EQ(params.get_training_num_dims(), 0);
  EXPECT_EQ(params.get_training_batch_size(), 8);
  EXPECT_EQ(params.get_loss_function(), "MSE");
  EXPECT_EQ(params.get_spacing(), std::vector<double>({1, 1, 1}));
  EXPECT_FALSE(params.get_prep_step_complete());
  EXPECT_EQ(params.get_prep_stage(), 0);
  EXPECT_FALSE(params.get_tl_net_enabled());
  EXPECT_TRUE(params.get_mask_registration());
  EXPECT_DOUBLE_EQ(params.get_focal_threshold(), 3.0);
  EXPECT_FALSE(params.get_compact_network());
  EXPECT_FALSE(params.get_intensity_augmentation());

  // set non-default values, save, and read back through a fresh instance
  params.set_training_split(70);
  params.set_validation_split(15);
  params.set_testing_split(15);
  params.set_aug_num_samples(50);
  params.set_aug_num_dims(6);
  params.set_aug_percent_variability(0.8);
  params.set_aug_sampler_type(DeepSSMParameters::DEEPSSM_SAMPLER_KDE_C);
  params.set_training_num_dims(4);
  params.set_training_epochs(12);
  params.set_training_learning_rate(0.01);
  params.set_training_decay_learning_rate(false);
  params.set_training_fine_tuning(false);
  params.set_training_fine_tuning_epochs(9);
  params.set_training_fine_tuning_learning_rate(0.002);
  params.set_training_batch_size(2);
  params.set_prep_step_complete(true);
  params.set_prep_stage(3);
  params.set_aug_step_complete(true);
  params.set_aug_message("aug done");
  params.set_training_step_complete(true);
  params.set_training_message("train done");
  params.set_spacing({0.5, 0.5, 2.0});
  params.set_loss_function("Focal");
  params.set_tl_net_enabled(true);
  params.set_tl_net_ae_epochs(11);
  params.set_tl_net_tf_epochs(12);
  params.set_tl_net_joint_epochs(13);
  params.set_tl_net_alpha(0.5);
  params.set_tl_net_a_ae(1.5);
  params.set_tl_net_c_ae(2.5);
  params.set_tl_net_a_lat(3.5);
  params.set_tl_net_c_lat(4.5);
  params.set_mask_registration(false);
  params.set_focal_threshold(1.25);
  params.set_compact_network(true);
  params.set_dropout(0.3);
  params.set_weight_decay(0.0001);
  params.set_intensity_augmentation(true);
  params.set_intensity_scale(0.2);
  params.set_intensity_shift(0.3);
  params.set_intensity_noise(0.4);
  params.set_intensity_gamma(0.5);
  params.set_intensity_blur(0.6);
  params.save_to_project();

  DeepSSMParameters loaded(project);
  EXPECT_DOUBLE_EQ(loaded.get_training_split(), 70);
  EXPECT_DOUBLE_EQ(loaded.get_validation_split(), 15);
  EXPECT_DOUBLE_EQ(loaded.get_testing_split(), 15);
  EXPECT_EQ(loaded.get_aug_num_samples(), 50);
  EXPECT_EQ(loaded.get_aug_num_dims(), 6);
  EXPECT_DOUBLE_EQ(loaded.get_aug_percent_variability(), 0.8);
  EXPECT_EQ(loaded.get_aug_sampler_type(), DeepSSMParameters::DEEPSSM_SAMPLER_KDE_C);
  EXPECT_EQ(loaded.get_training_num_dims(), 4);
  EXPECT_EQ(loaded.get_training_epochs(), 12);
  EXPECT_DOUBLE_EQ(loaded.get_training_learning_rate(), 0.01);
  EXPECT_FALSE(loaded.get_training_decay_learning_rate());
  EXPECT_FALSE(loaded.get_training_fine_tuning());
  EXPECT_EQ(loaded.get_training_fine_tuning_epochs(), 9);
  EXPECT_DOUBLE_EQ(loaded.get_training_fine_tuning_learning_rate(), 0.002);
  EXPECT_EQ(loaded.get_training_batch_size(), 2);
  EXPECT_TRUE(loaded.get_prep_step_complete());
  EXPECT_EQ(loaded.get_prep_stage(), 3);
  EXPECT_TRUE(loaded.get_aug_step_complete());
  EXPECT_EQ(loaded.get_aug_message(), "aug done");
  EXPECT_TRUE(loaded.get_training_step_complete());
  EXPECT_EQ(loaded.get_training_message(), "train done");
  EXPECT_EQ(loaded.get_spacing(), std::vector<double>({0.5, 0.5, 2.0}));
  EXPECT_EQ(loaded.get_loss_function(), "Focal");
  EXPECT_TRUE(loaded.get_tl_net_enabled());
  EXPECT_EQ(loaded.get_tl_net_ae_epochs(), 11);
  EXPECT_EQ(loaded.get_tl_net_tf_epochs(), 12);
  EXPECT_EQ(loaded.get_tl_net_joint_epochs(), 13);
  EXPECT_DOUBLE_EQ(loaded.get_tl_net_alpha(), 0.5);
  EXPECT_DOUBLE_EQ(loaded.get_tl_net_a_ae(), 1.5);
  EXPECT_DOUBLE_EQ(loaded.get_tl_net_c_ae(), 2.5);
  EXPECT_DOUBLE_EQ(loaded.get_tl_net_a_lat(), 3.5);
  EXPECT_DOUBLE_EQ(loaded.get_tl_net_c_lat(), 4.5);
  EXPECT_FALSE(loaded.get_mask_registration());
  EXPECT_DOUBLE_EQ(loaded.get_focal_threshold(), 1.25);
  EXPECT_TRUE(loaded.get_compact_network());
  EXPECT_DOUBLE_EQ(loaded.get_dropout(), 0.3);
  EXPECT_DOUBLE_EQ(loaded.get_weight_decay(), 0.0001);
  EXPECT_TRUE(loaded.get_intensity_augmentation());
  EXPECT_DOUBLE_EQ(loaded.get_intensity_scale(), 0.2);
  EXPECT_DOUBLE_EQ(loaded.get_intensity_shift(), 0.3);
  EXPECT_DOUBLE_EQ(loaded.get_intensity_noise(), 0.4);
  EXPECT_DOUBLE_EQ(loaded.get_intensity_gamma(), 0.5);
  EXPECT_DOUBLE_EQ(loaded.get_intensity_blur(), 0.6);

  // a malformed spacing falls back to the default
  loaded.set_spacing({2.0});
  EXPECT_EQ(loaded.get_spacing(), std::vector<double>({1, 1, 1}));
  loaded.set_spacing({0.5, 0.5, 2.0});

  // each restore group resets only its own settings
  loaded.restore_augmentation_defaults();
  EXPECT_EQ(loaded.get_aug_num_samples(), 3);
  EXPECT_EQ(loaded.get_aug_sampler_type(), DeepSSMParameters::DEEPSSM_SAMPLER_GAUSSIAN_C);
  EXPECT_DOUBLE_EQ(loaded.get_training_split(), 70);
  EXPECT_EQ(loaded.get_training_epochs(), 12);

  loaded.restore_split_defaults();
  EXPECT_DOUBLE_EQ(loaded.get_training_split(), 60);
  EXPECT_DOUBLE_EQ(loaded.get_validation_split(), 20);
  EXPECT_DOUBLE_EQ(loaded.get_testing_split(), 20);
  EXPECT_DOUBLE_EQ(loaded.get_aug_percent_variability(), 0.95);
  EXPECT_EQ(loaded.get_spacing(), std::vector<double>({1, 1, 1}));
  EXPECT_TRUE(loaded.get_mask_registration());
  EXPECT_EQ(loaded.get_training_epochs(), 12);

  loaded.restore_training_defaults();
  EXPECT_EQ(loaded.get_training_epochs(), 100);
  EXPECT_DOUBLE_EQ(loaded.get_training_learning_rate(), 0.001);
  EXPECT_EQ(loaded.get_training_batch_size(), 8);
  EXPECT_EQ(loaded.get_loss_function(), "MSE");
  EXPECT_FALSE(loaded.get_tl_net_enabled());
  EXPECT_DOUBLE_EQ(loaded.get_tl_net_c_lat(), 6.3);
  EXPECT_DOUBLE_EQ(loaded.get_focal_threshold(), 3.0);
  EXPECT_FALSE(loaded.get_compact_network());
  EXPECT_DOUBLE_EQ(loaded.get_dropout(), 0.0);
  EXPECT_FALSE(loaded.get_intensity_augmentation());
  EXPECT_DOUBLE_EQ(loaded.get_intensity_noise(), 0.05);
  // workflow state is not a training setting
  EXPECT_TRUE(loaded.get_prep_step_complete());

  loaded.restore_defaults();
  EXPECT_FALSE(loaded.get_prep_step_complete());
  EXPECT_EQ(loaded.get_aug_message(), "");
}

//---------------------------------------------------------------------------
TEST(ProjectTests, deepssm_compact_network_test) {
  auto project = std::make_shared<Project>();

  // an explicit pooling grid from the project file counts as compact and is preserved
  Parameters raw;
  raw.set("train_encoder_pool_size", "2,2,2");
  project->set_parameters(Parameters::DEEPSSM_PARAMS, raw);

  DeepSSMParameters params(project);
  EXPECT_TRUE(params.get_compact_network());
  params.set_compact_network(true);
  params.save_to_project();
  EXPECT_EQ(std::string(project->get_parameters(Parameters::DEEPSSM_PARAMS).get("train_encoder_pool_size", "")),
            "2,2,2");

  // turning it off removes the key; turning it back on picks the automatic grid
  params.set_compact_network(false);
  EXPECT_FALSE(params.get_compact_network());
  params.set_compact_network(true);
  params.save_to_project();
  EXPECT_EQ(std::string(project->get_parameters(Parameters::DEEPSSM_PARAMS).get("train_encoder_pool_size", "")),
            "auto");
}
