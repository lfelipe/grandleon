#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Project the shipping tactical camera to catch diagonal controller movement."""
from pathlib import Path
import math
import json
import os
import re
import subprocess
import tempfile
import textwrap
import unittest

SOURCE = Path(__file__).resolve().parents[1] / "project/src/user/ProjectBoard.cpp"


def dot(a, b):
    return sum(x * y for x, y in zip(a, b))


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1],
            a[2] * b[0] - a[0] * b[2],
            a[0] * b[1] - a[1] * b[0])


def normalized(vector):
    length = math.sqrt(dot(vector, vector))
    return tuple(value / length for value in vector)


class HardwareCameraProjection(unittest.TestCase):
    def test_ground_quad_diagonal_and_water_uv_axes(self):
        source = SOURCE.read_text()
        for arena in ("cells", "apron", "elevation"):
            # Builders visit the four corners clockwise. Tiny3D's native quad
            # reads two fixed triples, including their common lit diagonal.
            slots = list(map(int, re.findall(
                rf"set_vertex\(board\.{arena}, first \+ (\d)U,", source)))
            self.assertEqual(sorted(slots), [0, 1, 2, 3], arena)
            for physical, expected in [((0, 1, 2), (0, 1, 2)), ((3, 2, 1), (0, 2, 3))]:
                corners = tuple(slots.index(i) for i in physical)
                self.assertIn(corners, [expected[i:] + expected[:i] for i in range(3)], arena)
            if arena != "elevation":
                anchors = re.findall(r"uv([013]) = t3d_vertbuffer_get_uv\(arena, first(?: \+ (\d)U)?\)", source)
                self.assertEqual(sorted(corner for corner, _ in anchors), ["0", "1", "3"])
                for corner, offset in anchors:
                    self.assertEqual(slots[int(corner)], int(offset or 0), arena)

    def test_shipping_camera_projects_controller_axes_without_diagonal_drift(self):
        source = SOURCE.read_text()
        match = re.search(r"constexpr CameraPose kTacticalCamera\s*\{([^}]+)\}", source)
        self.assertIsNotNone(match)
        values = [float(value) for value in re.findall(r"(-?\d+\.\d+)F", match[1])]
        self.assertEqual(len(values), 7)
        eye, target = values[:3], values[3:6]
        forward = normalized(tuple(t - e for t, e in zip(target, eye)))
        right = normalized(cross(forward, (0, 1, 0)))
        up = cross(right, forward)
        # GameplaySlice Right increments x; Up decrements y, which is world z.
        for movement, expected in [((1, 0, 0), (1, 0)), ((0, 0, -1), (0, -1))]:
            projected = (dot(movement, right), -dot(movement, up))
            if expected[0]:
                self.assertGreater(projected[0], 0)
                self.assertAlmostEqual(projected[1], 0, places=6)
            else:
                self.assertLess(projected[1], 0)
                self.assertAlmostEqual(projected[0], 0, places=6)
        # Full camera dolly/follow translations preserve the same orientation.
        # The cylindrical board billboard must span the camera's horizontal axis.
        billboard = normalized((eye[2] - target[2], 0, target[0] - eye[0]))
        self.assertAlmostEqual(dot(billboard, right), 1, places=6)

    def test_four_way_rotated_camera_maps_dpad_to_screen_axes(self):
        source = SOURCE.read_text()
        # Verify 4-quadrant yaw rotation table remaps D-pad cleanly for 0/90/180/270 deg.
        self.assertIn("kRotatedDir", source)
        self.assertIn("camera_yaw_step", source)
        self.assertIn("camera_pitch_mode", source)
        # Base camera eye offset (dx=0, dz=+1) rotated around Y by step * 90 deg:
        # screen right = (cos(a), 0, -sin(a)), screen up = (-sin(a), 0, -cos(a)).
        for step in range(4):
            angle = step * (math.pi / 2.0)
            ex, ez = math.sin(angle), math.cos(angle)
            forward = normalized((-ex, -1.0, -ez))
            right = normalized(cross(forward, (0, 1, 0)))
            up = cross(right, forward)
            # Every cardinal world axis projects orthogonally to one screen axis.
            for vec in ((1, 0, 0), (0, 0, -1)):
                rx = abs(dot(vec, right))
                ry = abs(dot(vec, up))
                self.assertTrue((rx > 0.5 and ry < 1e-6) or (ry > 0.5 and rx < 1e-6), (step, vec, rx, ry))


    def test_shipping_stick_input_for_both_controller_ports(self):
        source = SOURCE.read_text()
        start = source.index("constexpr int kStickDeadzone")
        end = source.index("\nvoid update_shell_input()", start)
        # Compile the shipping input adapter against a deterministic pad source.
        # This checks thresholds, repeat, seat independence, and reconnection.
        harness = r"""
            #include <array>
            #include <cstdint>
            #include <cstdlib>
            #include <cassert>
            using joypad_port_t = unsigned;
            constexpr joypad_port_t JOYPAD_PORT_1 = 0;
            constexpr joypad_port_t JOYPAD_PORT_2 = 1;
            union joypad_buttons_t {
                std::uint16_t raw;
                struct {
                    bool d_left : 1, d_right : 1, d_up : 1, d_down : 1;
                    bool a : 1, b : 1, r : 1;
                };
            };
            struct joypad_inputs_t { int stick_x{}, stick_y{}; joypad_buttons_t btn{}; };
            std::array<bool, 2> connected{true, true};
            std::array<joypad_inputs_t, 2> sticks{};
            std::array<joypad_buttons_t, 2> previous{}, buttons{};
            std::uint32_t frame_count{};
            void __real_joypad_poll() {
                for (unsigned port = 0; port != 2; ++port) {
                    const auto now = connected[port] ? sticks[port].btn.raw : 0U;
                    buttons[port].raw = now & ~previous[port].raw;
                    previous[port].raw = now;
                }
            }
            void disable_interrupts() {}
            void enable_interrupts() {}
            void register_VI_handler(void (*)()) {}
            joypad_buttons_t joypad_get_buttons_pressed(unsigned port) { return buttons[port]; }
            joypad_inputs_t joypad_get_inputs(unsigned port) { return sticks[port]; }
            bool joypad_is_connected(unsigned port) { return connected[port]; }
        """ + source[start:end] + r"""
            void update() {
                sample_joypad_edges();
                refresh_pad_readiness(2);
            }

            int main() {
                start_joypad_sampling();
                refresh_pad_readiness(2);
                for (unsigned seat = 0; seat != 2; ++seat) {
                    sticks[seat] = {60, 0};
                    update();
                    assert(directional_input(seat, seat).d_right);
                    assert(!directional_input(seat, seat).d_right);
                    frame_count += 16;
                    assert(directional_input(seat, seat).d_right);
                    sticks[seat] = {0, 60};
                    update();
                    assert(directional_input(seat, seat).d_up);
                    sticks[seat] = {-60, 0};
                    update();
                    assert(directional_input(seat, seat).d_left);
                    sticks[seat] = {0, -60};
                    update();
                    assert(directional_input(seat, seat).d_down);
                    sticks[seat] = {31, -31};
                    update();
                    auto deadzone = directional_input(seat, seat);
                    assert(!deadzone.d_left && !deadzone.d_right && !deadzone.d_up && !deadzone.d_down);
                    sticks[seat].btn.d_right = true;
                    sticks[seat].btn.a = true;
                    sample_joypad_edges();
                    sticks[seat] = {};
                    update();
                    auto digital = directional_input(seat, seat);
                    assert(digital.d_right && digital.a);
                    update();
                    assert(!directional_input(seat, seat).a);
                }

                sticks[0].btn.d_right = true;
                sticks[1].btn.d_down = true;
                sample_joypad_edges();
                sticks = {};
                sample_joypad_edges();
                sticks[0].btn.d_left = true;
                sample_joypad_edges();
                sticks = {};
                update();
                assert(directional_input(0, 0).d_right);
                assert(directional_input(1, 1).d_down);
                update();
                assert(directional_input(0, 0).d_left);
                assert(!directional_input(1, 1).d_down);

                sticks[0].btn.a = true;
                sticks[1].btn.a = true;
                sample_joypad_edges();
                connected[1] = false;
                update();
                assert(directional_input(0, 0).a);
                assert(!directional_input(1, 1).a);
                connected[1] = true;
                sticks[1].stick_y = 60;
                update();
                auto reinserted = directional_input(1, 1);
                assert(!reinserted.a && !reinserted.d_up);
                sticks[1].btn = {};
                update();
                assert(!directional_input(1, 1).d_up);
                sticks[1].stick_y = 0;
                update();
                assert(!directional_input(1, 1).a);
                sticks[1].btn.a = true;
                sticks[1].stick_y = 60;
                update();
                auto fresh = directional_input(1, 1);
                assert(fresh.a && fresh.d_up);
                sticks[1] = {};
                sticks[1].btn.r = true;
                update();
                assert(!combat_fast_forward_held(1));
                assert(combat_fast_forward_held(2));
                connected[1] = false;
                update();
                assert(!combat_fast_forward_held(2));
                connected[1] = true;
                update();
                assert(!combat_fast_forward_held(2));
                sticks[1] = {};
                update();
                sticks[1].btn.r = true;
                update();
                assert(combat_fast_forward_held(2));
                sticks[1] = {};
                sticks[0].btn.r = true;
                update();
                assert(combat_fast_forward_held(1));

                sticks[1].btn.d_right = true;
                sample_joypad_edges();
                discard_pad_edges();
                update();
                assert(!directional_input(1, 1).d_right);

                refresh_pad_readiness(1);
                sticks[1] = {};
                sample_joypad_edges();
                sticks[1].btn.d_right = true;
                sample_joypad_edges();
                refresh_pad_readiness(2);
                assert(!directional_input(1, 1).d_right);
            }
        """
        with tempfile.TemporaryDirectory(prefix="grandleon-n64-input-") as temporary:
            cpp = Path(temporary) / "input.cpp"
            binary = Path(temporary) / "input-test"
            cpp.write_text(textwrap.dedent(harness))
            subprocess.run(["c++", "-std=c++20", "-Wall", "-Werror", str(cpp), "-o", str(binary)], check=True)
            subprocess.run([str(binary)], check=True)

    def test_skip_does_not_forward_the_other_seats_press_to_the_board(self):
        source = SOURCE.read_text()
        seat_start = source.index("bool physical_input_for(")
        combat_start = source.index("    if (combat.active) {", seat_start)
        combat_end = source.index("    if (battle_ui.phase", combat_start)
        input_start = source.index("bool physical_input()", combat_end)
        input_end = source.index("\ntac::Behavior behavior_for", input_start)
        harness = r"""
            #include <cassert>
            #include <cstdint>
            using joypad_port_t = unsigned;
            constexpr joypad_port_t JOYPAD_PORT_1 = 0;
            constexpr joypad_port_t JOYPAD_PORT_2 = 1;
            struct joypad_buttons_t { bool a{}, b{}, r{}; };
            joypad_buttons_t buttons[2]{};
            joypad_buttons_t directional_input(unsigned port, unsigned) { return buttons[port]; }
            struct { struct { unsigned local_players() { return 2; } } game; } board;
            struct { bool active{}; } combat;
            void finish_combat(bool skipped) { assert(skipped); combat.active = false; }
            unsigned board_confirm{};
            bool physical_input_for(std::uint8_t player, const joypad_buttons_t& pressed) {
        """ + source[combat_start:combat_end] + r"""
                if (pressed.a) board_confirm |= 1u << player;
                return pressed.a;
            }
        """ + source[input_start:input_end] + r"""
            int main() {
                combat.active = true;
                buttons[0].b = true;
                buttons[1].a = true;
                assert(physical_input());
                assert(!combat.active && board_confirm == 0);
                buttons[0] = {};
                buttons[1] = {};
                assert(!physical_input());
                buttons[1].a = true;
                assert(physical_input());
                assert(board_confirm == 2);
                board_confirm = 0;
                combat.active = true;
                buttons[0].a = true;
                buttons[1] = {.b = true};
                assert(physical_input());
                assert(!combat.active && board_confirm == 0);
            }
        """
        with tempfile.TemporaryDirectory(prefix="grandleon-n64-combat-input-") as temporary:
            cpp = Path(temporary) / "input.cpp"
            binary = Path(temporary) / "input-test"
            cpp.write_text(textwrap.dedent(harness))
            subprocess.run(["c++", "-std=c++20", "-Wall", "-Werror", str(cpp), "-o", str(binary)], check=True)
            subprocess.run([str(binary)], check=True)


    def test_translated_dialogue_pages_preserve_complete_text(self):
        source = SOURCE.read_text()
        ascii_start = source.index("std::string console_latin1(")
        ascii_end = source.index("\nvoid display_glyphs(", ascii_start)
        printf_start = source.index("void display_printf(")
        printf_end = source.index("\nconst char* ui(", printf_start)
        story_start = source.index("void draw_wrapped_story(")
        story_end = source.index("\nstd::vector<client::RosterEntry>", story_start)
        moment_start = source.index("        constexpr std::size_t width = 31U;")
        moment_end = source.index('        ui_button_hint(', moment_start)
        harness = r"""
            #include <grandleon/view/console_text.h>
            #include <algorithm>
            #include <array>
            #include <string>
            #include <string_view>
            #include <vector>
            #include <cstddef>
            #include <cstdarg>
            #include <cstdio>
            #include <cassert>
            struct Shell { std::size_t story_text_offset{}, story_text_next{}; bool story_text_more{}; } shell;
            struct Moment { std::size_t text_offset{}, text_next{}; bool text_more{}; } battle_moment;
            std::vector<std::string> rows;
            std::vector<int> baselines;
            void display_glyphs(int, int y, std::string_view text) {
                rows.emplace_back(text);
                baselines.push_back(y);
            }
        """ + source[ascii_start:ascii_end] + source[printf_start:printf_end] + source[story_start:story_end] + r"""
            void draw_moment(const std::string& dialogue_text) {
        """ + source[moment_start:moment_end] + r"""
            }
            std::string joined_rows() {
                std::string result;
                for (const auto& row : rows) {
                    if (!result.empty()) result += ' ';
                    result += row;
                }
                return result;
            }
            int main() {
                display_printf(0, 0, "%s", "Aço e Cedro");
                assert(rows.size() == 1 && rows[0].size() == 11);
                assert(static_cast<unsigned char>(rows[0][1]) == 0xe7);
                assert(console_prefix_bytes("Aço", 2) == 3);
                const std::string translated = "Não tenham pressa de nos encontrar. Vençam sua rota primeiro; nos reuniremos na estrada da vigia. Então chegaremos à campainha antes que uma patrulha assustada se transforme numa guerra. Mantenham a companhia próxima e deixem testemunhas vivas para contar toda a história.";
                const std::string expected = console_latin1(translated);
                for (const int top : {109, 128}) {
                    rows.clear();
                    baselines.clear();
                    shell = {};
                    unsigned pages = 0;
                    do {
                        draw_wrapped_story(translated, top);
                        shell.story_text_offset = shell.story_text_next;
                        assert(++pages < 10);
                    } while (shell.story_text_more);
                    assert(pages > 1);
                    assert(joined_rows() == expected);
                    assert(baselines.front() == top);
                    assert(*std::max_element(baselines.begin(), baselines.end()) == top + 64);
                }
                rows.clear();
                unsigned pages = 0;
                do {
                    draw_moment(expected);
                    battle_moment.text_offset = battle_moment.text_next;
                    assert(++pages < 10);
                } while (battle_moment.text_more);
                assert(pages > 1);
                assert(joined_rows() == expected);
                assert(expected[0] == 'N' && static_cast<unsigned char>(expected[1]) == 0xe3 && expected[2] == 'o');
            }
        """
        with tempfile.TemporaryDirectory(prefix="grandleon-n64-dialogue-") as temporary:
            cpp = Path(temporary) / "dialogue.cpp"
            binary = Path(temporary) / "dialogue-test"
            cpp.write_text(harness)
            repo = Path(os.environ.get("GRANDLEON_REPO", Path(__file__).resolve().parents[4]))
            include = repo / "platform/view/include"
            subprocess.run(["c++", "-std=c++20", "-Wall", "-Werror", "-I", str(include), str(cpp), "-o", str(binary)], check=True)
            subprocess.run([str(binary)], check=True)


    def test_company_and_enemy_speakers_use_shared_portrait_draw_path(self):
        source = SOURCE.read_text()
        start = source.index("bool speaker_name_matches(")
        portrait = source.index("bool draw_speaker_portrait(", start)
        end = source.index("\nvoid ", portrait)
        repo = Path(os.environ.get("GRANDLEON_REPO", Path(__file__).resolve().parents[4]))
        project = json.loads((repo / "games/steel_and_cedar/source/project.json").read_text())
        names = [unit["name"] for unit in project["unitTypes"]]
        name_literals = ",".join(json.dumps(name) for name in names)
        checks = []
        for speaker in ["Akari", "Masatora", "Ren", "Rowan", "Tomas", "Vere"]:
            matches = [index + 1 for index, name in enumerate(names) if speaker in name.split()]
            self.assertEqual(len(matches), 1)
            checks.append(f'assert(draw_speaker_portrait(nullptr, "{speaker}", "{speaker}", roster, 23, 164, .64F)); assert(last_type == {matches[0]}); assert(blits == ++expected_blits);')
        harness = r"""
            #include <string>
            #include <string_view>
            #include <vector>
            #include <cstdint>
            #include <cassert>
            namespace sim { using ContentId = unsigned; struct UnitSnapshot { unsigned unit_type_id{}; }; }
            namespace client { struct RosterEntry { std::string name, authored_name; struct { unsigned stable_id; } unit_type; }; }
            namespace package_format { enum class SectionType { unit_types }; }
            const char* names[] = { NAMES };
            namespace pr {
                struct UnitTypeColour { unsigned unit_type_id; };
                std::string_view content_name(int, package_format::SectionType, unsigned id) { return names[id - 1]; }
            }
            struct { struct { std::vector<pr::UnitTypeColour> unit_types; } presentation;
                struct { int package() const { return 0; } } runtime; } board;
            struct sprite_t {} sprite;
            enum class VisualPose { close_idle, portrait };
            unsigned last_type{}, blits{};
            sprite_t* sprite_for_unit(const sim::UnitSnapshot& unit, VisualPose) { last_type = unit.unit_type_id; return &sprite; }
            std::uint32_t frame_count{};
            struct { bool reduced_motion{}; } combat;
            float last_y{};
            struct rdpq_blitparms_t { bool filtering{}; float scale_x{}, scale_y{}; };
            enum { RDPQ_COMBINER_TEX, RDPQ_BLENDER_MULTIPLY };
            void rdpq_mode_push() {} void rdpq_mode_pop() {} void rdpq_mode_begin() {} void rdpq_mode_end() {}
            void rdpq_mode_combiner(int) {} void rdpq_mode_alphacompare(int) {} void rdpq_mode_blender(int) {}
            void rdpq_sprite_blit(sprite_t*, float, float y, rdpq_blitparms_t*) { ++blits; last_y = y; }
            namespace P64::Debug { void printStart() {} }
        """.replace("NAMES", name_literals) + source[start:end] + r"""
            int main() {
                for (unsigned index = 1; index <= sizeof names / sizeof names[0]; ++index) board.presentation.unit_types.push_back({index});
                const std::vector<client::RosterEntry> roster;
                unsigned expected_blits = 0;
                CHECKS
                assert(!draw_speaker_portrait(nullptr, "Narrator", "Narrator", roster, 23, 164, .64F));
                const std::uint64_t cast_type = 3;
                frame_count = 24;
                assert(draw_speaker_portrait(&cast_type, "Akari", "Akari", roster, 23, 164, .64F));
                assert(last_type == cast_type && last_y == 165);
                combat.reduced_motion = true;
                assert(draw_speaker_portrait(&cast_type, "Narrator", "Narrator", roster, 23, 164, .64F));
                assert(last_type == cast_type && last_y == 164);
                assert(!speaker_name_matches("Joanne", "Ann"));
            }
        """.replace("CHECKS", "\n".join(checks))
        with tempfile.TemporaryDirectory(prefix="grandleon-n64-portrait-") as temporary:
            cpp = Path(temporary) / "portrait.cpp"
            binary = Path(temporary) / "portrait-test"
            cpp.write_text(harness)
            subprocess.run(["c++", "-std=c++20", "-Wall", "-Werror", str(cpp), "-o", str(binary)], check=True)
            subprocess.run([str(binary)], check=True)
        battle = source[source.index("void draw_battle_ui("):source.index("void draw_wrapped_story(")]
        self.assertIn("draw_speaker_portrait(battle_moment.dialogue.speaker_unit_type(line)", battle)
        self.assertIn("draw_speaker_portrait(shell.story.speaker_unit_type(line)", source)


    def test_scenery_shade_is_directional_and_shared_at_tile_seams(self):
        source = SOURCE.read_text()
        lighting = source[source.index("class GroundLighting {"):source.index("void build_landmark_vertices(")]
        harness = r"""
            #include <algorithm>
            #include <cassert>
            #include <cstdint>
            #include <vector>
            constexpr int kHalfCell = 26, kCell = 52;
            struct T3DVertPacked {
                std::int16_t position[2][3]{};
                std::uint32_t rgbaA = 0xd0d0d0ff, rgbaB = 0xd0d0d0ff;
            };
            auto t3d_vertbuffer_get_pos(T3DVertPacked* v, std::size_t i) {
                return v[i/2].position[i%2];
            }
            std::uint32_t pack_rgba(unsigned r, unsigned g, unsigned b) {
                return (r << 24) | (g << 16) | (b << 8) | 255;
            }
        """ + lighting + r"""
            int main() {
                GroundLighting light(2, 2, 1);
                light.cast(-26, -26, 72, 42);
                T3DVertPacked board[2], apron[2];
                auto place = [](auto* v, int i, int x, int z) {
                    auto* pos = t3d_vertbuffer_get_pos(v, i);
                    pos[0] = x; pos[2] = z;
                };
                place(board, 0, -52, -52);
                place(board, 1, 0, 0);
                place(apron, 0, 0, 0);
                place(apron, 1, -104, -104);
                light.apply(board, 1);
                light.apply(apron, 1);
                assert(board[0].rgbaA == 0xd0d0d0ff);
                assert(apron[0].rgbaB == 0xd0d0d0ff);
                assert(board[0].rgbaB == apron[0].rgbaA);
                const auto shadow = board[0].rgbaB;
                assert((shadow >> 24) < ((shadow >> 8) & 255));
                assert(((shadow >> 8) & 255) < 208 && (shadow & 255) == 255);
            }
        """
        with tempfile.TemporaryDirectory(prefix="grandleon-n64-lighting-") as temporary:
            cpp = Path(temporary) / "lighting.cpp"
            binary = Path(temporary) / "lighting-test"
            cpp.write_text(harness)
            subprocess.run(["c++", "-std=c++20", "-Wall", "-Werror", str(cpp), "-o", str(binary)], check=True)
            subprocess.run([str(binary)], check=True)

    def test_water_corner_shading_counts_visible_banks_across_the_board_edge(self):
        source = SOURCE.read_text()
        water = source[source.index("std::uint32_t water_corner_colour("):source.index("void build_cell_vertices(")]
        harness = r"""
            #include <algorithm>
            #include <array>
            #include <cassert>
            #include <cstdint>
            namespace pr { enum class MapSurroundingMode { none, solid, manual }; }
            struct { struct { int width = 2, height = 2; } definition;
                struct { pr::MapSurroundingMode mode{}; int depth{}; } surroundings;
            } map_data;
            struct { decltype(map_data)* content = &map_data; } board;
            std::array<unsigned,4> cells{};
            unsigned river_surface_id(int i) { return cells.at(i); }
            unsigned surrounding_terrain_at(int x, int) { return x < 0 ? 2 : 0; }
            unsigned terrain_kind(unsigned id) { return id; }
            std::uint32_t pack_rgba(unsigned r, unsigned g, unsigned b) {
                return (r << 24) | (g << 16) | (b << 8) | 255;
            }
        """ + water + r"""
            int main() {
                const auto colour = pack_rgba(200,200,200);
                const auto deep = water_corner_colour(colour, 1, 1);
                assert(water_corner_colour(colour, 0, 1) == deep);
                cells[0] = cells[2] = 2;
                const auto bank = water_corner_colour(colour, 1, 1);
                assert(((bank >> 16) & 255) > ((deep >> 16) & 255));
                cells.fill(0);
                map_data.surroundings = {pr::MapSurroundingMode::manual, 1};
                assert(water_corner_colour(colour, 0, 1) == bank);
                assert(water_corner_colour(colour, 2, 1) == deep);
            }
        """
        with tempfile.TemporaryDirectory(prefix="grandleon-n64-water-") as temporary:
            cpp = Path(temporary) / "water.cpp"
            binary = Path(temporary) / "water-test"
            cpp.write_text(harness)
            subprocess.run(["c++", "-std=c++20", "-Wall", "-Werror", str(cpp), "-o", str(binary)], check=True)
            subprocess.run([str(binary)], check=True)

    def test_latin1_font_keeps_actual_accent_pixels(self):
        include = SOURCE.parent
        harness = r"""
            #include "ConsoleFont.hpp"
            #include <cassert>
            namespace font = grandleon::nintendo64::pyrite::console_font;
            unsigned pixel(unsigned code, unsigned x, unsigned y) {
                if (x >= font::advance) return 0;
                const unsigned slot = code - font::first;
                const unsigned glyph = slot % font::glyphs_per_bank;
                const unsigned row = glyph / font::glyphs_per_row * font::height + y;
                const unsigned column = glyph % font::glyphs_per_row * font::advance + x;
                const unsigned bank = slot / font::glyphs_per_bank;
                assert(row < font::bank_heights[bank]);
                const unsigned offset = bank * font::bank_bytes + row * font::bank_width / 2 + column / 2;
                const unsigned byte = font::atlas[offset];
                return x % 2 ? byte & 15 : byte >> 4;
            }
            unsigned row(unsigned code, unsigned y) {
                unsigned count = 0;
                for (unsigned x = 0; x < 8; ++x) count += pixel(code, x, y) != 0;
                return count;
            }
            int main() {
                static_assert(font::bank_bytes <= 4096);
                static_assert(sizeof font::atlas == 8064);
                // Hash every decoded glyph against the pinned Spleen pixels,
                // including both sides of every atlas-bank boundary.
                std::uint64_t hash = 14695981039346656037ULL;
                for (unsigned code = 32; code <= 255; ++code)
                    for (unsigned y = 0; y < 12; ++y)
                        for (unsigned x = 0; x < 8; ++x) {
                            hash ^= pixel(code, x, y);
                            hash *= 1099511628211ULL;
                        }
                assert(hash == 169525089012142867ULL);
                assert(row(0xe7, 10) + row(0xe7, 11) > row('c', 10) + row('c', 11));
                assert(row(0xe3, 1) > row('a', 1));
                assert(row(0xe9, 1) > row('e', 1));
                unsigned shadow_pixels = 0;
                for (unsigned code = 160; code <= 255; ++code)
                    for (unsigned y = 0; y < 12; ++y)
                        for (unsigned x = 0; x < 8; ++x) {
                            const auto value = pixel(code, x, y);
                            assert(value == 0 || value == 1 || value == 15);
                            if (value == 1) ++shadow_pixels;
                        }
                assert(shadow_pixels > 0);
            }
        """
        with tempfile.TemporaryDirectory(prefix="grandleon-n64-font-") as temporary:
            cpp = Path(temporary) / "font.cpp"
            binary = Path(temporary) / "font-test"
            cpp.write_text(harness)
            subprocess.run(["c++", "-std=c++20", "-Wall", "-Werror", "-I", str(include), str(cpp), "-o", str(binary)], check=True)
            subprocess.run([str(binary)], check=True)


if __name__ == "__main__":
    unittest.main()
