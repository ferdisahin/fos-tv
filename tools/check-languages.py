#!/usr/bin/env python3
"""Find texts of the interface that have no translation, or that are drawn without T(...)."""
import re
import sys
from pathlib import Path

SHELL = Path(__file__).resolve().parent.parent / "shell"
STRING = r'"((?:[^"\\\n]|\\.)*)"'
TURKISH = re.compile("[çğıöşüÇĞİÖŞÜâ]")
# Names in the data of other programs, and folders on the disk.
KEEP = {"ÇçĞğİıÖöŞşÜüÂâÅåÄä", "FOS medya testi", "/Altyazı", " yapımı", "Test Yayını", "/Subs", "Ağ Klasörleri", "Dünya Kanalları", "Tüm Filmler",
        "Dosyanın yanındaki bilgiler", "Kaynak: ", "Vikipedi", "Evğ \\\"1\\\\", "parolağğğ", "parça", "Parça", "İndirilenler"}


def tokens(source):
    """Yield (position, text, inside a table, already in T()) for every string of a C file."""
    position, tables, depth, statement = 0, [], 0, ""
    for match in re.finditer(r"/\*.*?\*/|//[^\n]*|" + STRING + r"|'(?:[^'\\]|\\.)'|[{};]|[^{};\"'/]+|.", source, re.S):
        piece = match.group(0)
        if piece[0] == '"':
            yield match.start(), match.group(1), bool(tables), (statement.rstrip().endswith("T(") or "text_in(" in statement), statement
            statement += '""'
        elif piece == "{":
            depth += 1
            if tables or re.search(r"\]\s*=\s*$", statement):
                tables.append(depth)
            else:
                statement = ""
        elif piece == "}":
            if tables and tables[-1] == depth:
                tables.pop()
            depth -= 1
        elif piece == ";":
            statement = ""
        elif not piece.startswith("/*"):
            statement += piece


def load_words():
    source = (SHELL / "languages.h").read_text()
    table = source[source.index("words[][LANGUAGE_COUNT]"):source.index("#define WORD_COUNT")]
    words = {}
    for row in re.finditer(r"\{" + ", ".join([STRING] * 4) + r"\},", table):
        if row.group(1) in words:
            sys.exit(f"twice: {row.group(1)}")
        words[row.group(1)] = row.groups()[1:]
    return words


def main():
    words, used, failed = load_words(), set(), False
    for path in sorted(SHELL.glob("*.[ch]")):
        if path.name in ("languages.h", "countries.h") or "test" in path.name:
            continue
        for _, value, table, wrapped, _ in tokens(path.read_text()):
            if path.name == "keyboard.h" and not wrapped:
                continue  # The letters on the keys, and the names of the layouts in their own languages.
            if value in words:
                used.add(value)
            if wrapped and value not in words:
                print(f"{path.name}: no translation: {value}")
                failed = True
            elif not wrapped and value not in words and TURKISH.search(value) and len(value) > 2 and value not in KEEP and not value.startswith(("#EXTINF", " ")):
                print(f"{path.name}: not in the table: {value}")
                failed = True
            elif not wrapped and not table and value in words and TURKISH.search(value) and value not in KEEP:
                print(f"{path.name}: drawn without T(): {value}")
                failed = True
    for value in words:
        if value not in used:
            print(f"not used: {value}")
    print(f"{len(words)} texts")
    return failed


if __name__ == "__main__":
    sys.exit(main())
