// This file is part of the SymCC runtime.
//
// The SymCC runtime is free software: you can redistribute it and/or modify it
// under the terms of the GNU Lesser General Public License as published by the
// Free Software Foundation, either version 3 of the License, or (at your
// option) any later version.
//
// The SymCC runtime is distributed in the hope that it will be useful, but
// WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
// FITNESS FOR A PARTICULAR PURPOSE. See the GNU Lesser General Public License
// for more details.
//
// You should have received a copy of the GNU Lesser General Public License
// along with SymCC. If not, see <https://www.gnu.org/licenses/>.

//
// Definitions that we need for the QSYM backend
//

#include "Runtime.h"
#include "GarbageCollection.h"

// C++
#if __has_include(<filesystem>)
#define HAVE_FILESYSTEM 1
#elif __has_include(<experimental/filesystem>)
#define HAVE_FILESYSTEM 0
#else
#error "We need either <filesystem> or the older <experimental/filesystem>."
#endif

#include <atomic>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <unordered_set>
#include <variant>

#if HAVE_FILESYSTEM
#include <filesystem>
#else
#include <experimental/filesystem>
#endif

#ifdef DEBUG_RUNTIME
#include <chrono>
#endif

// C
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

// QSYM
#include <afl_trace_map.h>
#include <call_stack_manager.h>
#include <expr_builder.h>
#include <solver.h>

// LLVM
#include <llvm/ADT/APInt.h>
#include <llvm/ADT/ArrayRef.h>

// Runtime
#include <Config.h>
#include <LibcWrappers.h>
#include <Shadow.h>

#if HAVE_FILESYSTEM
namespace fs = std::filesystem;
#else
namespace fs = std::experimental::filesystem;
#endif

namespace qsym {

ExprBuilder *g_expr_builder;
Solver *g_solver;
CallStackManager g_call_stack_manager;
z3::context *g_z3_context;

} // namespace qsym

