"""Godot-derived settlement models for both console engines."""
import hashlib
import json
from pathlib import Path
import re
import struct
from stone_keep import face_normal, lit_colour
from scenery_style import FOREST_PALETTES, HOUSE_FAMILIES
from landscape_paint import shade_model

SETTLEMENT_KINDS = ("village_house", "abandoned_cart", "village_well", "watchtower", "walled_garden", "town_wall", "town_wall_join")

CASTLE_KINDS = ("castle_wall_horizontal", "castle_wall_vertical", "castle_wall_join", "castle_door", "castle_dais", "castle_roof", "visual_cover")

KINDS = SETTLEMENT_KINDS + ("orchard_bell",) + tuple(f"signal_beacon_{v}" for v in range(6)) + tuple(f"watch_ruin_{edge}_{v}" for edge in range(4) for v in range(2)) + tuple(f"orchard_tree_{v}" for v in range(4)) + CASTLE_KINDS

BOARD_GEOMETRY_ROOTS = (
    "_detect_cluster_landmarks", "_build_cluster_landmarks",
    "_build_natural_tile", "_configure_visual_visibility",
)
SCRIPTS = Path("platform/godot/project/scripts")
BOARD_SOURCE = SCRIPTS / "board_view_3d.gd"
SETTLEMENT_SOURCE = SCRIPTS / "settlement_scenery.gd"
NATURE_SOURCE = SCRIPTS / "natural_scenery.gd"
GEOMETRY_FILES = tuple(SCRIPTS / name for name in (
    "stone_keep.gd", "scenery_style.gd", "terrain_scene_selector.gd",
)) + (Path("platform/godot/project/content/scenery_style.json"),)


def source_hash(path: Path) -> str:
    return hashlib.sha256(path.read_text(encoding="utf-8").encode()).hexdigest()


def board_geometry_hash(text: str) -> str:
    declarations = list(re.finditer(r"(?m)^(?:func|static func|const|var) ([A-Za-z_][A-Za-z0-9_]*)\b", text))
    code = {
        entry[1]: text[entry.start():declarations[index + 1].start() if index + 1 < len(declarations) else len(text)].strip()
        for index, entry in enumerate(declarations)
    }
    pending = set(BOARD_GEOMETRY_ROOTS)
    if not pending <= code.keys():
        raise ValueError("settlement board geometry or placement entry point is missing")
    visited = set()
    while pending:
        name = pending.pop()
        visited.add(name)
        references = set(re.findall(r"[A-Za-z_][A-Za-z0-9_]*", code[name]))
        pending.update((references & code.keys()) - visited)
    rules = "\n".join(code[name] for name in sorted(visited))
    return hashlib.sha256(rules.encode()).hexdigest()


def geometry_fingerprint(repo: Path) -> str:
    # These scripts supply placement, primitive dimensions and transforms to
    # the board builders while settlement and orchard meshes are stamped below.
    inputs = [board_geometry_hash((repo / BOARD_SOURCE).read_text(encoding="utf-8"))]
    inputs.extend(source_hash(repo / dependency) for dependency in GEOMETRY_FILES)
    return hashlib.sha256("".join(inputs).encode()).hexdigest()


def stamp_generated_models(repo: Path, path: Path) -> None:
    data = json.loads(path.read_text(encoding="utf-8"))
    godot_root = Path("platform/godot/project")
    geometry_sources = {dependency.relative_to(godot_root).as_posix(): source_hash(repo / dependency)
                        for dependency in GEOMETRY_FILES}
    if (data.get("schema") != "grandleon.settlement.v1"
            or data.get("board_sha256") != source_hash(repo / BOARD_SOURCE)
            or data.get("source_sha256") != source_hash(repo / SETTLEMENT_SOURCE)
            or data.get("nature_sha256") != source_hash(repo / NATURE_SOURCE)
            or data.get("geometry_sources") != geometry_sources):
        raise ValueError("exported models do not match the source tree")
    del data["board_sha256"]
    del data["geometry_sources"]
    data["geometry_sha256"] = geometry_fingerprint(repo)
    path.write_text(json.dumps(data, separators=(",", ":"), sort_keys=True) + "\n", encoding="utf-8")


