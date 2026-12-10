#include <Logging.h>
#include <MemoryMonitor.h>
#include <MeshCache.h>
#include <vtkPolyData.h>

#include <algorithm>

namespace shapeworks {

//-----------------------------------------------------------------------------
MeshCache::MeshCache() {
  current_memory_size_ = 0;
  // cached meshes are the cheapest memory to give back when ShapeWorks reaches its memory limit
  releaser_id_ = MemoryMonitor::add_memory_releaser([this](uint64_t amount) {
    QMutexLocker locker(&mutex_);
    evict(amount);
  });
}

//-----------------------------------------------------------------------------
MeshCache::~MeshCache() { MemoryMonitor::remove_memory_releaser(releaser_id_); }

//-----------------------------------------------------------------------------
MeshHandle MeshCache::get_mesh(const MeshWorkItem& shape) {
  QMutexLocker locker(&mutex_);

  if (!cache_enabled_) {
    return nullptr;
  }

  // search the cache for this shape
  CacheMap::iterator it = mesh_cache_.find(shape);
  if (it == mesh_cache_.end()) {
    return nullptr;
  }

  // mark as most recently used
  auto list_it = std::find(cache_list_.begin(), cache_list_.end(), shape);
  if (list_it != cache_list_.end()) {
    cache_list_.splice(cache_list_.begin(), cache_list_, list_it);
  }

  return it->second;
}

//-----------------------------------------------------------------------------
void MeshCache::insert_mesh(const MeshWorkItem& item, MeshHandle mesh) {
  if (!cache_enabled_) {
    return;
  }

  QMutexLocker locker(&mutex_);

  MeshWorkItem entry = item;
  if (entry.memory_size == 0 && mesh->get_poly_data()) {
    // compute the memory size of this shape
    size_t shape_size = item.points.size() * sizeof(double);
    size_t mesh_size = mesh->get_poly_data()->GetActualMemorySize() * 1024;  // given in kb
    entry.memory_size = (shape_size * 2) + mesh_size;
  }

  // replacing an existing entry
  auto existing = std::find(cache_list_.begin(), cache_list_.end(), entry);
  if (existing != cache_list_.end()) {
    current_memory_size_ -= std::min(current_memory_size_, existing->memory_size);
    cache_list_.erase(existing);
    mesh_cache_.erase(entry);
  }

  free_space_for_amount(entry.memory_size);

  mesh_cache_[entry] = mesh;
  current_memory_size_ += entry.memory_size;

  // most recently used at the front
  cache_list_.push_front(entry);
}

//-----------------------------------------------------------------------------
void MeshCache::clear() {
  QMutexLocker locker(&mutex_);

  mesh_cache_.clear();
  cache_list_.clear();
  current_memory_size_ = 0;
}

//-----------------------------------------------------------------------------
void MeshCache::free_space_for_amount(size_t allocation) {
  // the cache's own share of the ShapeWorks memory limit
  size_t cache_limit = MemoryMonitor::get_memory_limit() / 100 * cache_memory_percent_;
  if (current_memory_size_ + allocation > cache_limit) {
    evict(current_memory_size_ + allocation - cache_limit);
  }

  // and give memory back if ShapeWorks as a whole is over its limit
  uint64_t used = MemoryMonitor::get_process_memory();
  uint64_t limit = MemoryMonitor::get_memory_limit();
  if (used + allocation > limit) {
    evict(used + allocation - limit);
  }
}

//-----------------------------------------------------------------------------
void MeshCache::evict(size_t amount) {
  size_t freed = 0;
  // least recently used are at the back
  while (!cache_list_.empty() && freed < amount) {
    auto item = cache_list_.back();
    current_memory_size_ -= std::min(current_memory_size_, item.memory_size);
    freed += item.memory_size;
    cache_list_.pop_back();
    SW_DEBUG("erasing item for {}kb savings", item.memory_size / 1024);
    mesh_cache_.erase(item);
  }
}
}  // namespace shapeworks
