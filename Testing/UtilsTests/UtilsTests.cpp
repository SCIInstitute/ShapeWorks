#include "Testing.h"

#include "EigenUtils.h"
#include "MemoryMonitor.h"

#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

using namespace shapeworks;

TEST(UtilsTests, itkToEigen)
{
  Matrix33 itk_mat;
  itk_mat.Fill(2);
  itk_mat(0,0) = 0;
  itk_mat(0,2) = 9;
  itk_mat(2,2) = 5;
  itk_mat(2,0) = 0;
  auto eigen_mat = itkToEigen(itk_mat);

  Eigen::Matrix<double, 3, 3, Eigen::RowMajor> ground_truth;
  ground_truth << 0, 2, 9,
                  2, 2, 2,
                  0, 2, 5;

  ASSERT_TRUE(eigen_mat == ground_truth);
}

TEST(UtilsTests, eigenToItk)
{
  Eigen::Matrix<double, 3, 3, Eigen::RowMajor> eigen_mat;
  eigen_mat << 0, 2, 9,
               2, 2, 2,
               0, 2, 5;
  Matrix33 itk_mat = eigenToItk(eigen_mat);

  Matrix33 ground_truth;
  ground_truth.Fill(2);
  ground_truth(0,0) = 0;
  ground_truth(0,2) = 9;
  ground_truth(2,2) = 5;
  ground_truth(2,0) = 0;

  ASSERT_TRUE(itk_mat == ground_truth);
}

TEST(UtilsTests, wrapDataWithEigen)
{
  std::vector<unsigned> data{
    0, 2, 9,
    2, 2, 2,
    0, 2, 5};
  auto eigen_mat = wrapDataWithEigen<3, 3>(data.data());

  Eigen::Matrix<unsigned, 3, 3, Eigen::RowMajor> ground_truth;
  ground_truth << 0, 2, 9,
                  2, 2, 2,
                  0, 2, 5;

  ASSERT_TRUE(eigen_mat == ground_truth);
}

TEST(UtilsTests, wrapDataWithItk)
{
  std::vector<float> data{
    0, 2, 9,
    2, 2, 2,
    0, 2, 5};
  auto itk_mat = wrapDataWithItk<3, 3>(data.data());

  itk::Matrix<float, 3, 3> ground_truth;
  ground_truth.Fill(2);
  ground_truth(0,0) = 0;
  ground_truth(0,2) = 9;
  ground_truth(2,2) = 5;
  ground_truth(2,0) = 0;

  ASSERT_TRUE(itk_mat == ground_truth);
}

TEST(UtilsTests, itkTransformToEigen)
{
  AffineTransformPtr xform(AffineTransform::New());
  auto p = itk::Array<double>(12);
  for (size_t i=0; i<p.size(); i++) p[i] = i*0.1;
  xform->SetParameters(p);

  auto eigen_mat = itkTransformToEigen(xform);

  // the matrix
  for (size_t i=0; i<3; i++)
    for (size_t j=0; j<3; j++)
      ASSERT_TRUE(eigen_mat(i, j) == p[i*3+j]);
  // the transform
  for (size_t j=0; j<3; j++)
    ASSERT_TRUE(eigen_mat(3, j) == p[3*3+j]);
}

TEST(UtilsTests, eigen44ToItkTransform)
{
  Eigen::Matrix<double, 4, 4, Eigen::ColMajor> eigen_mat;
  eigen_mat <<
    0, 8, 9, 0,
    1, 7, 2, 0,
    0, 4, 5, 0,
    96.6, 3.14, 42.2, 1;

  auto xform = eigen44ToItkTransform(eigen_mat);
  auto p = xform->GetParameters();
  ASSERT_TRUE(p.size() == 12);
  // the matrix
  for (size_t i=0; i<3; i++)
    for (size_t j=0; j<3; j++)
      ASSERT_TRUE(eigen_mat(i, j) == p[i*3+j]);
  // the transform
  for (size_t j=0; j<3; j++)
    ASSERT_TRUE(eigen_mat(3, j) == p[3*3+j]);
}

TEST(UtilsTests, memoryQueries)
{
  auto system = MemoryMonitor::get_system_memory();
  ASSERT_GT(system.total_physical, 0u);
  ASSERT_GT(system.available_physical, 0u);
  ASSERT_LE(system.available_physical, system.total_physical);
  ASSERT_GT(system.allocatable, 0u);

  // touch 256 MB and check this process' memory grows to cover it
  uint64_t before = MemoryMonitor::get_process_memory();
  ASSERT_GT(before, 0u);
  std::vector<char> block(256ull * 1024 * 1024, 1);
  uint64_t after = MemoryMonitor::get_process_memory();
  ASSERT_GT(after, before + 200ull * 1024 * 1024);
  ASSERT_EQ(block[block.size() - 1], 1);
}

TEST(UtilsTests, memoryLimit)
{
  int original = MemoryMonitor::get_memory_limit_percent();

  MemoryMonitor::set_memory_limit_percent(50);
  ASSERT_EQ(MemoryMonitor::get_memory_limit(), MemoryMonitor::get_total_physical_memory() / 100 * 50);

  MemoryMonitor::set_memory_limit_percent(1);
  uint64_t one_percent = MemoryMonitor::get_memory_limit();
  std::vector<char> block(one_percent + 64ull * 1024 * 1024, 1);
  ASSERT_TRUE(MemoryMonitor::is_over_limit());

  MemoryMonitor::set_memory_limit_percent(200);  // clamped
  ASSERT_EQ(MemoryMonitor::get_memory_limit_percent(), 100);
  ASSERT_FALSE(MemoryMonitor::is_over_limit());

  MemoryMonitor::set_memory_limit_percent(original);
}

TEST(UtilsTests, memoryMonitorScope)
{
  // the monitor thread starts and stops cleanly, and has nothing to report on a healthy system
  std::atomic<bool> called = false;
  {
    MemoryMonitor monitor("testing", [&] { called = true; });
    std::this_thread::sleep_for(std::chrono::milliseconds(600));
    ASSERT_FALSE(monitor.ran_out_of_memory());
  }
  ASSERT_FALSE(called);
  ASSERT_NE(MemoryMonitor::out_of_memory_message("grooming").find("ran out of memory while grooming"),
            std::string::npos);
  ASSERT_TRUE(MemoryMonitor::is_allocation_failure_message("vtkAOSDataArrayTemplate: Unable to allocate 123 elements"));
  ASSERT_FALSE(MemoryMonitor::is_allocation_failure_message("Could not read file"));
}

TEST(UtilsTests, memoryReleasers)
{
  // a registered releaser is asked to give memory back until the process is under the target
  std::vector<char> cache(256ull * 1024 * 1024, 1);
  uint64_t asked = 0;
  int id = MemoryMonitor::add_memory_releaser([&](uint64_t amount) {
    asked = amount;
    std::vector<char>().swap(cache);
  });

  MemoryMonitor::release_memory_to(0);
  ASSERT_GT(asked, 0u);
  ASSERT_TRUE(cache.empty());

  // nothing is asked once under the target, or after the releaser is removed
  asked = 0;
  MemoryMonitor::release_memory_to(UINT64_MAX);
  ASSERT_EQ(asked, 0u);
  MemoryMonitor::remove_memory_releaser(id);
  MemoryMonitor::release_memory_to(0);
  ASSERT_EQ(asked, 0u);
}
