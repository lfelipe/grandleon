// SPDX-License-Identifier: MIT
#include <grandleon/game_content/compiler.hpp>
#include <grandleon/game_content/source_project.hpp>
#include <grandleon/storage/atomic_file.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

namespace gc = grandleon::game_content;
namespace fs = std::filesystem;
namespace storage = grandleon::storage;

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr
            << "usage: grandleon_content_compile <project.json> <output.gpk>\n";
        return 64;
    }
    const auto source = fs::u8path(argv[1]);
    const auto destination = fs::u8path(argv[2]);
    std::ifstream input(source, std::ios::binary);
    if (!input) {
        std::cerr << "cannot open source project: " << argv[1] << '\n';
        return 66;
    }
    std::error_code filesystem_error;
    if (fs::equivalent(source, destination, filesystem_error)) {
        std::cerr << "output package refers to the source project: " << argv[2] << '\n';
        return 73;
    }
    const std::string json{
        std::istreambuf_iterator<char>(input),
        std::istreambuf_iterator<char>()
    };
    const auto parsed = gc::parse_source_project_json(json);
    if (!parsed) {
        for (const auto& diagnostic : parsed.diagnostics) {
            std::cerr << gc::source_diagnostic_name(diagnostic.code) << ": "
                      << diagnostic.path << ": " << diagnostic.detail << '\n';
        }
        return 65;
    }
    const auto compiled = gc::compile(parsed.source);
    if (!compiled) {
        for (const auto& diagnostic : compiled.diagnostics) {
            std::cerr << gc::diagnostic_name(diagnostic.code) << ": "
                      << diagnostic.path;
            if (diagnostic.related_id != 0) {
                std::cerr << " (id " << diagnostic.related_id << ')';
            }
            std::cerr << '\n';
        }
        return 65;
    }
    const auto published = storage::write_file_atomically(destination, compiled.package);
    if (published == storage::AtomicWriteError::create_failed) {
        std::cerr << "cannot open output package: " << argv[2] << '\n';
        return 73;
    }
    if (published == storage::AtomicWriteError::publish_failed) {
        std::cerr << "cannot write output package: " << argv[2] << '\n';
        return 74;
    }
    std::cout << "compiled " << argv[1] << " -> " << argv[2] << " ("
              << compiled.package.size() << " bytes)\n";
    return 0;
}
