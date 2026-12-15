#!/usr/bin/env python3
"""Convert OTAcademy/RME material data to Dewral Map Editor profiles.

The importer intentionally copies no client binaries. It converts the material
definitions understood by DME and copies the text-only item and creature
metadata used by the editor.
"""

from __future__ import annotations

import argparse
import copy
import json
import os
import re
import tempfile
import xml.etree.ElementTree as ET
from collections import OrderedDict
from pathlib import Path


# The classic RME tree has no separate material sets for 7.72, 7.80, or 7.92.
PROFILE_FALLBACKS = {"772": "760", "780": "760", "792": "760"}


EDGE_INDEX = {
    "n": 1,
    "e": 2,
    "s": 3,
    "w": 4,
    "cnw": 5,
    "cne": 6,
    "csw": 7,
    "cse": 8,
    "dnw": 9,
    "dne": 10,
    "dse": 11,
    "dsw": 12,
}

WALL_ALIGNMENT = {
    "pole": 0,
    "south end": 1,
    "east end": 2,
    "northwest diagonal": 3,
    "corner": 3,
    "west end": 4,
    "northeast diagonal": 5,
    "horizontal": 6,
    "south t": 7,
    "north end": 8,
    "vertical": 9,
    "southwest diagonal": 10,
    "east t": 11,
    "southeast diagonal": 12,
    "west t": 13,
    "north t": 14,
    "intersection": 15,
    "untouchable": 16,
}

CATEGORY_TARGETS = {
    "terrain": ("terrain",),
    "terrain_and_raw": ("terrain", "raw"),
    "collections": ("collection",),
    "collections_and_raw": ("collection", "raw"),
    "collections_and_terrain": ("collection", "terrain"),
    "doodad": ("doodad",),
    "doodad_and_raw": ("doodad", "raw"),
    "item": ("item",),
    "items": ("item",),
    "items_and_raw": ("item", "raw"),
    "raw": ("raw",),
}


def integer(value: str | None, default: int = 0) -> int:
    try:
        return int(value or "")
    except ValueError:
        return default


def read_xml(path: Path) -> ET.Element:
    # RME accepts trailing NULs and bare ampersands in material names.
    contents = path.read_bytes().replace(b"\x00", b"")
    contents = re.sub(rb"&(?![A-Za-z_][\w.:-]*;|#(?:[0-9]+|x[0-9a-fA-F]+);)", b"&amp;", contents)
    try:
        return ET.fromstring(contents)
    except ET.ParseError as error:
        raise ValueError(f"{path}: {error}") from error


def write_bytes_atomic(path: Path, contents: bytes) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, temporary_name = tempfile.mkstemp(prefix=path.name, dir=path.parent)
    try:
        with os.fdopen(fd, "wb") as output:
            output.write(contents)
            output.flush()
            os.fsync(output.fileno())
        os.replace(temporary_name, path)
    except BaseException:
        try:
            os.unlink(temporary_name)
        except FileNotFoundError:
            pass
        raise


def json_bytes(value: object) -> bytes:
    # Compact JSON keeps the release small.
    return (json.dumps(value, ensure_ascii=False, separators=(",", ":")) + "\n").encode("utf-8")


def write_json_atomic(path: Path, value: object) -> None:
    write_bytes_atomic(path, json_bytes(value))


def profile_file_snapshot(destination: Path, names) -> dict[str, bytes | None]:
    return {name: (destination / name).read_bytes() if (destination / name).exists() else None
            for name in names}


def replace_profile_files(destination: Path, contents: dict[str, bytes],
                          originals: dict[str, bytes | None]) -> None:
    written = []
    try:
        for name, data in contents.items():
            path = destination / name
            current = path.read_bytes() if path.exists() else None
            if current != originals[name]:
                raise RuntimeError(f"Profile file changed during import: {name}")
            write_bytes_atomic(path, data)
            written.append(name)
            if path.read_bytes() != data:
                raise RuntimeError(f"Could not verify imported file: {name}")
    except BaseException:
        for name in written:
            path = destination / name
            if originals[name] is None:
                path.unlink()
            else:
                write_bytes_atomic(path, originals[name])
        raise


