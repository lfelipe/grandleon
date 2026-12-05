// SPDX-License-Identifier: MIT
#include <grandleon/storage/filesystem_storage.hpp>
#include <grandleon/storage/atomic_file.hpp>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <system_error>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace grandleon::storage {
namespace {

namespace fs = std::filesystem;

// A slot name becomes a path only after `is_valid_slot_name` has accepted it,
// so this appends a leaf and can never traverse.
fs::path path_of(const std::string& root, std::string_view slot) {
    fs::path path = fs::u8path(root);
    path /= std::string(slot) + std::string(FilesystemSlotStorage::file_suffix);
    return path;
}

StorageError slot_file_status(const fs::path& path) {
    std::error_code code;
    const auto status = fs::status(path, code);
    if (fs::is_regular_file(status)) return StorageError::none;
    if (status.type() == fs::file_type::not_found &&
        fs::symlink_status(path, code).type() == fs::file_type::not_found) {
        return StorageError::not_found;
    }
    return StorageError::io_failure;
}

// Keep the path native all the way to the C file API. Narrow Windows fopen
// interprets its filename in the process code page rather than as UTF-8.
std::FILE* open_binary_file(const fs::path& path) {
#ifdef _WIN32
    return _wfopen(path.c_str(), L"rb");
#else
    return std::fopen(path.c_str(), "rb");
#endif
}

// Size the open file itself. A concurrent rename can change which generation
// the path refers to without changing the file this reader already holds.
StorageError read_whole_file(
    const fs::path& path, std::size_t maximum, std::vector<std::uint8_t>& out
) {
    const auto close_file = [](std::FILE* handle) { std::fclose(handle); };
    const std::unique_ptr<std::FILE, decltype(close_file)> file(open_binary_file(path), close_file);
    if (!file || std::fseek(file.get(), 0, SEEK_END) != 0) return StorageError::io_failure;
    const long size = std::ftell(file.get());
    if (size < 0 || std::fseek(file.get(), 0, SEEK_SET) != 0) return StorageError::io_failure;
    if (static_cast<std::uintmax_t>(size) > maximum) {
        return StorageError::too_large;
    }
    out.resize(static_cast<std::size_t>(size));
    const std::size_t read =
        out.empty() ? 0U : std::fread(out.data(), 1, out.size(), file.get());
    if (read != out.size()) {
        out.clear();
        return StorageError::io_failure;
    }
    return StorageError::none;
}

// One lock per save directory covers the quota check as well as publication.
// The OS releases it if the writer exits. Keep the lock file in place so all
// instances, including those already waiting, continue to lock the same file.
class SaveDirectoryLock final {
public:
    explicit SaveDirectoryLock(const fs::path& root) {
        const auto path = root / ".grandleon-write.lock";
#ifdef _WIN32
        handle_ = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
                             FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                             OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle_ != INVALID_HANDLE_VALUE) {
            OVERLAPPED range{};
            locked_ = LockFileEx(handle_, LOCKFILE_EXCLUSIVE_LOCK, 0, 1, 0, &range) != 0;
        }
#else
        descriptor_ = open(path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
        if (descriptor_ >= 0) {
            int result;
            do { result = flock(descriptor_, LOCK_EX); } while (result < 0 && errno == EINTR);
            locked_ = result == 0;
        }
#endif
    }

    ~SaveDirectoryLock() {
#ifdef _WIN32
        if (handle_ != INVALID_HANDLE_VALUE) CloseHandle(handle_);
#else
        if (descriptor_ >= 0) close(descriptor_);
#endif
    }

    SaveDirectoryLock(const SaveDirectoryLock&) = delete;
    SaveDirectoryLock& operator=(const SaveDirectoryLock&) = delete;
    [[nodiscard]] bool locked() const noexcept { return locked_; }

private:
#ifdef _WIN32
    HANDLE handle_{INVALID_HANDLE_VALUE};
#else
    int descriptor_{-1};
#endif
    bool locked_{};
};

}  // namespace

FilesystemSlotStorage::FilesystemSlotStorage(std::string root)
    : FilesystemSlotStorage(std::move(root), StorageBudget{1U << 20U, 64U << 20U, 256U}) {}

FilesystemSlotStorage::FilesystemSlotStorage(std::string root, StorageBudget budget)
    : root_(std::move(root)), budget_(budget) {
    std::error_code code;
    fs::create_directories(fs::u8path(root_), code);
    available_ = fs::is_directory(fs::u8path(root_), code);
}

StorageError FilesystemSlotStorage::write(
    std::string_view slot,
    const std::vector<std::uint8_t>& bytes
) {
    if (!is_valid_slot_name(slot)) {
        return StorageError::invalid_slot_name;
    }
    if (!available_) {
        return StorageError::unavailable;
    }
    if (bytes.size() > budget_.maximum_slot_bytes) return StorageError::too_large;
    const SaveDirectoryLock lock(fs::u8path(root_));
    if (!lock.locked()) return StorageError::io_failure;
    return write_locked(slot, bytes);
}

