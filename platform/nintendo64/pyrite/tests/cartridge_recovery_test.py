#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Exercise the ROM's settings codec and recovery with an injectable slot."""
from pathlib import Path
import subprocess
import tempfile


source = (Path(__file__).resolve().parents[1] / "project/src/user/ProjectBoard.cpp").read_text()
begin = source.index("void save_user_settings() {")
end = source.index("void apply_audio_setting()", begin)
harness = r"""
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace storage {
enum class StorageError { none, fault };
struct StorageRead {
    std::vector<std::uint8_t> bytes;
    explicit operator bool() const { return true; }
};
}
struct Slot {
    storage::StorageRead saved;
    bool fail{};
    bool contains(std::string_view) const { return !saved.bytes.empty(); }
    auto read(std::string_view) const { return saved; }
    auto write(std::string_view, const std::vector<std::uint8_t>& bytes) {
        if (fail) return storage::StorageError::fault;
        saved.bytes = bytes;
        return storage::StorageError::none;
    }
};
struct { std::optional<Slot> saves; struct { int package() { return 0; } } runtime; } board;
struct { bool reduced_motion{}, enabled{}; } combat;
struct { bool settings_save_failed{}, close_view_override{}; } shell;
unsigned music_volume{}, effects_volume{}, board_zoom{};
bool debug_hud{};
std::string selected_language;
constexpr std::string_view kSettingsSlot = "pyrite_settings";
constexpr std::array<std::uint8_t, 3> kSettingsMagic{'P','Y','S'};
constexpr std::array<int, 3> kBoardZoomScale{};
namespace pr { const char* source_language(int) { return "en"; } }
auto game_languages() { return std::array<std::string_view, 2>{"en","es"}; }
void debugf(const char*, unsigned) {}
""" + source[begin:end] + r"""
int main() {
    auto& slot = board.saves.emplace();
    for (unsigned version = 1; version <= 4; ++version) {
        combat = {}; shell = {};
        slot.saved.bytes = {'P','Y','S',static_cast<std::uint8_t>(version),15};
        if (version >= 2) slot.saved.bytes.insert(slot.saved.bytes.end(), {2,'e','s'});
        if (version >= 3) slot.saved.bytes.insert(slot.saved.bytes.end(), {25,75});
        if (version == 4) slot.saved.bytes.push_back(2);
        load_user_settings();
        assert(combat.enabled && combat.reduced_motion && shell.close_view_override);
        assert(selected_language == (version == 1 ? "en" : "es"));
        if (version >= 3) assert(music_volume == 25 && effects_volume == 75);
        if (version == 4) assert(board_zoom == 2);
    }
    slot.saved.bytes.pop_back();
    shell = {}; combat = {};
    load_user_settings();
    assert(!combat.enabled && !combat.reduced_motion && !shell.close_view_override);
    save_user_settings();
    assert(slot.saved.bytes[3] == 5);
    combat.enabled = true; // Authored default changes on the next launch.
    load_user_settings();
    assert(combat.enabled);
    shell.close_view_override = true;
    combat.enabled = false;
    const auto old = slot.saved.bytes;
    slot.fail = true;
    save_user_settings();
    assert(shell.settings_save_failed && slot.saved.bytes == old);
    slot.fail = false;
    save_user_settings();
    combat.enabled = true;
    load_user_settings();
    assert(!shell.settings_save_failed && !combat.enabled);
}
"""
def test_settings_codec():
    with tempfile.TemporaryDirectory(prefix="grandleon-n64-settings-") as tmp:
        cpp = Path(tmp) / "settings.cpp"
        binary = Path(tmp) / "settings"
        cpp.write_text(harness)
        subprocess.run(["c++", "-std=c++20", "-Wall", "-Werror", str(cpp), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)


if __name__ == "__main__":
    test_settings_codec()