def expanded_ids(node: ET.Element) -> list[int]:
    if node.get("id") is not None:
        item_id = integer(node.get("id"))
        return [item_id] if item_id > 0 else []

    first = integer(node.get("fromid"))
    last = max(first, integer(node.get("toid"), first))
    if first <= 0 or last - first > 100_000:
        return []
    return list(range(first, last + 1))


def brush_look_id(node: ET.Element, fallback: int = 0) -> int:
    return integer(node.get("server_lookid") or node.get("lookid"), fallback)


def convert_borders(source_directory: Path) -> OrderedDict[str, list[int]]:
    result: OrderedDict[str, list[int]] = OrderedDict()
    root = read_xml(source_directory / "borders.xml")
    for node in root.findall("./border"):
        border_id = integer(node.get("id"))
        if border_id <= 0:
            continue

        tiles = [0] * 13
        for item in node.findall("./borderitem"):
            index = EDGE_INDEX.get((item.get("edge") or "").lower())
            if index is not None:
                tiles[index] = integer(item.get("item"))
        result[str(border_id)] = tiles
    return result


def inline_border_tiles(node: ET.Element) -> list[int]:
    tiles = [0] * 13
    for item in node.findall("./borderitem"):
        index = EDGE_INDEX.get((item.get("edge") or "").lower())
        if index is not None:
            tiles[index] = integer(item.get("item"))
    return tiles


def convert_grounds(
    source_directory: Path,
    global_borders: OrderedDict[str, list[int]],
) -> OrderedDict[str, dict]:
    result: OrderedDict[str, dict] = OrderedDict()
    root = read_xml(source_directory / "grounds.xml")
    for node in root.findall("./brush"):
        if node.get("type") != "ground" or not node.get("name"):
            continue

        items: list[list[int]] = []
        for item in node.findall("./item"):
            for item_id in expanded_ids(item):
                items.append([item_id, integer(item.get("chance"))])
        if not items:
            continue

        borders: list[dict[str, str]] = []
        for border in node.findall("./border"):
            border_id = integer(border.get("id"))
            if border_id > 0:
                border_key = str(border_id)
            else:
                inline_tiles = inline_border_tiles(border)
                if not any(inline_tiles):
                    continue
                border_key = f"g{sum(key.startswith('g') for key in global_borders)}"
                global_borders[border_key] = inline_tiles
            destination = border.get("to")
            if destination is None or destination == "all":
                destination = "*"
            elif destination == "none":
                destination = ""
            borders.append(
                {
                    "align": (
                        "inner"
                        if (border.get("align") or "").lower() == "inner"
                        else "outer"
                    ),
                    "border": border_key,
                    "to": destination,
                }
            )

        friends: list[str] = []
        hate_friends = False
        for child in node:
            if child.tag == "clear_friends":
                friends.clear()
                hate_friends = False
            elif child.tag in ("friend", "enemy"):
                name = child.get("name") or ""
                if name:
                    friends.append("*" if name == "all" else name)
                hate_friends = child.tag == "enemy"

        optional = node.find("./optional")
        optional_id = optional.get("id") if optional is not None else ""
        solo_optional = (node.get("solo_optional", "0") or "0").lower() in ("1", "true")
        first_item_id = items[0][0]
        result[node.get("name") or ""] = {
            "borders": borders,
            "friends": friends,
            "hate_friends": hate_friends,
            "items": items,
            "lookid": brush_look_id(node, first_item_id),
            "optional": optional_id or "",
            "solo_optional": solo_optional,
            "zorder": integer(node.get("z-order"), 1),
        }
    return result


def convert_walls(source_directory: Path) -> OrderedDict[str, dict]:
    result: OrderedDict[str, dict] = OrderedDict()
    for material_file in included_material_files(source_directory):
        root = read_xml(material_file)
        for node in root.findall("./brush"):
            if node.get("type") != "wall" or not node.get("name"):
                continue

            wall_items: OrderedDict[str, list[list[int]]] = OrderedDict()
            first_item_id = 0
            for wall in node.findall("./wall"):
                alignment = WALL_ALIGNMENT.get((wall.get("type") or "").lower())
                if alignment is None:
                    continue
                values: list[list[int]] = []
                for item in wall.findall("./item"):
                    chance = integer(item.get("chance"), 100)
                    for item_id in expanded_ids(item):
                        values.append([item_id, chance])
                        if first_item_id == 0:
                            first_item_id = item_id
                if values:
                    wall_items[str(alignment)] = values

            if not wall_items:
                continue
            result[node.get("name") or ""] = {
                "lookid": brush_look_id(node, first_item_id),
                "items": wall_items,
            }
    return result