StorageError FilesystemSlotStorage::import_slots_once(
    std::string_view marker,
    const std::vector<std::pair<std::string, std::vector<std::uint8_t>>>& candidates
) {
    if (!is_valid_slot_name(marker) || std::any_of(
            candidates.begin(), candidates.end(), [marker](const auto& candidate) {
                return !is_valid_slot_name(candidate.first) || candidate.first == marker;
            })) {
        return StorageError::invalid_slot_name;
    }
    if (!available_) return StorageError::unavailable;
    const SaveDirectoryLock lock(fs::u8path(root_));
    if (!lock.locked()) return StorageError::io_failure;
    const auto marker_status = slot_file_status(path_of(root_, marker));
    if (marker_status != StorageError::not_found) return marker_status;
    for (const auto& [slot, bytes] : candidates) {
        const auto status = slot_file_status(path_of(root_, slot));
        if (status == StorageError::none) continue;
        if (status != StorageError::not_found) return status;
        const auto result = write_locked(slot, bytes);
        if (result != StorageError::none) return result;
    }
    return write_locked(marker, {});
}

StorageError FilesystemSlotStorage::write_locked(
    std::string_view slot, const std::vector<std::uint8_t>& bytes
) {
    if (bytes.size() > budget_.maximum_slot_bytes) return StorageError::too_large;
    const std::vector<std::string> existing = slots();
    const bool replacing =
        std::find(existing.begin(), existing.end(), std::string(slot)) != existing.end();
    if (!replacing && existing.size() >= budget_.maximum_slots) {
        return StorageError::out_of_space;
    }
    std::size_t total = bytes.size();
    for (const std::string& name : existing) {
        if (name == slot) {
            continue;
        }
        std::error_code code;
        const std::uintmax_t size = fs::file_size(path_of(root_, name), code);
        if (!code) {
            total += static_cast<std::size_t>(size);
        }
    }
    if (total > budget_.maximum_total_bytes) {
        return StorageError::out_of_space;
    }

    return write_file_atomically(path_of(root_, slot), bytes) == AtomicWriteError::none
        ? StorageError::none : StorageError::io_failure;
}

StorageRead FilesystemSlotStorage::read(std::string_view slot) const {
    StorageRead result;
    if (!is_valid_slot_name(slot)) {
        result.error = StorageError::invalid_slot_name;
        return result;
    }
    if (!available_) {
        result.error = StorageError::unavailable;
        return result;
    }
    const fs::path path = path_of(root_, slot);
    result.error = slot_file_status(path);
    if (result.error != StorageError::none) return result;
    result.error =
        read_whole_file(path, budget_.maximum_slot_bytes, result.bytes);
    return result;
}

bool FilesystemSlotStorage::contains(std::string_view slot) const {
    if (!is_valid_slot_name(slot) || !available_) {
        return false;
    }
    std::error_code code;
    return fs::is_regular_file(path_of(root_, slot), code);
}

StorageError FilesystemSlotStorage::erase(std::string_view slot) {
    if (!is_valid_slot_name(slot)) {
        return StorageError::invalid_slot_name;
    }
    if (!available_) {
        return StorageError::unavailable;
    }
    const SaveDirectoryLock lock(fs::u8path(root_));
    if (!lock.locked()) return StorageError::io_failure;
    const fs::path path = path_of(root_, slot);
    std::error_code code;
    const auto status = slot_file_status(path);
    if (status != StorageError::none) return status;
    return fs::remove(path, code) && !code ? StorageError::none
                                           : StorageError::io_failure;
}

std::vector<std::string> FilesystemSlotStorage::slots() const {
    std::vector<std::string> names;
    if (!available_) {
        return names;
    }
    std::error_code code;
    fs::directory_iterator entries(fs::u8path(root_), code);
    if (code) {
        return names;
    }
    for (const fs::directory_entry& entry : entries) {
        if (!entry.is_regular_file(code)) {
            continue;
        }
        const std::string name = entry.path().filename().u8string();
        if (name.size() <= file_suffix.size() ||
            name.compare(
                name.size() - file_suffix.size(), file_suffix.size(), file_suffix
            ) != 0) {
            continue;
        }
        // A staged write in progress, or a file somebody dropped in by hand.
        // The directory belongs to this adapter, but it is a directory: it says
        // what it recognises rather than assuming everything in it is a slot.
        const std::string stem = name.substr(0, name.size() - file_suffix.size());
        if (!is_valid_slot_name(stem)) {
            continue;
        }
        names.push_back(stem);
    }
    // The directory order is whatever the host gave; the interface promises
    // ascending.
    std::sort(names.begin(), names.end());
    return names;
}

}  // namespace grandleon::storage