namespace {

/// Indicate whether the runtime has been initialized.
std::atomic_flag g_initialized = ATOMIC_FLAG_INIT;

// Coverage probes run the instrumented binary with symbolic input disabled.
constexpr size_t kEdgeMapSize = 65536;
uint8_t *g_edge_map;

void initializeEdgeMap(const char *path) {
  const int file = open(path, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
  if (file < 0)
    throw std::runtime_error{"Can't create edge coverage map"};
  void *map = MAP_FAILED;
  if (ftruncate(file, kEdgeMapSize) == 0)
    map = mmap(nullptr, kEdgeMapSize, PROT_READ | PROT_WRITE, MAP_SHARED, file, 0);
  close(file);
  if (map == MAP_FAILED) {
    std::remove(path);
    throw std::runtime_error{"Can't map edge coverage file"};
  }
  g_edge_map = static_cast<uint8_t *>(map);
}

void recordEdge(uintptr_t site) {
  static thread_local uintptr_t previous = 0;
  const uintptr_t edge[] = {previous, site};
  previous = site;
  const auto hash = XXH32(edge, sizeof(edge), 0);
  auto *entry = g_edge_map + hash % kEdgeMapSize;
  const auto bit = static_cast<uint8_t>(1u << ((hash / kEdgeMapSize) % 8));
  if ((__atomic_load_n(entry, __ATOMIC_RELAXED) & bit) == 0)
    __atomic_fetch_or(entry, bit, __ATOMIC_RELAXED);
}

/// A mapping of all expressions that we have ever received from QSYM to the
/// corresponding shared pointers on the heap.
///
/// We can't expect C clients to handle std::shared_ptr, so we maintain a single
/// copy per expression in order to keep the expression alive. The garbage
/// collector decides when to release our shared pointer.
///
/// std::map seems to perform slightly better than std::unordered_map on our
/// workload.
std::map<SymExpr, qsym::ExprRef> allocatedExpressions;

SymExpr registerExpression(const qsym::ExprRef &expr) {
  SymExpr rawExpr = expr.get();

  if (allocatedExpressions.count(rawExpr) == 0) {
    // We don't know this expression yet. Create a copy of the shared pointer to
    // keep the expression alive.
    allocatedExpressions[rawExpr] = expr;
  }

  return rawExpr;
}

/// The user-provided test case handler, if any.
///
/// If the user doesn't register a handler, we use QSYM's default behavior of
/// writing the test case to a file in the output directory.
TestCaseHandler g_test_case_handler = nullptr;

std::string seedInputFile() {
  if (g_config.depthExploration)
    return g_config.depthExploration->seedFile;
  if (g_config.tagOutputDepth) {
    if (!g_config.depthSeedFile.empty())
      return g_config.depthSeedFile;
    if (auto *fileInput = std::get_if<FileInput>(&g_config.input))
      return fileInput->fileName;
  }
  return "/dev/null";
}

/// A QSYM solver that doesn't require the entire input on initialization.
class EnhancedQsymSolver : public qsym::Solver {
  // Warning!
  //
  // Before we can override methods of qsym::Solver, we need to declare them
  // virtual because the QSYM code refers to the solver with a pointer of type
  // qsym::Solver*; for non-virtual methods, it will always choose the
  // implementation of the base class. Beware that making a method virtual adds
  // a small performance overhead and requires us to change QSYM code.
  //
  // Subclassing the QSYM solver is ugly but helps us to avoid making too many
  // changes in the QSYM codebase.

public:
  EnhancedQsymSolver()
      : qsym::Solver(seedInputFile(), g_config.outputDir,
                     g_config.depthExploration ? g_config.depthBitmap
                                               : g_config.aflCoverageMap,
                     g_config.depthExploration &&
                         !g_config.depthBitmap.empty()) {
    if (g_config.depthExploration && g_config.depthExploration->maxFlipDepth != 0 &&
        !inputs_.empty())
      samplingSeed_ = XXH32(inputs_.data(), inputs_.size(), 0);

    unsigned timeoutMs = 0;
    if (g_config.solverTimeoutMs) {
      timeoutMs = *g_config.solverTimeoutMs;
    } else if (g_config.depthExploration) {
      timeoutMs = 2000;
    } else if (g_config.tagOutputDepth) {
      timeoutMs = 3000;
    }
    if (timeoutMs > 0) {
      setTimeout(timeoutMs);
      queryTimeoutUs_ = static_cast<uint64_t>(timeoutMs) * 1000ULL;
    }

    if (g_config.solverBudgetMs) {
      solveBudgetUs_ = *g_config.solverBudgetMs * 1000ULL;
    } else if (g_config.depthExploration) {
      solveBudgetUs_ = 30'000'000ULL;
      maxConsecutiveUnknowns_ = 5;
    } else if (g_config.tagOutputDepth) {
      solveBudgetUs_ = 45'000'000ULL;
      maxConsecutiveUnknowns_ = 6;
    }
  }

  void recordNativeConstraint(const qsym::ExprRef &expr, bool taken,
                              bool isDecision, uintptr_t site) {
    if (expr->isConcrete() || expr->kind() == qsym::Bool || budgetExhausted_)
      return;

    if (isDecision) {
      ++depth_;
      activeOutputDepth_ = depth_;
    } else {
      activeOutputDepth_ = 0;
    }
    const uint64_t prevSolveTime = solving_time_;
    const INT32 prevGenerated = num_generated_;
    addJcc(expr, taken, site);
    activeOutputDepth_ = 0;
    if (num_generated_ > prevGenerated) {
      consecutiveUnknowns_ = 0;
    } else if (queryTimeoutUs_ > 0 &&
               solving_time_ - prevSolveTime >= (queryTimeoutUs_ * 9) / 10) {
      ++consecutiveUnknowns_;
    }
    checkBudget();
  }

  void recordConstraint(const qsym::ExprRef &expr, bool taken,
                        bool isDecision, uintptr_t site) {
    if (expr->isConcrete() || expr->kind() == qsym::Bool)
      return;

    const auto &bounds = *g_config.depthExploration;
    if (isDecision) {
      ++depth_;
      if (decisionTrace_) {
        // Fixed-width fields are also readable by a 64-bit helper for a
        // 32-bit target. Site IDs from the compiler are IR constants.
        const uint64_t event[] = {contextSite_, site, uint64_t(taken)};
        if (std::fwrite(event, sizeof(event), 1, decisionTrace_) != 1)
          throw std::runtime_error{"Cannot write symbolic decision trace"};
      }
    }
    // (0, 0] requests only observations and needs no path constraints.
    if (bounds.maxFlipDepth == 0 || budgetExhausted_)
      return;

    if (isDecision && shouldFlip(site, taken, bounds)) {
      // Exact connected-component slicing via dep_forest_ + RangeSet: keeps
      // all prefix constraints (including concretizations) that transitively
      // share input bytes with expr, while bytes outside the component keep
      // their original seed values and satisfy all disjoint prefix constraints.
      reset();
      syncConstraints(expr);
      addToSolver(expr, !taken);
      const auto res = check();
      if (res == z3::sat) {
        saveValues("");
        consecutiveUnknowns_ = 0;
      } else if (res == z3::unknown) {
        ++consecutiveUnknowns_;
      } else {
        consecutiveUnknowns_ = 0;
      }
      checkBudget();
    }
    if (!budgetExhausted_)
      addConstraint(expr, taken, false);
  }

  void openDecisionTrace(const char *path) {
    decisionTrace_ = std::fopen(path, "wb");
    if (!decisionTrace_)
      throw std::runtime_error{"Cannot create symbolic decision trace"};
  }

  void recordContext(uintptr_t site) { contextSite_ = site; }

  void pushInputByte(size_t offset, uint8_t value) {
    if (inputs_.size() <= offset)
      inputs_.resize(offset + 1);

    inputs_[offset] = value;
  }

  void saveValues(const std::string &suffix) override {
    if (g_config.depthExploration) {
      auto values = getConcreteValues();
      writeAtomicOutput("depth-" + std::to_string(depth_), values);
    } else if (g_config.tagOutputDepth) {
      auto values = getConcreteValues();
      // Optimistic solves drop prefix constraints and concretizations are not
      // branch flips, so tag them with depth 0.
      const uint64_t taggedDepth =
          (suffix == "optimistic") ? 0 : activeOutputDepth_;
      char seq[16];
      std::snprintf(seq, sizeof(seq), "%06d", num_generated_++);
      std::string name =
          std::string(seq) + "-depth-" + std::to_string(taggedDepth);
      if (!suffix.empty())
        name += "-" + suffix;
      writeAtomicOutput(name, values);
    } else if (auto handler = g_test_case_handler) {
      auto values = getConcreteValues();
      // The test-case handler may be instrumented, so let's call it with
      // argument expressions to meet instrumented code's expectations.
      // Otherwise, we might end up erroneously using whatever expression was
      // last registered for a function parameter.
      _sym_set_parameter_expression(0, nullptr);
      _sym_set_parameter_expression(1, nullptr);
      handler(values.data(), values.size());
    } else {
      Solver::saveValues(suffix);
    }
  }

private:
  void writeAtomicOutput(const std::string &name,
                         const std::vector<uint8_t> &values) {
    auto output = fs::path(g_config.outputDir);
    auto temporary = output / ("." + name);
    std::ofstream file(temporary, std::ios::binary);
    file.write(reinterpret_cast<const char *>(values.data()), values.size());
    file.close();
    if (!file)
      throw std::runtime_error{"Can't write depth testcase " +
                               temporary.string()};
    fs::rename(temporary, output / name);
  }

  void checkBudget() {
    if ((solveBudgetUs_ > 0 && solving_time_ >= solveBudgetUs_) ||
        (maxConsecutiveUnknowns_ > 0 &&
         consecutiveUnknowns_ >= maxConsecutiveUnknowns_)) {
      budgetExhausted_ = true;
    }
  }

  bool shouldFlip(uintptr_t site, bool taken, const DepthExploration &bounds) {
    if (bounds.maxFlipDepth && depth_ > *bounds.maxFlipDepth)
      return false;

    // Update only local context/hit counts during the prefix so unflipped
    // prefix branches never mark inverse edges in the shared depth bitmap.
    if (depth_ <= bounds.minFlipDepth) {
      trace_.recordVisitedBranch(site, taken);
      return false;
    }

    const bool interesting = trace_.isInterestingBranch(site, taken);
    if (interesting || depth_ - bounds.minFlipDepth == 1)
      return true;

    // Sample repeated branches at different iterations for different inputs.
    constexpr unsigned sampleInterval = 32;
    const uint64_t position[] = {site, contextSite_, depth_, uint64_t(taken)};
    return XXH32(position, sizeof(position), samplingSeed_) % sampleInterval == 0;
  }

  uint32_t samplingSeed_ = 0;
  std::FILE *decisionTrace_ = nullptr;
  uintptr_t contextSite_ = 0;
  uint64_t depth_ = 0;
  uint64_t activeOutputDepth_ = 0;
  uint64_t queryTimeoutUs_ = 0;
  uint64_t solveBudgetUs_ = 0;
  unsigned maxConsecutiveUnknowns_ = 0;
  unsigned consecutiveUnknowns_ = 0;
  bool budgetExhausted_ = false;
};

EnhancedQsymSolver *g_enhanced_solver;

} // namespace

using namespace qsym;

void _sym_initialize(void) {
  if (g_initialized.test_and_set())
    return;

  loadConfig();
  initLibcWrappers();
  std::cerr << "This is SymCC running with the QSYM backend" << std::endl;
  if (std::holds_alternative<NoInput>(g_config.input)) {
    if (const auto *map = std::getenv("SYMCC_EDGE_COVERAGE_FILE"); map && *map)
      initializeEdgeMap(map);
    std::cerr
        << "Performing fully concrete execution (i.e., without symbolic input)"
        << std::endl;
    return;
  }

  // Check the output directory
  if (!fs::exists(g_config.outputDir) ||
      !fs::is_directory(g_config.outputDir)) {
    std::cerr << "Error: the output directory " << g_config.outputDir
              << " (configurable via SYMCC_OUTPUT_DIR) does not exist."
              << std::endl;
    exit(-1);
  }

  g_z3_context = new z3::context{};
  g_enhanced_solver = new EnhancedQsymSolver{};
  g_solver = g_enhanced_solver; // for QSYM-internal use
  g_expr_builder = g_config.pruning ? PruneExprBuilder::create()
                                    : SymbolicExprBuilder::create();

  if (g_config.tracksDepth()) {
    if (g_config.depthExploration) {
      if (const char *trace = std::getenv("SYMCC_DECISION_TRACE");
          trace && *trace)
        g_enhanced_solver->openDecisionTrace(trace);
    }
    std::ofstream ready(fs::path(g_config.outputDir) / ".symcc-depth-v6");
    ready.close();
    if (!ready)
      throw std::runtime_error{"Can't publish depth exploration marker"};
  }
}

SymExpr _sym_build_integer(uint64_t value, uint8_t bits) {
  // QSYM's API takes uintptr_t, so we need to be careful when compiling for
  // 32-bit systems: the compiler would helpfully truncate our uint64_t to fit
  // into 32 bits.
  if constexpr (sizeof(uint64_t) == sizeof(uintptr_t)) {
    // 64-bit case: all good.
    return registerExpression(g_expr_builder->createConstant(value, bits));
  } else {
    // 32-bit case: use the regular API if possible, otherwise create an
    // llvm::APInt.
    if (uintptr_t value32 = value; value32 == value)
      return registerExpression(g_expr_builder->createConstant(value32, bits));

    return registerExpression(
        g_expr_builder->createConstant({64, value}, bits));
  }
}

SymExpr _sym_build_integer128(uint64_t high, uint64_t low) {
  std::array<uint64_t, 2> words = {low, high};
  return registerExpression(g_expr_builder->createConstant({128, words}, 128));
}

SymExpr _sym_build_null_pointer() {
  return registerExpression(
      g_expr_builder->createConstant(0, sizeof(uintptr_t) * 8));
}

SymExpr _sym_build_true() {
  return registerExpression(g_expr_builder->createTrue());
}

SymExpr _sym_build_false() {
  return registerExpression(g_expr_builder->createFalse());
}

SymExpr _sym_build_bool(bool value) {
  return registerExpression(g_expr_builder->createBool(value));
}

#define DEF_BINARY_EXPR_BUILDER(name, qsymName)                                \
  SymExpr _sym_build_##name(SymExpr a, SymExpr b) {                            \
    return registerExpression(g_expr_builder->create##qsymName(                \
        allocatedExpressions.at(a), allocatedExpressions.at(b)));              \
  }

