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
// along with the SymCC runtime. If not, see <https://www.gnu.org/licenses/>.

#include "Config.h"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <variant>

namespace {

bool checkFlagString(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char c) { return std::tolower(c); });
  if (value == "1" || value == "on" || value == "yes")
    return true;

  if (value.empty() || value == "0" || value == "off" || value == "no")
    return false;

  std::stringstream msg;
  msg << "Unknown flag value " << value;
  throw std::runtime_error(msg.str());
}

uint64_t parseDepth(const char *value, const char *variable) {
  const std::string_view text(value);
  uint64_t depth;
  const auto end = text.data() + text.size();
  const auto parsed = std::from_chars(text.data(), end, depth);
  if (parsed.ec != std::errc{} || parsed.ptr != end)
    throw std::runtime_error{std::string("Invalid ") + variable};
  return depth;
}

} // namespace

Config g_config;

void loadConfig() {
  auto *outputDir = getenv("SYMCC_OUTPUT_DIR");
  if (outputDir != nullptr)
    g_config.outputDir = outputDir;

  auto *inputFile = getenv("SYMCC_INPUT_FILE");
  if (inputFile != nullptr && *inputFile != '\0')
    g_config.input = FileInput{inputFile};

  auto *memoryInput = getenv("SYMCC_MEMORY_INPUT");
  if (memoryInput != nullptr && checkFlagString(memoryInput)) {
    if (std::holds_alternative<FileInput>(g_config.input))
      throw std::runtime_error{
          "Can't enable file and memory input at the same time"};

    g_config.input = MemoryInput{};
  }

  auto *fullyConcrete = getenv("SYMCC_NO_SYMBOLIC_INPUT");
  if (fullyConcrete != nullptr && checkFlagString(fullyConcrete))
    g_config.input = NoInput{};

  auto *logFile = getenv("SYMCC_LOG_FILE");
  if (logFile != nullptr)
    g_config.logFile = logFile;

  auto *pruning = getenv("SYMCC_ENABLE_LINEARIZATION");
  if (pruning != nullptr)
    g_config.pruning = checkFlagString(pruning);

  auto *aflCoverageMap = getenv("SYMCC_AFL_COVERAGE_MAP");
  if (aflCoverageMap != nullptr)
    g_config.aflCoverageMap = aflCoverageMap;

  auto *depthBitmap = getenv("SYMCC_DEPTH_BITMAP");
  if (depthBitmap != nullptr)
    g_config.depthBitmap = depthBitmap;

  auto *solverTimeoutMs = getenv("SYMCC_SOLVER_TIMEOUT_MS");
  if (solverTimeoutMs != nullptr && *solverTimeoutMs != '\0') {
    const auto parsed = parseDepth(solverTimeoutMs, "SYMCC_SOLVER_TIMEOUT_MS");
    if (parsed == 0 || parsed > std::numeric_limits<unsigned>::max())
      throw std::runtime_error{"Invalid SYMCC_SOLVER_TIMEOUT_MS"};
    g_config.solverTimeoutMs = static_cast<unsigned>(parsed);
  }

  auto *solverBudgetMs = getenv("SYMCC_SOLVER_BUDGET_MS");
  if (solverBudgetMs != nullptr && *solverBudgetMs != '\0')
    g_config.solverBudgetMs =
        parseDepth(solverBudgetMs, "SYMCC_SOLVER_BUDGET_MS");

  auto *tagOutputDepth = getenv("SYMCC_TAG_OUTPUT_DEPTH");
  if (tagOutputDepth != nullptr)
    g_config.tagOutputDepth = checkFlagString(tagOutputDepth);

  auto *minDepth = getenv("SYMCC_MIN_FLIP_DEPTH");
  auto *maxDepth = getenv("SYMCC_MAX_FLIP_DEPTH");
  auto *seedFile = getenv("SYMCC_DEPTH_SEED_FILE");
  const bool hasMinDepth = minDepth != nullptr && *minDepth != '\0';
  const bool hasMaxDepth = maxDepth != nullptr && *maxDepth != '\0';
  const bool hasSeedFile = seedFile != nullptr && *seedFile != '\0';
  if (hasMinDepth || hasMaxDepth) {
    if (!hasMinDepth || !hasSeedFile)
      throw std::runtime_error{
          "Depth exploration requires SYMCC_MIN_FLIP_DEPTH and "
          "SYMCC_DEPTH_SEED_FILE"};
    const auto lower = parseDepth(minDepth, "SYMCC_MIN_FLIP_DEPTH");
    std::optional<uint64_t> upper;
    if (hasMaxDepth) {
      upper = parseDepth(maxDepth, "SYMCC_MAX_FLIP_DEPTH");
      if (*upper < lower)
        throw std::runtime_error{"Invalid flip depth interval"};
    }
    if (std::holds_alternative<NoInput>(g_config.input) ||
        std::holds_alternative<MemoryInput>(g_config.input))
      throw std::runtime_error{"Depth exploration requires file or stdin input"};
    g_config.depthExploration = DepthExploration{lower, upper, seedFile};
    g_config.pruning = false;
    g_config.aflCoverageMap.clear();
  } else if (g_config.tagOutputDepth) {
    if (std::holds_alternative<NoInput>(g_config.input) ||
        std::holds_alternative<MemoryInput>(g_config.input))
      throw std::runtime_error{
          "Output depth tagging requires file or stdin input"};
    if (hasSeedFile)
      g_config.depthSeedFile = seedFile;
    g_config.pruning = false;
  } else if (hasSeedFile) {
    throw std::runtime_error{
        "SYMCC_DEPTH_SEED_FILE requires SYMCC_MIN_FLIP_DEPTH or "
        "SYMCC_TAG_OUTPUT_DEPTH"};
  }

  auto *garbageCollectionThreshold = getenv("SYMCC_GC_THRESHOLD");
  if (garbageCollectionThreshold != nullptr) {
    try {
      g_config.garbageCollectionThreshold =
          std::stoul(garbageCollectionThreshold);
    } catch (std::invalid_argument &) {
      std::stringstream msg;
      msg << "Can't convert " << garbageCollectionThreshold << " to an integer";
      throw std::runtime_error(msg.str());
    } catch (std::out_of_range &) {
      std::stringstream msg;
      msg << "The GC threshold must be between 0 and "
          << std::numeric_limits<size_t>::max();
      throw std::runtime_error(msg.str());
    }
  }
}
