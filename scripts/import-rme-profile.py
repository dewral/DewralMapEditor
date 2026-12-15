#!/usr/bin/env python3
"""Import a standalone RME material folder into one local DME profile."""

from __future__ import annotations

import argparse
import copy
import importlib.util
import shutil
import tempfile
import uuid
import xml.etree.ElementTree as ET
from pathlib import Path

spec = importlib.util.spec_from_file_location("rme_data", Path(__file__).with_name("import-rme-data.py"))
assert spec and spec.loader
rme = importlib.util.module_from_spec(spec)
spec.loader.exec_module(rme)

LOOKID_IS_ITEM_ID = False

def convert_materials(source: Path) -> tuple[dict, dict, list[str]]:
    return rme.convert_materials(source, lookid_is_item_id=LOOKID_IS_ITEM_ID)


def import_profile(source: Path, destination: Path, dry_run: bool = False,
                   items_xml: Path | None = None) -> dict:
    source = source.resolve()
    destination = destination.resolve()
    brushes, tilesets, warnings = convert_materials(source)
    rme.keep_local_prefabs(destination, brushes, tilesets)
    # Parse every optional metadata file before backing up or changing anything.
    contents = {
        "brushes.json": rme.json_bytes(brushes),
        "tilesets.json": rme.json_bytes(tilesets),
    }
    for name in ("items.xml", "creatures.xml"):
        if (source / name).is_file():
            contents[name] = rme.sanitized_xml(source / name)
        else:
            section = name.removesuffix(".xml")
            metadata = ET.Element(section)
            for material_file in rme.included_material_files(source):
                root = rme.read_xml(material_file)
                if root.tag == section:
                    for entry in root:
                        if entry.tag != "include":
                            metadata.append(copy.deepcopy(entry))
            if len(metadata):
                contents[name] = ET.tostring(metadata, encoding="utf-8", xml_declaration=True)
    if items_xml is not None:
        contents["items.xml"] = rme.sanitized_xml(items_xml.resolve())
    report = {
        "source": str(source), "destination": str(destination),
        "brush_counts": {kind: len(values) for kind, values in brushes.items()},
        "tileset_counts": {kind: len(groups) for kind, groups in tilesets.items()},
        "files": list(contents), "warnings": warnings, "dry_run": dry_run,
    }
    if dry_run:
        return report
    destination.mkdir(parents=True, exist_ok=True)
    report_file = "material-import-report.json"
    originals = rme.profile_file_snapshot(destination, (*contents, report_file))
    existing = [name for name, data in originals.items() if data is not None]
    if existing:
        backup = destination / ("backup-before-material-import-" + uuid.uuid4().hex[:8])
        backup.mkdir()
        for name in existing:
            shutil.copy2(destination / name, backup / name)
            if (backup / name).read_bytes() != originals[name]:
                raise RuntimeError(f"Profile file changed while backing up: {name}")
        report["backup"] = str(backup)
    contents[report_file] = rme.json_bytes(report)
    rme.replace_profile_files(destination, contents, originals)
    return report


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--materials", required=True, type=Path, help="Standalone RME XML material folder")
    parser.add_argument("--destination", required=True, type=Path, help="Exact DME data/<profile> folder to update")
    parser.add_argument("--dry-run", action="store_true", help="Show counts and source gaps without writing files")
    parser.add_argument("--items-xml", type=Path, help="Optional server items.xml to use instead of source metadata")
    parser.add_argument("--lookid-is-item-id", action="store_true",
                        help="Treat brush lookid as an item id (Canary / Tibia 13+ data, where server ids are client ids)")
    arguments = parser.parse_args()
    global LOOKID_IS_ITEM_ID
    LOOKID_IS_ITEM_ID = arguments.lookid_is_item_id
    try:
        report = import_profile(arguments.materials, arguments.destination, arguments.dry_run, arguments.items_xml)
    except (OSError, ValueError, RuntimeError, ET.ParseError) as error:
        parser.exit(1, f"Import failed: {error}\n")
    print(json.dumps(report, ensure_ascii=False, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