DEF_BINARY_EXPR_BUILDER(add, Add)
DEF_BINARY_EXPR_BUILDER(sub, Sub)
DEF_BINARY_EXPR_BUILDER(mul, Mul)
DEF_BINARY_EXPR_BUILDER(unsigned_div, UDiv)
DEF_BINARY_EXPR_BUILDER(signed_div, SDiv)
DEF_BINARY_EXPR_BUILDER(unsigned_rem, URem)
DEF_BINARY_EXPR_BUILDER(signed_rem, SRem)

DEF_BINARY_EXPR_BUILDER(shift_left, Shl)
DEF_BINARY_EXPR_BUILDER(logical_shift_right, LShr)
DEF_BINARY_EXPR_BUILDER(arithmetic_shift_right, AShr)

DEF_BINARY_EXPR_BUILDER(signed_less_than, Slt)
DEF_BINARY_EXPR_BUILDER(signed_less_equal, Sle)
DEF_BINARY_EXPR_BUILDER(signed_greater_than, Sgt)
DEF_BINARY_EXPR_BUILDER(signed_greater_equal, Sge)
DEF_BINARY_EXPR_BUILDER(unsigned_less_than, Ult)
DEF_BINARY_EXPR_BUILDER(unsigned_less_equal, Ule)
DEF_BINARY_EXPR_BUILDER(unsigned_greater_than, Ugt)
DEF_BINARY_EXPR_BUILDER(unsigned_greater_equal, Uge)
DEF_BINARY_EXPR_BUILDER(equal, Equal)
DEF_BINARY_EXPR_BUILDER(not_equal, Distinct)