def convert_doors(source_directory: Path) -> OrderedDict[str, dict]:
    result: OrderedDict[str, dict] = OrderedDict()
    for material_file in included_material_files(source_directory):
        root = read_xml(material_file)
        for brush in root.findall("./brush"):
            if brush.get("type") != "wall" or not brush.get("name"):
                continue
            brush_name = brush.get("name") or ""
            for wall in brush.findall("./wall"):
                alignment_name = (wall.get("type") or "").lower()
                alignment = WALL_ALIGNMENT.get(alignment_name)
                if alignment is None:
                    continue

                groups: OrderedDict[str, list[dict]] = OrderedDict()
                for door in wall.findall("./door"):
                    door_id = integer(door.get("id"))
                    if door_id <= 0:
                        continue
                    door_type = (door.get("type") or "normal").strip().replace(" ", "_")
                    groups.setdefault(door_type, []).append(
                        {
                            "id": door_id,
                            "open": (door.get("open") or "true").lower() == "true",
                            "locked": (door.get("locked") or "false").lower() == "true",
                        }
                    )

                for door_type, variants in groups.items():
                    opened = [entry for entry in variants if entry["open"]]
                    closed = [entry for entry in variants if not entry["open"]]
                    preferred_closed = (
                        next(
                            (entry for entry in closed if not entry["locked"]),
                            closed[0],
                        )
                        if closed
                        else None
                    )
                    for entry in variants:
                        target = preferred_closed if entry["open"] else (
                            opened[0] if opened else None
                        )
                        result[str(entry["id"])] = {
                            "to": target["id"] if target else 0,
                            "open": entry["open"],
                            "brush": brush_name,
                            "align": alignment,
                            "type": door_type,
                            "locked": entry["locked"],
                        }
    return result


def convert_alternative(node: ET.Element) -> dict:
    singles: list[list[int]] = []
    composites: list[dict] = []

    for item in node.findall("./item"):
        chance = integer(item.get("chance"), 1)
        for item_id in expanded_ids(item):
            singles.append([item_id, chance])

    for composite in node.findall("./composite"):
        tiles: list[dict] = []
        for tile in composite.findall("./tile"):
            item_ids: list[int] = []
            for item in tile.findall("./item"):
                item_ids.extend(expanded_ids(item))
            if item_ids:
                tiles.append(
                    {
                        "dx": integer(tile.get("x")),
                        "dy": integer(tile.get("y")),
                        "dz": integer(tile.get("z")),
                        "items": item_ids,
                    }
                )
        if tiles:
            composites.append(
                {
                    "chance": integer(composite.get("chance"), 1),
                    "tiles": tiles,
                }
            )
    return {"singles": singles, "composites": composites}


def merge_alternative(target: dict, source: dict) -> None:
    target["singles"].extend(source["singles"])
    target["composites"].extend(source["composites"])


def first_doodad_item(alternatives: list[dict]) -> int:
    for alternative in alternatives:
        if alternative["singles"]:
            return alternative["singles"][0][0]
        for composite in alternative["composites"]:
            for tile in composite["tiles"]:
                if tile["items"]:
                    return tile["items"][0]
    return 0


def convert_doodads(source_directory: Path) -> OrderedDict[str, dict]:
    result: OrderedDict[str, dict] = OrderedDict()
    root = read_xml(source_directory / "doodads.xml")
    for node in root.findall("./brush"):
        if node.get("type") != "doodad" or not node.get("name"):
            continue

        alternatives: list[dict] = []
        for alternate in node.findall("./alternate"):
            converted = convert_alternative(alternate)
            if converted["singles"] or converted["composites"]:
                alternatives.append(converted)

        direct = convert_alternative(node)
        if direct["singles"] or direct["composites"]:
            if alternatives:
                merge_alternative(alternatives[-1], direct)
            else:
                alternatives.append(direct)

        if not alternatives:
            continue
        fallback = first_doodad_item(alternatives)
        result[node.get("name") or ""] = {
            "lookid": brush_look_id(node, fallback),
            "alternates": alternatives,
        }
    return result