def load_models(repo: Path, theme: int = 0) -> dict:
    data = json.loads((repo / "platform/console_art/settlement_scenery.json").read_text())
    if data.get("schema") != "grandleon.settlement.v1" or data.get("source_sha256") != source_hash(repo / SETTLEMENT_SOURCE):
        raise ValueError("settlement models are stale; regenerate with export_settlement_scenery.gd")
    if data.get("geometry_sha256") != geometry_fingerprint(repo):
        raise ValueError("campaign landmarks are stale; regenerate and stamp the Godot geometry export")
    if data.get("nature_sha256") != source_hash(repo / NATURE_SOURCE):
        raise ValueError("orchard models are stale; regenerate with export_settlement_scenery.gd")
    models = data["models"]
    if theme:
        _, tones, tips = FOREST_PALETTES[theme]
        for index, tone in enumerate(tones):
            for part in models[f"orchard_tree_{index}"]:
                red, green, blue = part["colour"]
                if green > max(red, blue):
                    part["colour"] = [value + tip // 3 for value, tip in zip(tone, tips)]
    return models


def watch_ruin_topology(ruins):
    topology = {}
    for cell in ruins:
        if cell in topology:
            continue
        component = [cell]
        seen = {cell}
        for x, y in component:
            for neighbour in ((x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1)):
                if neighbour in ruins and neighbour not in seen:
                    seen.add(neighbour)
                    component.append(neighbour)
        centre_x = sum(tile[0] for tile in component)
        centre_y = sum(tile[1] for tile in component)
        for x, y in component:
            horizontal = (x - 1, y) in seen or (x + 1, y) in seen
            vertical = (x, y - 1) in seen or (x, y + 1) in seen
            edges = []
            if horizontal or not vertical:
                edges.append(0 if y * len(component) <= centre_y else 1)
            if vertical:
                edges.append(2 if x * len(component) <= centre_x else 3)
            topology[x, y] = edges
    return topology


def placements(identities: list[int], width: int, height: int, content_id) -> list[tuple]:
    """Recognise complete footprints; never substitute mountain shapes."""
    by_id = {content_id("mountain_" + kind): kind for kind in SETTLEMENT_KINDS}
    for family in HOUSE_FAMILIES[1:]:
        by_id[content_id(f"mountain_{family}_house")] = f"{family}_house"
    by_id[content_id("mountain_ancient_grove")] = "ancient_grove"
    consumed = set()
    result = []
    watch_id = content_id("ruins_watch_ruin")
    watch_cells = {(index % width, index // width) for index, identity in enumerate(identities)
                   if int(identity) == watch_id}
    watch_topology = watch_ruin_topology(watch_cells)
    for y in range(height):
        for x in range(width):
            index = y * width + x
            identity = int(identities[index])
            if index in consumed:
                continue
            orchard_kind = next((k for k, prefix in ((10, "farmland"), (2, "forest")) if identity == content_id(prefix + "_orchard_tree")), None)
            if orchard_kind is not None:
                variation = abs(x * 17 + y * 31 + orchard_kind * 13) % 4
                result.append((x, y, f"orchard_tree_{variation}", 1))
                continue
            if identity == content_id("paved_orchard_bell"):
                if x + 1 >= width or int(identities[index + 1]) != identity:
                    raise ValueError(f"incomplete orchard bell at {x},{y}")
                consumed.update((index, index + 1))
                # The model includes its half-cell offset from the left anchor.
                result.append((x, y, "orchard_bell", 1))
                continue
            beacon_kind = next((k for k, prefix in ((12, "paved"), (1, "road")) if identity == content_id(prefix + "_signal_beacon")), None)
            if beacon_kind is not None:
                variation = abs(x * 17 + y * 31 + beacon_kind * 13) % 6
                result.append((x, y, f"signal_beacon_{variation}", 1))
                continue
            if identity == watch_id:
                variation = abs(x * 17 + y * 31 + 8 * 13) % 2
                result.extend((x, y, f"watch_ruin_{edge}_{variation}", 1)
                              for edge in watch_topology[x, y])
                continue
            kind = by_id.get(identity)
            if not kind:
                continue
            size = 1 if kind.startswith("town_wall") else 2
            cells = [(y + dy) * width + x + dx for dy in range(size) for dx in range(size)]
            if x + size > width or y + size > height or any(int(identities[i]) != int(identities[index]) or i in consumed for i in cells):
                raise ValueError(f"incomplete {kind} footprint at {x},{y}")
            consumed.update(cells)
            if kind == "town_wall" and x > 0 and int(identities[index - 1]) == content_id("mountain_watchtower"):
                kind = "town_wall_join"
            result.append((x, y, kind, size))
    return result


def modular_castle_placements(identities, width, height, hidden_cells, content_id):
    """Match the larger Godot board's adjacent walls and two-cell doorways."""
    wall, door, floor, dais = [content_id(k) for k in
        ("mountain_castle_wall", "paved_castle_door", "paved_castle_floor", "paved_castle_dais")]
    hidden = set(hidden_cells)
    def wall_at(x, y):
        return 0 <= x < width and 0 <= y < height and int(identities[y * width + x]) in (wall, door)
    result = []
    for index, value in enumerate(identities):
        x, y = index % width, index // width
        value = int(value)
        if value == wall:
            vertical = wall_at(x,y-1) or wall_at(x,y+1)
            horizontal = wall_at(x-1,y) or wall_at(x+1,y)
            kind = "join" if vertical and horizontal else "vertical" if vertical else "horizontal"
            result.append((x,y,"castle_wall_" + kind,1))
        elif value == door and (y == 0 or int(identities[index - width]) != door):
            result.append((x,y,"castle_door",1))
        elif value == dais:
            result.append((x,y,"castle_dais",1))
        if index in hidden:
            result.append((x,y,"castle_roof" if value in (floor,dais) else "visual_cover",1))
    return result


def write_n64_header(repo: Path, output: Path, theme: int = 0, binary_output: Path | None = None) -> None:
    models = load_models(repo, theme)
    vertices, indices, batches, descriptors = [], [], [], []
    for kind in KINDS:
        batch_start = len(batches)
        for part in models[kind]:
            points, source_indices = part["vertices"], part["indices"]
            # Keep each RSP load even-aligned and within its 32-vertex cache.
            remap, local_vertices, local_indices = {}, [], []
            def flush():
                if not local_indices:
                    return
                first = len(vertices)
                vertices.extend(local_vertices)
                count = len(local_vertices)
                if count & 1:
                    vertices.append(local_vertices[-1])
                batches.append((first, count + (count & 1), len(indices), len(local_indices), part["masonry"]))
                indices.extend(local_indices)
                remap.clear(); local_vertices.clear(); local_indices.clear()
            for offset in range(0, len(source_indices), 3):
                face = source_indices[offset:offset + 3]
                colour = lit_colour(part["colour"], face_normal(points, face))
                keys = []
                for old in face:
                    r, g, b = shade_model(kind, points[old], colour)
                    keys.append((old, (r << 24) | (g << 16) | (b << 8) | 255))
                if len(remap) + sum(key not in remap for key in keys) > 32:
                    flush()
                for key in keys:
                    old, rgba = key
                    if key not in remap:
                        remap[key] = len(local_vertices)
                        uv = part["uvs"][old]
                        local_vertices.append((*[round(v * 52) for v in points[old]], round(uv[0]*1024), round(uv[1]*1024), rgba))
                    local_indices.append(remap[key])
            flush()
        descriptors.append((batch_start, len(batches) - batch_start))
    lines = ["// Generated Godot settlement geometry. Do not edit.", "#pragma once", "#include <array>", "#include <cstddef>", "#include <cstdint>",
             "namespace grandleon::nintendo64::pyrite::settlement_art {",
             "struct Vertex { std::int16_t x,y,z,u,v,pad; std::uint32_t colour; };",
             "static_assert(sizeof(Vertex) == 16U);",
             "struct Batch { std::uint16_t first; std::uint8_t count; std::uint16_t index_first,index_count; bool masonry; };",
             "struct Model { std::uint16_t first,count; };",
             f"inline constexpr std::size_t vertex_count = {len(vertices)}U;",
             f"inline constexpr std::size_t index_count = {len(indices)}U;"]
    if binary_output is not None:
        blob = bytearray()
        for v in vertices:
            blob.extend(struct.pack(">hhhhhHI", v[0], v[1], v[2], v[3], v[4], 0, v[5]))
        blob.extend(bytes(indices))
        binary_output.write_bytes(blob)
        lines.append("inline constexpr bool vertices_in_dfs = true;")
    else:
        lines.append("inline constexpr bool vertices_in_dfs = false;")
        lines.append(f"inline constexpr std::array<Vertex,{len(vertices)}> vertices = {{{{")
        lines += ["{" + ",".join(str(v) for v in vertex[:-1]) + f",0,{vertex[-1]}" + "}," for vertex in vertices]
        lines += ["}};", f"inline constexpr std::array<std::uint8_t,{len(indices)}> indices = {{{{", ",".join(map(str,indices)), "}};"]
    lines.append(f"inline constexpr std::array<Batch,{len(batches)}> batches = {{{{")
    lines += ["{" + ",".join(str(v).lower() for v in batch) + "}," for batch in batches]
    lines += ["}};", f"inline constexpr std::array<Model,{len(descriptors)}> models = {{{{"]
    lines += ["{" + ",".join(map(str,model)) + "}," for model in descriptors]
    lines += ["}};"]
    lines += [f"inline constexpr std::uint8_t model_{kind} = {index}U;" for index, kind in enumerate(KINDS)]
    lines += ["}", ""]
    output.write_text("\n".join(lines))


if __name__ == "__main__":
    import argparse

    parser = argparse.ArgumentParser(description="Stamp settlement models exported from the current Godot source tree.")
    parser.add_argument("export", type=Path, help="JSON produced by export_settlement_scenery.gd")
    args = parser.parse_args()
    stamp_generated_models(Path(__file__).resolve().parents[2], args.export)
