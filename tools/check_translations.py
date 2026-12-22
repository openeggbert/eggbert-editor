#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Lists the texts of the program that a catalogue lacks.

Run from the project directory. With -u it also lists messages whose text
occurs nowhere in the sources any more. Exits with 1 when something lacks.
"""
import glob
import re
import sys
import xml.etree.ElementTree as ET

CATALOGUE = "translations/eggbert-editor_cs.ts"
LITERAL = r'((?:"(?:[^"\\\n]|\\.)*"\s*)+)'
ESCAPES = {"n": "\n", "t": "\t"}


def unescaped(literals):
    text = "".join(re.findall(r'"((?:[^"\\]|\\.)*)"', literals))

    def one(match):
        code = match[1]
        return chr(int(code[1:], 16)) if len(code) == 5 else ESCAPES.get(code, code)

    return re.sub(r"\\(u[0-9a-fA-F]{4}|.)", one, text)


translated = set()
for context in ET.parse(CATALOGUE).getroot().iter("context"):
    for message in context.iter("message"):
        translated.add((context.findtext("name"), message.findtext("source")))

used = {}
literals = set()
problems = 0
for path in sorted(glob.glob("src/**/*.[ch]pp", recursive=True)):
    with open(path, encoding="utf-8") as file:
        source = file.read()
    literals.update(unescaped(m[0]) for m in re.finditer(LITERAL, source))
    for m in re.finditer(r'(?:translate|TRANSLATE_NOOP)\(\s*"([^"]+)",\s*' + LITERAL, source):
        used.setdefault((m[1], unescaped(m[2])), path)
    # tr() of a file is translate() with the context its definition names.
    contexts = set(re.findall(r'\btr\((?:std::string_view|const char)[^{]*\{\s*return translate\("([^"]+)"', source))
    for m in re.finditer(r"\btr\(\s*" + LITERAL, source):
        if len(contexts) != 1:
            print(f"{path}: the context of tr() is not clear")
            problems += 1
            break
        used.setdefault((next(iter(contexts)), unescaped(m[1])), path)

for (context, text), path in sorted(used.items()):
    if (context, text) not in translated:
        print(f"not in the catalogue: {context}: {text!r} ({path})")
        problems += 1
if "-u" in sys.argv[1:]:
    for context, text in sorted(translated):
        if text not in literals:
            print(f"not used: {context}: {text!r}")
sys.exit(1 if problems else 0)
