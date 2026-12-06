#!/usr/bin/env python3
"""Generate a deterministic, explicit GP4 directory tree for the PS4 test package."""
import argparse
import datetime
import pathlib
import xml.etree.ElementTree as ET

DEFAULT_ID = "IV0000-CLNR00001_00-PS4SMARTCLEANER000"

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--content-id", default=DEFAULT_ID)
    parser.add_argument("--files", required=True)
    args = parser.parse_args()
    names = sorted({pathlib.PurePosixPath(p).as_posix() for p in args.files.split()
                    if p and pathlib.Path(p).is_file()})
    if not names:
        raise SystemExit("No package files found")
    for required in ("eboot.bin", "sce_sys/param.sfo", "sce_sys/icon0.png"):
        if required not in names:
            raise SystemExit("Missing required package file: " + required)

    root = ET.Element("psproject", {
        "xmlns:xsd": "http://www.w3.org/2001/XMLSchema",
        "xmlns:xsi": "http://www.w3.org/2001/XMLSchema-instance",
        "fmt": "gp4", "version": "1000"})
    vol = ET.SubElement(root, "volume")
    ET.SubElement(vol, "volume_type").text = "pkg_ps4_app"
    ET.SubElement(vol, "volume_id").text = "PS4VOLUME"
    ET.SubElement(vol, "volume_ts").text = datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S")
    ET.SubElement(vol, "package", {"content_id": args.content_id,
        "passcode": "00000000000000000000000000000000",
        "storage_type": "digital50", "app_type": "full"})
    ci = ET.SubElement(vol, "chunk_info", {"chunk_count":"1", "scenario_count":"1"})
    chunks = ET.SubElement(ci, "chunks")
    ET.SubElement(chunks, "chunk", {"id":"0", "layer_no":"0", "label":"Chunk #0"})
    scenarios = ET.SubElement(ci, "scenarios", {"default_id":"0"})
    ET.SubElement(scenarios, "scenario", {"id":"0", "type":"sp",
        "initial_chunk_count":"1", "label":"Scenario #0"}).text = "0"

    file_list = ET.SubElement(root, "files", {"img_no":"0"})
    dirs = {}
    for name in names:
        ET.SubElement(file_list, "file", {"targ_path":name, "orig_path":name})
        node = dirs
        for part in pathlib.PurePosixPath(name).parts[:-1]:
            node = node.setdefault(part, {})
    rootdir = ET.SubElement(root, "rootdir")
    def emit(parent, mapping):
        for dirname in sorted(mapping):
            child = ET.SubElement(parent, "dir", {"targ_name":dirname})
            emit(child, mapping[dirname])
    emit(rootdir, dirs)
    ET.indent(root, space="\t")
    ET.ElementTree(root).write("pkg.gp4", encoding="utf-8", xml_declaration=True)
    print("Created GP4 manifest with", len(names), "files and explicit directory tree")
    print(pathlib.Path("pkg.gp4").read_text(encoding="utf-8"))

if __name__ == "__main__":
    main()