DEF_BINARY_EXPR_BUILDER(bool_and, LAnd)
DEF_BINARY_EXPR_BUILDER(and, And)
DEF_BINARY_EXPR_BUILDER(bool_or, LOr)
DEF_BINARY_EXPR_BUILDER(or, Or)
DEF_BINARY_EXPR_BUILDER(bool_xor, Distinct)
DEF_BINARY_EXPR_BUILDER(xor, Xor)

#undef DEF_BINARY_EXPR_BUILDER

SymExpr _sym_build_neg(SymExpr expr) {
  return registerExpression(
      g_expr_builder->createNeg(allocatedExpressions.at(expr)));
}

SymExpr _sym_build_not(SymExpr expr) {
  return registerExpression(
      g_expr_builder->createNot(allocatedExpressions.at(expr)));
}

SymExpr _sym_build_ite(SymExpr cond, SymExpr a, SymExpr b) {
  return registerExpression(g_expr_builder->createIte(
      allocatedExpressions.at(cond), allocatedExpressions.at(a),
      allocatedExpressions.at(b)));
}

SymExpr _sym_build_sext(SymExpr expr, uint8_t bits) {
  if (expr == nullptr)
    return nullptr;

  return registerExpression(g_expr_builder->createSExt(
      allocatedExpressions.at(expr), bits + expr->bits()));
}

