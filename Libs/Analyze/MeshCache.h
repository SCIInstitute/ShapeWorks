#pragma once

#include "MeshWorkQueue.h"
#include "StudioMesh.h"

// qt
#include <QMutex>

// std
#include <list>
#include <map>

namespace shapeworks {

// mesh cache type
using CacheMap = std::map<MeshWorkItem, MeshHandle>;

// LRU list
using CacheList = std::list<MeshWorkItem>;

/**
 * @brief Thread safe cache for meshes index by shape
 *
 * The MeshCache implements a std::map keyed by shape (list of points) with MeshHandle values.
 * It is thread-safe and can be used from any thread.
 */
class MeshCache {
 public:
  MeshCache();
  ~MeshCache();

  void set_cache_enabled(bool enabled) { cache_enabled_ = enabled; }

  //! Set the memory the cache may use, as a percentage of the ShapeWorks memory limit
  void set_memory_percent(int percent) { cache_memory_percent_ = percent; }

  MeshHandle get_mesh(const MeshWorkItem& vector);

  void insert_mesh(const MeshWorkItem& item, MeshHandle mesh);

  void clear();

 private:
  void free_space_for_amount(size_t allocation);

  //! Evict least recently used meshes until at least 'amount' bytes are freed (or the cache is empty).  The
  //! mutex must be held.
  void evict(size_t amount);

  // mesh cache
  CacheMap mesh_cache_;

  // least recently used list, most recently used at the front
  CacheList cache_list_;

  // size of memory in use by the cache
  size_t current_memory_size_ = 0;

  // for concurrent access
  QMutex mutex_;

  bool cache_enabled_ = true;
  int cache_memory_percent_ = 0;

  // id of this cache's MemoryMonitor releaser
  int releaser_id_ = -1;
};
}  // namespace shapeworks
