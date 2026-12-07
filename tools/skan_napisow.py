#!/usr/bin/env python3
"""Próbka komunikatów interfejsu z Gothic 3, bez wypakowywania całej tabeli tekstów."""

import os
import sys

# tools/dis.py przesłania moduł standardowy, więc biblioteka standardowa idzie pierwsza.
_here = sys.path.pop(0) if sys.path and os.path.abspath(sys.path[0] or ".") == os.path.dirname(os.path.abspath(__file__)) else None
import argparse
import dataclasses
import inspect
import re
import struct
import zlib

if _here is not None:
    sys.path.insert(0, _here)

import g3pak
from probki import find_data, STORAGE

KEYS = (
    "GO_XP", "GO_XPNext", "GO_Level", "GO_LevelUp", "GO_LearningPoints",
    "GO_LearningPointsLeft", "GO_Learned", "GO_QuestRunning", "GO_QuestSuccess",
    "GO_QuestFailure", "GO_QuestCancel", "GO_QuestTimeLimit", "GO_QuestXP",
    "HUD_Quests", "HUD_Quest_Running", "HUD_Quest_Success", "HUD_Quest_Failed",
    "HUD_NoQuests", "HUD_NoQuestSelected",
)
PATTERN = re.compile(r"xp|experience|level|learning|learned|quest|journal|diary|log", re.I)
WORDS = re.compile(r"doświadczeni|poziom|punkt.{0,8}nauk|zadan|dziennik", re.I)
MAX_EXTRA = 60
MAX_VALUE = 300


def archive_names(data_dir):
    prefixes = {
        "projects_compiled", "_compiledmesh", "_compiledmaterial", "_compiledimage",
        "speedtrees", "gui", "music", "_compiledanimation", "sound", "templates", "strings",
    }
    files = []
    for name in os.listdir(data_dir):
        stem, ext = os.path.splitext(name)
        base = stem.lower()
        ext = ext.lower()
        if not (ext == ".pak" or re.fullmatch(r"\.p\d\d", ext)):
            continue
        if base not in prefixes and not base.startswith(("speech", "infos", "quests")):
            continue
        if os.path.isfile(os.path.join(data_dir, name)):
            files.append(name)
    return sorted(files, key=lambda n: (
        os.path.splitext(n)[0], os.path.splitext(n)[1].lower() != ".pak",
        os.path.splitext(n)[1].lower()))


def read_table(data_dir):
    selected = None
    archive = entry_name = None
    for name in archive_names(data_dir):
        pak, entries = g3pak.open_pak(os.path.join(data_dir, name))
        try:
            for entry in entries:
                basename = entry["name"].replace("\\", "/").rsplit("/", 1)[-1].lower()
                if basename == "stringtable.ini" and not entry["enc"]:
                    selected = g3pak.extract(pak, entry)
                    archive, entry_name = name, entry["name"]
        finally:
            pak.close()
    if selected is None:
        raise ValueError("Nie znaleziono stringtable.ini w archiwach Data.")
    if len(selected) % 2:
        raise ValueError("Tabela ma nieparzystą liczbę bajtów; UTF-16 jest uszkodzony.")
    return archive, entry_name, selected.decode("utf-16-le").lstrip("\ufeff")


def parse_table(text, language):
    languages = []
    column, english, has_english = -1, 0, False
    entries = {}
    for line in text.splitlines():
        if "=" not in line or line.startswith("["):
            continue
        key, value = line.split("=", 1)
        if key == "Languages":
            languages = value.split(";")
            for i, lang in enumerate(languages):
                if lang == language:
                    column = i
                if lang == "English":
                    english = i
                    has_english = True
            continue
        values = value.split(";;")
        chosen = values[column] if 0 <= column < len(values) else ""
        origin = language
        if not chosen:
            chosen = values[english] if english < len(values) else ""
            origin = "English (fallback)" if has_english else "kolumna 0 (fallback)"
        if chosen:
            entries[key.lower()] = (key, chosen, origin)
    return languages, column, entries


def clipped(value):
    value = value.replace("\r", "\\r").replace("\n", "\\n")
    return value if len(value) <= MAX_VALUE else value[:MAX_VALUE] + " [ucięto]"


def report(archive, entry, language, languages, column, entries):
    lines = [
        "Gothic 3 - próbka komunikatów interfejsu",
        "Źródło: " + archive + " / " + entry,
        "Języki: " + ("; ".join(languages) if languages else "(brak Languages)"),
        f"Wybrany język: {language}, kolumna: {column if column >= 0 else 'brak'}",
        "Puste tłumaczenia: fallback do English (lub kolumny 0), jak w porcie. Indeksy od 0.",
        "To teksty i znaczniki, nie zapis momentu ani sposobu wyświetlania komunikatu.",
        "",
        "[Wskazane klucze]",
    ]
    for key in KEYS:
        found = entries.get(key.lower())
        if found:
            lines.append(f"{found[0]} [{found[2]}] = {clipped(found[1])}")
        else:
            lines.append(f"{key} = (brak wartości)")
    explicit = {key.lower() for key in KEYS}
    extra = [v for k, v in sorted(entries.items()) if k not in explicit and
             k.startswith(("go_", "hud_")) and (PATTERN.search(k) or WORDS.search(v[1]))]
    lines.extend(["", "[Pozostałe pasujące klucze GO_/HUD_]"])
    for key, value, origin in extra[:MAX_EXTRA]:
        lines.append(f"{key} [{origin}] = {clipped(value)}")
    if len(extra) > MAX_EXTRA:
        lines.append(f"(pominięto {len(extra)-MAX_EXTRA} dalszych kluczy)")
    if not extra:
        lines.append("(brak)")
    return "\n".join(lines) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--data", help="folder Data gry")
    parser.add_argument("--out", help="ścieżka pliku wynikowego")
    parser.add_argument("--lang", default="Polish", help="język z Languages (domyślnie Polish)")
    args = parser.parse_args()
    data = find_data(args.data)
    default_dir = os.path.join(STORAGE, "Download")
    out = args.out or os.path.join(default_dir if os.path.isdir(default_dir) else ".", "napisy_g3.txt")
    try:
        archive, entry, table = read_table(data)
        languages, column, entries = parse_table(table, args.lang)
        if not languages:
            raise ValueError("W stringtable.ini brak Languages; nie można ustalić kolumn języków.")
        if not entries:
            raise ValueError("Nie odczytano żadnych wartości z stringtable.ini.")
        with open(out, "w", encoding="utf-8") as file:
            file.write(report(archive, entry, args.lang, languages, column, entries))
    except (OSError, ValueError, UnicodeError, NotImplementedError, struct.error, zlib.error, AssertionError) as error:
        sys.exit(f"Błąd skanowania: {error}")
    print(f"Gotowe: {out} (źródło: {archive} / {entry}).")
    if column < 0:
        print(f"Uwaga: język {args.lang} nie występuje w tabeli; użyto fallbacku.")


if __name__ == "__main__":
    main()