SymExpr _sym_build_zext(SymExpr expr, uint8_t bits) {
  if (expr == nullptr)
    return nullptr;

  return registerExpression(g_expr_builder->createZExt(
      allocatedExpressions.at(expr), bits + expr->bits()));
}

SymExpr _sym_build_trunc(SymExpr expr, uint8_t bits) {
  if (expr == nullptr)
    return nullptr;

  return registerExpression(
      g_expr_builder->createTrunc(allocatedExpressions.at(expr), bits));
}

void _sym_push_path_constraint(SymExpr constraint, int taken,
                               uintptr_t site_id) {
  if (constraint == nullptr)
    return;

  const auto &expr = allocatedExpressions.at(constraint);
  if (g_config.depthExploration)
    g_enhanced_solver->recordConstraint(expr, taken != 0, true, site_id);
  else if (g_config.tagOutputDepth)
    g_enhanced_solver->recordNativeConstraint(expr, taken != 0, true, site_id);
  else
    g_solver->addJcc(expr, taken != 0, site_id);
}

void _sym_push_concretization(SymExpr constraint, uintptr_t site_id) {
  if (constraint == nullptr)
    return;

  const auto &expr = allocatedExpressions.at(constraint);
  if (g_config.depthExploration)
    g_enhanced_solver->recordConstraint(expr, true, false, site_id);
  else if (g_config.tagOutputDepth)
    g_enhanced_solver->recordNativeConstraint(expr, true, false, site_id);
  else
    g_solver->addJcc(expr, true, site_id);
}