def included_material_files(source_directory: Path) -> list[Path]:
    result: list[Path] = []
    visited: set[Path] = set()

    def visit(path: Path) -> None:
        path = path.resolve()
        if path in visited:
            return
        if not path.is_file():
            raise FileNotFoundError(f"RME material include is missing: {path}")
        visited.add(path)
        result.append(path)
        for include in read_xml(path).iter("include"):
            filename = include.get("file")
            if filename:
                visit(path.parent / filename)
            folder = include.get("folder")
            if folder:
                directory = path.parent / folder
                if not directory.is_dir():
                    raise FileNotFoundError(f"RME material folder is missing: {directory}")
                pattern = "**/*.xml" if include.get("subfolders", "false").lower() == "true" else "*.xml"
                for child in sorted(directory.glob(pattern)):
                    visit(child)

    visit(source_directory / "materials.xml")
    return result


def convert_connected_brushes(
    source_directory: Path,
    brush_type: str,
    child_tag: str,
) -> OrderedDict[str, dict]:
    result: OrderedDict[str, dict] = OrderedDict()
    for material_file in included_material_files(source_directory):
        root = read_xml(material_file)
        for node in root.findall("./brush"):
            if node.get("type") != brush_type or not node.get("name"):
                continue
            alignments: OrderedDict[str, list[list[int]]] = OrderedDict()
            first_item_id = 0
            for part in node.findall(f"./{child_tag}"):
                alignment = (part.get("align") or "").lower()
                if not alignment:
                    continue
                values: list[list[int]] = []
                direct_id = integer(part.get("id"))
                if direct_id > 0:
                    values.append([direct_id, 1])
                for item in part.findall("./item"):
                    chance = integer(item.get("chance"), 1)
                    for item_id in expanded_ids(item):
                        values.append([item_id, chance])
                if not values:
                    continue
                alignments[alignment] = values
                if first_item_id == 0:
                    first_item_id = values[0][0]
            if alignments:
                result[node.get("name") or ""] = {
                    "lookid": brush_look_id(node, first_item_id),
                    "items": alignments,
                }
    return result


def convert_tilesets(
    source_directory: Path,
    brushes: dict[str, OrderedDict[str, dict]],
) -> OrderedDict[str, OrderedDict[str, list[int | dict]]]:
    result = OrderedDict(
        (category, OrderedDict())
        for category in ("terrain", "doodad", "item", "raw", "collection", "door")
    )
    material_files = included_material_files(source_directory)
    look_ids: dict[str, int] = {}
    # Specialized RME brushes (carpets, tables, archways, and similar) are not
    # automagic brush types in DME yet. They still need a representative item
    # so their RME tileset membership is not lost.
    for material_file in material_files:
        root = read_xml(material_file)
        for node in root.findall("./brush"):
            name = node.get("name")
            if not name or not node.get("type"):
                continue
            fallback = 0
            for item in node.iter("item"):
                ids = expanded_ids(item)
                if ids:
                    fallback = ids[0]
                    break
            look_id = brush_look_id(node, fallback)
            if look_id > 0:
                look_ids[name] = look_id

    brush_kinds: dict[str, str] = {}
    for brush_type in BRUSH_KINDS:
        for name, definition in brushes[brush_type].items():
            brush_kinds[name] = brush_type[:-1]
            look_id = integer(str(definition.get("lookid", 0)))
            if look_id > 0:
                look_ids[name] = look_id

    for material_file in material_files:
        root = read_xml(material_file)
        for tileset in root.iter("tileset"):
            name = tileset.get("name")
            if not name:
                continue
            for category_node in tileset:
                targets = CATEGORY_TARGETS.get(category_node.tag, ())
                if not targets:
                    continue

                values: list[int | dict] = []
                for entry in category_node:
                    if entry.tag == "item":
                        values.extend(expanded_ids(entry))
                    elif entry.tag == "brush":
                        brush_name = entry.get("name", "")
                        preview_id = integer(entry.get("item")) if entry.get("item") else look_ids.get(brush_name, 0)
                        if preview_id <= 0:
                            continue
                        if brush_name in brush_kinds and not entry.get("item"):
                            values.append({"id": preview_id, "brush": brush_name, "kind": brush_kinds[brush_name]})
                        else:
                            values.append(preview_id)

                for category in targets:
                    destination = result[category].setdefault(name, [])
                    seen = {
                        (value["id"], value.get("brush", "")) if isinstance(value, dict) else (value, "")
                        for value in destination
                    }
                    for value in values:
                        key = (value["id"], value["brush"]) if isinstance(value, dict) else (value, "")
                        if key in seen:
                            continue
                        seen.add(key)
                        if isinstance(value, int) and category in ("terrain", "doodad"):
                            value = {"id": value, "kind": "raw"}
                        destination.append(value)

    # Empty groups are not useful in DME and are ignored by TilesetStore.
    for category in result:
        result[category] = OrderedDict(
            (name, values)
            for name, values in result[category].items()
            if values
        )

    all_doodads: list[int | dict] = []
    for name, definition in brushes["doodads"].items():
        preview_id = integer(str(definition.get("lookid", 0)))
        if preview_id > 0:
            all_doodads.append({"id": preview_id, "brush": name, "kind": "doodad"})
    if all_doodads:
        result["doodad"] = OrderedDict(
            [("All Doodads", all_doodads), *result["doodad"].items()]
        )

    door_type_names = {
        "normal": "Normal Doors",
        "normal_alt": "Alternative Doors",
        "locked": "Locked Doors",
        "quest": "Quest Doors",
        "magic": "Magic Doors",
        "archway": "Archways",
        "window": "Windows",
        "hatch_window": "Hatch Windows",
    }
    door_examples: OrderedDict[str, list[int]] = OrderedDict()
    for item_id, definition in brushes["doors"].items():
        door_type = str(definition.get("type", "normal"))
        if door_type == "any_window":
            continue
        label = door_type_names.get(
            door_type,
            door_type.replace("_", " ").title(),
        )
        values = door_examples.setdefault(label, [])
        if not values:
            values.append(integer(item_id))
    result["door"] = door_examples
    return result


