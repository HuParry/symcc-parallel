#include "afl_trace_map.h"

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace qsym {

const int kMapSize = 65536;

// static  KNOB<bool> g_opt_context_sensitive(KNOB_MODE_WRITEONCE, "pintool",
//     "context_sensitive", "1", "Generate testcases by awaring of contexts");

namespace {

inline bool isPowerOfTwoOrZero(ADDRINT x) {
  return ((x & (x - 1)) == 0);
}

XXH32_hash_t hashPc(ADDRINT pc, bool taken) {
  // // mimic afl's branch map
  // PIN_LockClient();
  // IMG img = IMG_FindByAddress(pc);
  // PIN_UnlockClient();

  // // hopefully IMG_Id is same for every execution
  // if (!IMG_Valid(img))
  //   LOG_FATAL("invalid image");

  // pc -= IMG_LowAddress(img);

  // UINT32 img_id = IMG_Id(img);
  XXH32_state_t state;
  XXH32_reset(&state, 0); // seed = 0
  XXH32_update(&state, &pc, sizeof(pc));
  // XXH32_update(&state, &img_id, sizeof(img_id));
  XXH32_update(&state, &taken, sizeof(taken));
  return XXH32_digest(&state) % kMapSize;
}

} // namespace

void AflTraceMap::allocMap() {
  trace_map_ = (UINT8*)safeMalloc(kMapSize);
  virgin_map_ = (UINT8*)safeMalloc(kMapSize);
  context_map_ = (UINT8*)safeMalloc(kMapSize);
  memset(virgin_map_, 0, kMapSize);
}

void AflTraceMap::mapShared(const std::string &path) {
  const size_t total_size = static_cast<size_t>(kMapSize) * 2;
  int fd = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
  if (fd < 0) {
    allocMap();
    setDefault();
    shared_ = false;
    return;
  }
  struct stat st {};
  if (::fstat(fd, &st) != 0 || static_cast<size_t>(st.st_size) < total_size) {
    if (::ftruncate(fd, static_cast<off_t>(total_size)) != 0) {
      ::close(fd);
      allocMap();
      setDefault();
      shared_ = false;
      return;
    }
  }
  void *mapped = ::mmap(nullptr, total_size, PROT_READ | PROT_WRITE, MAP_SHARED,
                        fd, 0);
  ::close(fd);
  if (mapped == MAP_FAILED) {
    allocMap();
    setDefault();
    shared_ = false;
    return;
  }
  trace_map_ = static_cast<UINT8 *>(mapped);
  context_map_ = trace_map_ + kMapSize;
  virgin_map_ = (UINT8 *)safeMalloc(kMapSize);
  memset(virgin_map_, 0, kMapSize);
}

void AflTraceMap::setDefault() {
  memset(trace_map_, 0, kMapSize);
  memset(context_map_, 0, kMapSize);
}

void AflTraceMap::import(const std::string path) {
  ifstream ifs;
  ifs.open(path, ios::binary);
  if (ifs.fail()) {
    LOG_DEBUG("cannot read a file, so use a default trace map\n");
    setDefault();
    return;
  }
  ifs.read((char*)trace_map_, kMapSize);
  ifs.read((char*)context_map_, kMapSize);
  if (!ifs)
    setDefault();
  ifs.close();
}

ADDRINT AflTraceMap::getIndex(ADDRINT h) {
  return ((prev_loc_ >> 1) ^ h) % kMapSize;
}

bool AflTraceMap::isInterestingContext(ADDRINT h, ADDRINT bits) {
  // if (!g_opt_context_sensitive.Value())
  //   return false;

  bool interesting = false;

  // only care power of two
  if (!isPowerOfTwoOrZero(bits))
    return false;

  for (auto it = visited_.begin();
      it != visited_.end();
      it++) {
    ADDRINT prev_h = *it;

    // Calculate hash(prev_h || h)
    XXH32_state_t state;
    XXH32_reset(&state, 0);
    XXH32_update(&state, &prev_h, sizeof(prev_h));
    XXH32_update(&state, &h, sizeof(h));

    ADDRINT hash = XXH32_digest(&state) % (kMapSize * CHAR_BIT);
    ADDRINT idx = hash / CHAR_BIT;
    UINT8 mask = static_cast<UINT8>(1u << (hash % CHAR_BIT));

    if ((__atomic_load_n(&context_map_[idx], __ATOMIC_RELAXED) & mask) == 0) {
      __atomic_fetch_or(&context_map_[idx], mask, __ATOMIC_RELAXED);
      interesting = true;
    }
  }

  if (bits == 0)
    visited_.insert(h);

  return interesting;
}

void AflTraceMap::commit() {
  if (shared_)
    return;
  if (!path_.empty()) {
    ofstream ofs;
    ofs.open(path_, ios::binary);
    if (ofs.fail())
      LOG_FATAL("Unable to open a bitmap to commit");
    ofs.write((char*)trace_map_, kMapSize);
    ofs.write((char*)context_map_, kMapSize);
    ofs.close();
  }
}

AflTraceMap::AflTraceMap(const std::string path, bool shared)
  : path_(path),
    shared_(shared && !path.empty()),
    prev_loc_(0),
    visited_() {
  if (shared_) {
    mapShared(path);
  } else {
    allocMap();
    if (path.empty())
      setDefault();
    else
      import(path);
  }
}

void AflTraceMap::recordVisitedBranch(ADDRINT pc, bool taken) {
  ADDRINT h = hashPc(pc, taken);
  ADDRINT idx = getIndex(h);
  if (virgin_map_[idx] == 0)
    visited_.insert(h);
  virgin_map_[idx]++;
  prev_loc_ = h;
}

bool AflTraceMap::isInterestingBranch(ADDRINT pc, bool taken) {
  ADDRINT h = hashPc(pc, taken);
  ADDRINT idx = getIndex(h);
  bool new_context = isInterestingContext(h, virgin_map_[idx]);
  bool ret = true;

  virgin_map_[idx]++;

  UINT8 cur_trace = __atomic_load_n(&trace_map_[idx], __ATOMIC_RELAXED);
  if ((virgin_map_[idx] | cur_trace) != cur_trace) {
    ADDRINT inv_h = hashPc(pc, !taken);
    ADDRINT inv_idx = getIndex(inv_h);

    __atomic_fetch_or(&trace_map_[idx], virgin_map_[idx], __ATOMIC_RELAXED);

    // mark the inverse case, because it's already covered by current testcase
    virgin_map_[inv_idx]++;

    __atomic_fetch_or(&trace_map_[inv_idx], virgin_map_[inv_idx],
                      __ATOMIC_RELAXED);
    commit();

    virgin_map_[inv_idx]--;
    ret = true;
  }
  else if (new_context) {
    ret = true;
    commit();
  }
  else
    ret = false;

  prev_loc_ = h;
  return ret;
}

} // namespace qsym