SymExpr _sym_get_input_byte(size_t offset, uint8_t value) {
  g_enhanced_solver->pushInputByte(offset, value);
  return registerExpression(g_expr_builder->createRead(offset));
}

SymExpr _sym_concat_helper(SymExpr a, SymExpr b) {
  return registerExpression(g_expr_builder->createConcat(
      allocatedExpressions.at(a), allocatedExpressions.at(b)));
}

SymExpr _sym_extract_helper(SymExpr expr, size_t first_bit, size_t last_bit) {
  return registerExpression(g_expr_builder->createExtract(
      allocatedExpressions.at(expr), last_bit, first_bit - last_bit + 1));
}

size_t _sym_bits_helper(SymExpr expr) { return expr->bits(); }

SymExpr _sym_build_bool_to_bit(SymExpr expr) {
  if (expr == nullptr)
    return nullptr;

  return registerExpression(
      g_expr_builder->boolToBit(allocatedExpressions.at(expr), 1));
}

//
// Floating-point operations (unsupported in QSYM)
//

// Even if we don't generally support operations on floats in this backend, we
// need dummy implementations of a few functions to help the parts of the
// instrumentation that deal with structures; if structs contain floats, the
// instrumentation expects to be able to create bit-vector expressions for
// them.

SymExpr _sym_build_float(double, int is_double) {
  // We create an all-zeros bit vector, mainly to capture the length of the
  // value. This is compatible with our dummy implementation of
  // _sym_build_float_to_bits.
  return registerExpression(
      g_expr_builder->createConstant(0, is_double ? 64 : 32));
}

SymExpr _sym_build_float_to_bits(SymExpr expr) { return expr; }

#define UNSUPPORTED(prototype)                                                 \
  prototype { return nullptr; }

