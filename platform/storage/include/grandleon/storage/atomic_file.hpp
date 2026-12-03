// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

namespace grandleon::storage {

enum class AtomicWriteError { none, create_failed, publish_failed };

// Publish a complete file through a sibling staging directory. The caller
// owns any locking needed to update more than one file or enforce a quota.
[[nodiscard]] AtomicWriteError write_file_atomically(
    const std::filesystem::path& destination,
    const std::vector<std::uint8_t>& bytes
);

}  // namespace grandleon::storage