def sanitized_xml(source: Path) -> bytes:
    contents = source.read_bytes().replace(b"\x00", b"")
    # Parse before copying so a malformed metadata file fails the import.
    ET.fromstring(contents)
    return contents


SIDECARS = ("tilesetsa.xml", "raw_palette.xml", "item_palette.xml", "collections.xml", "walls_extra.xml")
BRUSH_KINDS = ("grounds", "walls", "doodads", "carpets", "tables")


def convert_materials(source: Path, *, lookid_is_item_id: bool = False) -> tuple[dict, dict, list[str]]:
    """Normalize legacy material types while retaining source placement IDs."""
    material_files = included_material_files(source)
    for name in SIDECARS:
        path = (source / name).resolve()
        if path.is_file() and path not in material_files:
            material_files.append(path)
    roots = [read_xml(path) for path in material_files]
    metaitems = {integer(node.get("id")) for root in roots for node in root.findall("./metaitem")}
    definitions = OrderedDict()
    for root in roots:
        for node in root.findall("./brush"):
            name = node.get("name")
            if name and node.get("type"):
                definitions[name] = copy.deepcopy(node)

    normalized = {name: ET.Element("materials") for name in (
        "borders.xml", "grounds.xml", "walls.xml", "doodads.xml", "tilesets.xml", "materials.xml",
    )}
    warnings = []
    for material_file, root in zip(material_files, roots):
        for border in root.findall("./border"):
            normalized["borders.xml"].append(copy.deepcopy(border))
        for tileset in root.iter("tileset"):
            if not tileset.get("name"):
                continue
            # Redux stores one tileset per file, with its category in the path.
            if root.tag == "tileset":
                category = next((part for part in material_file.relative_to(source.resolve()).parts[:-1]
                                 if part in CATEGORY_TARGETS), None)
                if category is None:
                    if "creatures" in material_file.parts:
                        warnings.append("Creature tileset groups are supplied through creatures.xml in DME")
                        continue
                    raise ValueError(f"No palette category for Redux tileset: {material_file}")
                wrapped = ET.Element("tileset", dict(tileset.attrib))
                group = ET.SubElement(wrapped, category)
                for entry in tileset:
                    group.append(copy.deepcopy(entry))
                normalized["tilesets.xml"].append(wrapped)
                continue
            normalized["tilesets.xml"].append(copy.deepcopy(tileset))
    for name, node in definitions.items():
        kind = node.get("type")
        if kind == "border":
            kind = "ground"
            node.set("type", kind)
        if not list(node) and not node.get("server_lookid"):
            warnings.append(f"Empty brush placeholder omitted: {name}")
            continue
        if node.get("lookid") and not node.get("server_lookid") and lookid_is_item_id:
            # Canary (Tibia 13+): server ids are client ids, so lookid is an item id.
            node.set("server_lookid", node.get("lookid"))
        if node.get("lookid") and not node.get("server_lookid"):
            # XML lookid may be a client sprite ID. DME always wants server IDs.
            item_id = next((ids[0] for item in node.iter("item")
                            if (ids := expanded_ids(item))), 0)
            if not item_id:
                raise ValueError(f"No server preview ID for {name}")
            node.set("server_lookid", str(item_id))
        if kind == "ground":
            normalized["grounds.xml"].append(node)
        elif kind == "wall":
            normalized["walls.xml"].append(node)
            if node.findall("./friend"):
                warnings.append(f"DME does not support wall friend/redirect rules: {name}")
        elif kind in ("doodad", "carpet", "table"):
            normalized["doodads.xml"].append(node)
        elif kind == "wall decoration":
            # Doodad variants place decorations on a wall without replacing it.
            decoration = ET.Element("brush", {"name": name, "type": "doodad",
                                               "server_lookid": node.get("server_lookid", "0")})
            for wall in node.findall("./wall"):
                alternate = ET.SubElement(decoration, "alternate")
                for item in wall.findall("./item"):
                    alternate.append(copy.deepcopy(item))
                for door in wall.findall("./door"):
                    window = ET.SubElement(decoration, "alternate")
                    ET.SubElement(window, "item", {"id": door.get("id", "0"), "chance": "1"})
            normalized["doodads.xml"].append(decoration)
            warnings.append(f"Wall decoration offered as doodad orientation variants: {name}")
        else:
            raise ValueError(f"Unsupported brush type {kind!r}: {name}")
        if node.findall(".//specific") or any(b.get("super") or b.get("ground_equivalent") for b in node.findall("./border")):
            warnings.append(f"DME does not support border-specific actions or super/ground-equivalent rules: {name}")

    for name in normalized:
        if name != "materials.xml":
            ET.SubElement(normalized["materials.xml"], "include", {"file": name})
    with tempfile.TemporaryDirectory(prefix="dme-materials-") as temporary:
        directory = Path(temporary)
        for name, root in normalized.items():
            (directory / name).write_bytes(ET.tostring(root, encoding="utf-8"))
        borders = convert_borders(directory)
        brushes = OrderedDict((
            ("borders", borders),
            ("grounds", convert_grounds(directory, borders)),
            ("walls", convert_walls(directory)),
            ("doors", convert_doors(directory)),
            ("doodads", convert_doodads(directory)),
            ("carpets", convert_connected_brushes(directory, "carpet", "carpet")),
            ("tables", convert_connected_brushes(directory, "table", "table")),
        ))
        tilesets = convert_tilesets(directory, brushes)

    # RME metaitems are editor-only placeholders, absent from the server OTB.
    # DME has no metaitem implementation; never emit them as real map items.
    for key, border in borders.items():
        omitted = set(border) & metaitems
        if omitted:
            borders[key] = [0 if item_id in metaitems else item_id for item_id in border]
            warnings.append(f"Editor-only metaitems {sorted(omitted)} omitted from border {key}")
    for kind in ("grounds", "walls", "carpets", "tables"):
        for name, brush in brushes[kind].items():
            groups = {"ground": brush["items"]} if kind == "grounds" else brush["items"]
            for slot, values in list(groups.items()):
                omitted = {pair[0] for pair in values} & metaitems
                if omitted:
                    groups[slot] = [pair for pair in values if pair[0] not in metaitems]
                    warnings.append(f"Editor-only metaitems {sorted(omitted)} omitted from {name}/{slot}")
                    if not groups[slot]:
                        del groups[slot]
            if kind == "grounds":
                brush["items"] = groups.get("ground", [])
            if not brush["items"]:
                raise ValueError(f"No server items remain in {name}")
    for category in tilesets.values():
        for name, values in category.items():
            category[name] = [entry for entry in values
                              if (entry['id'] if isinstance(entry, dict) else entry) not in metaitems]

    for name, ground in brushes["grounds"].items():
        for border in ground["borders"]:
            if border["border"] not in borders:
                warnings.append(f"Missing border {border['border']} referenced by {name}; that border rule was omitted")
        ground["borders"] = [border for border in ground["borders"] if border["border"] in borders]
        if ground["optional"] and ground["optional"] not in borders:
            warnings.append(f"Missing optional border {ground['optional']} referenced by {name}; rule omitted")
            ground["optional"] = ""

    known = {name for kind in BRUSH_KINDS for name in brushes[kind]}
    for tileset in normalized["tilesets.xml"].iter("tileset"):
        name = tileset.get("name")
        if not name:
            continue
        for category in tileset:
            targets = CATEGORY_TARGETS.get(category.tag, ())
            for target in targets:
                tilesets[target].setdefault(name, [])
            if targets:
                for entry in category.findall("./brush"):
                    if not entry.get("item") and entry.get("name") not in known:
                        warnings.append(f"Missing palette brush {entry.get('name')!r} in {category.tag}/{name}; entry omitted")
    # Reject unusable results before touching an existing profile.
    if not any(brushes[kind] for kind in BRUSH_KINDS):
        raise ValueError("No usable brush definitions found")
    if not any(tilesets.values()):
        raise ValueError("No usable tileset categories found")
    return brushes, tilesets, list(dict.fromkeys(warnings))