UNSUPPORTED(SymExpr _sym_build_fp_add(SymExpr, SymExpr))
UNSUPPORTED(SymExpr _sym_build_fp_sub(SymExpr, SymExpr))
UNSUPPORTED(SymExpr _sym_build_fp_mul(SymExpr, SymExpr))
UNSUPPORTED(SymExpr _sym_build_fp_div(SymExpr, SymExpr))
UNSUPPORTED(SymExpr _sym_build_fp_rem(SymExpr, SymExpr))
UNSUPPORTED(SymExpr _sym_build_fp_abs(SymExpr))
UNSUPPORTED(SymExpr _sym_build_fp_neg(SymExpr))
UNSUPPORTED(SymExpr _sym_build_float_ordered_greater_than(SymExpr, SymExpr))
UNSUPPORTED(SymExpr _sym_build_float_ordered_greater_equal(SymExpr, SymExpr))
UNSUPPORTED(SymExpr _sym_build_float_ordered_less_than(SymExpr, SymExpr))
UNSUPPORTED(SymExpr _sym_build_float_ordered_less_equal(SymExpr, SymExpr))
UNSUPPORTED(SymExpr _sym_build_float_ordered_equal(SymExpr, SymExpr))
UNSUPPORTED(SymExpr _sym_build_float_ordered_not_equal(SymExpr, SymExpr))
UNSUPPORTED(SymExpr _sym_build_float_ordered(SymExpr, SymExpr))
UNSUPPORTED(SymExpr _sym_build_float_unordered(SymExpr, SymExpr))
UNSUPPORTED(SymExpr _sym_build_float_unordered_greater_than(SymExpr, SymExpr))
UNSUPPORTED(SymExpr _sym_build_float_unordered_greater_equal(SymExpr, SymExpr))
UNSUPPORTED(SymExpr _sym_build_float_unordered_less_than(SymExpr, SymExpr))
UNSUPPORTED(SymExpr _sym_build_float_unordered_less_equal(SymExpr, SymExpr))
UNSUPPORTED(SymExpr _sym_build_float_unordered_equal(SymExpr, SymExpr))
UNSUPPORTED(SymExpr _sym_build_float_unordered_not_equal(SymExpr, SymExpr))
UNSUPPORTED(SymExpr _sym_build_int_to_float(SymExpr, int, int))
UNSUPPORTED(SymExpr _sym_build_float_to_float(SymExpr, int))
UNSUPPORTED(SymExpr _sym_build_bits_to_float(SymExpr, int))
UNSUPPORTED(SymExpr _sym_build_float_to_signed_integer(SymExpr, uint8_t))
UNSUPPORTED(SymExpr _sym_build_float_to_unsigned_integer(SymExpr, uint8_t))

#undef UNSUPPORTED
#undef H

//
// Call-stack tracing
//

void _sym_notify_call(uintptr_t site_id) {
  if (g_config.depthExploration && g_enhanced_solver)
    g_enhanced_solver->recordContext(site_id);
  if (!g_edge_map)
    g_call_stack_manager.visitCall(site_id);
}

void _sym_notify_ret(uintptr_t site_id) {
  if (g_config.depthExploration && g_enhanced_solver)
    g_enhanced_solver->recordContext(site_id);
  if (!g_edge_map)
    g_call_stack_manager.visitRet(site_id);
}

void _sym_notify_basic_block(uintptr_t site_id) {
  if (g_config.depthExploration && g_enhanced_solver)
    g_enhanced_solver->recordContext(site_id);
  if (g_edge_map)
    recordEdge(site_id);
  else
    g_call_stack_manager.visitBasicBlock(site_id);
}

//
// Debugging
//

const char *_sym_expr_to_string(SymExpr expr) {
  static char buffer[4096];

  auto expr_string = expr->toString();
  auto copied = expr_string.copy(
      buffer, std::min(expr_string.length(), sizeof(buffer) - 1));
  buffer[copied] = '\0';

  return buffer;
}

bool _sym_feasible(SymExpr expr) {
  expr->simplify();

  g_solver->push();
  g_solver->add(expr->toZ3Expr());
  bool feasible = (g_solver->check() == z3::sat);
  g_solver->pop();

  return feasible;
}

//
// Garbage collection
//

void _sym_collect_garbage() {
  if (allocatedExpressions.size() < g_config.garbageCollectionThreshold)
    return;

#ifdef DEBUG_RUNTIME
  auto start = std::chrono::high_resolution_clock::now();
#endif

  auto reachableExpressions = collectReachableExpressions();
  for (auto expr_it = allocatedExpressions.begin();
       expr_it != allocatedExpressions.end();) {
    if (reachableExpressions.count(expr_it->first) == 0) {
      expr_it = allocatedExpressions.erase(expr_it);
    } else {
      ++expr_it;
    }
  }

#ifdef DEBUG_RUNTIME
  auto end = std::chrono::high_resolution_clock::now();

  std::cerr << "After garbage collection: " << allocatedExpressions.size()
            << " expressions remain" << std::endl
            << "\t(collection took "
            << std::chrono::duration_cast<std::chrono::milliseconds>(end -
                                                                     start)
                   .count()
            << " milliseconds)" << std::endl;
#endif
}

//
// Test-case handling
//

void symcc_set_test_case_handler(TestCaseHandler handler) {
  g_test_case_handler = handler;
}
