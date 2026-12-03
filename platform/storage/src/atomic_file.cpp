// SPDX-License-Identifier: MIT
#include <grandleon/storage/atomic_file.hpp>

#include <atomic>
#include <chrono>
#include <fstream>
#include <string>
#include <system_error>

namespace grandleon::storage {

AtomicWriteError write_file_atomically(
    const std::filesystem::path& destination,
    const std::vector<std::uint8_t>& bytes
) {
    namespace fs = std::filesystem;
    static std::atomic<unsigned> sequence{0};
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    fs::path directory;
    std::error_code error;
    for (unsigned attempt = 0; attempt < 32; ++attempt) {
        const auto candidate = destination.parent_path() /
            (".grandleon-write-" + std::to_string(stamp) + "-" +
             std::to_string(sequence.fetch_add(1, std::memory_order_relaxed)));
        if (fs::create_directory(candidate, error)) {
            directory = candidate;
            break;
        }
        if (error && error != std::errc::file_exists) return AtomicWriteError::create_failed;
    }
    if (directory.empty()) return AtomicWriteError::create_failed;

    const auto staged = directory / "payload";
    std::ofstream output(staged, std::ios::binary);
    const bool opened = static_cast<bool>(output);
    if (opened) {
        if (!bytes.empty()) {
            output.write(reinterpret_cast<const char*>(bytes.data()),
                         static_cast<std::streamsize>(bytes.size()));
        }
        output.close();
        if (output) fs::rename(staged, destination, error);
    }
    const bool published = opened && output && !error;
    std::error_code cleanup;
    fs::remove(staged, cleanup);
    fs::remove(directory, cleanup);
    if (published) return AtomicWriteError::none;
    return opened ? AtomicWriteError::publish_failed : AtomicWriteError::create_failed;
}

}  // namespace grandleon::storage