def keep_local_prefabs(destination: Path, brushes: dict, tilesets: dict) -> None:
    local_brushes = destination / "brushes.json"
    if not local_brushes.is_file():
        return
    existing = json.loads(local_brushes.read_text(encoding="utf-8-sig"))
    for name, definition in existing.get("doodads", {}).items():
        if definition.get("prefab") is True:
            brushes["doodads"][name] = definition
            palette = (definition.get("prefab_palette") or "").strip() or "Prefabs"
            tilesets["doodad"].setdefault(palette, [])


def convert_profile(
    rme_data_root: Path,
    output_root: Path,
    profile: str,
    source_version: str,
    *,
    materials_only: bool = False,
) -> dict[str, int]:
    source = rme_data_root / source_version
    destination = output_root / profile
    brushes, tilesets, warnings = convert_materials(source)

    keep_local_prefabs(destination, brushes, tilesets)

    metadata = {} if materials_only else {
        name: sanitized_xml(source / name) for name in ("items.xml", "creatures.xml")
    }
    contents = {"brushes.json": json_bytes(brushes), "tilesets.json": json_bytes(tilesets), **metadata}
    replace_profile_files(destination, contents, profile_file_snapshot(destination, contents))

    for warning in warnings:
        print(f"{profile}: {warning}")
    return {
        **{kind: len(values) for kind, values in brushes.items()},
        "tilesets": sum(len(groups) for groups in tilesets.values()),
    }


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Convert OTAcademy/RME materials into DME data profiles."
    )
    parser.add_argument(
        "--rme",
        required=True,
        type=Path,
        help="Path to a checkout of OTAcademy/RME.",
    )
    parser.add_argument(
        "--output",
        type=Path,
        default=Path(__file__).resolve().parents[1] / "data",
        help="DME data directory (default: repository data directory).",
    )
    parser.add_argument(
        "--materials-only",
        action="store_true",
        help="Keep existing items.xml and creatures.xml files.",
    )
    arguments = parser.parse_args()

    rme_data_root = arguments.rme.resolve() / "data"
    if not (rme_data_root / "clients.xml").is_file():
        parser.error(f"Not an OTAcademy/RME checkout: {arguments.rme}")

    sources = {
        directory.name: directory.name
        for directory in rme_data_root.iterdir()
        if directory.name.isascii() and directory.name.isdecimal()
        and (directory / "materials.xml").is_file()
    }
    for profile, source_version in PROFILE_FALLBACKS.items():
        if source_version in sources:
            sources.setdefault(profile, source_version)

    for profile in sorted(sources, key=lambda key: (10, 100) if key == "10100" else divmod(int(key), 100)):
        source_version = sources[profile]
        counts = convert_profile(
            rme_data_root,
            arguments.output.resolve(),
            profile,
            source_version,
            materials_only=arguments.materials_only,
        )
        summary = ", ".join(f"{key}={value}" for key, value in counts.items())
        fallback = (
            f" (RME {source_version} fallback)"
            if profile != source_version
            else ""
        )
        print(f"{profile}{fallback}: {summary}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
