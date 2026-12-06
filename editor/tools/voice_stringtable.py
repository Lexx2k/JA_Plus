"""English voice cues shared by the voice generation and restoration tools."""

import re
from pathlib import Path
from xml.etree import ElementTree


GENERATED_PACKAGE = "GeneratedVoiceSubtitles"
VOICE_KEY = re.compile(r"STR_JAP_VOICE_(AIM|DAY|PST|REL|BATTLE|MICKY)_(\w+)\Z")


def voice_key(kind, cue):
    return f"STR_JAP_VOICE_{kind.upper()}_{str(cue).upper()}"


def read_voice_table(folder):
    file = Path(folder) / "stringtable.xml"
    if not file.is_file():
        return ElementTree.Element("Project", {"name": "JA Plus"})
    parser = ElementTree.XMLParser(target=ElementTree.TreeBuilder(insert_comments=True))
    return ElementTree.parse(file, parser=parser).getroot()


def voice_cues(root, include_generated=True):
    cues = {}
    for package in root.findall("Package"):
        if not include_generated and package.get("name") == GENERATED_PACKAGE:
            continue
        for key in package.findall("Key"):
            match = VOICE_KEY.fullmatch(key.get("ID", ""))
            if match:
                kind, cue = match.groups()
                cues[(kind.lower(), cue.lower())] = key.findtext("English", "")
    return cues


def write_generated_cues(folder, root, entries):
    package = root.find(f'Package[@name="{GENERATED_PACKAGE}"]')
    if package is None and not entries:
        return
    if package is None:
        package = ElementTree.SubElement(root, "Package", {"name": GENERATED_PACKAGE})
    old = {key.get("ID"): key for key in package.findall("Key")}
    package.clear()
    package.set("name", GENERATED_PACKAGE)
    for (kind, cue), text, situation in entries:
        key_id = voice_key(kind, cue)
        key = old.get(key_id)
        if key is None:
            key = ElementTree.Element("Key", {"ID": key_id})
        english = key.find("English")
        if english is None:
            english = ElementTree.SubElement(key, "English")
        english.text = text
        if situation:
            note = re.sub(r"-{2,}", "-", situation)
            package.append(ElementTree.Comment(f" {note} "))
        package.append(key)
    if not entries:
        root.remove(package)
    ElementTree.indent(root, space="  ")
    tree = ElementTree.ElementTree(root)
    with (Path(folder) / "stringtable.xml").open("wb") as file:
        tree.write(file, encoding="utf-8", xml_declaration=True, short_empty_elements=False)
        file.write(b"\n")
