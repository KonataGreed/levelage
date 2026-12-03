#!/usr/bin/env python3
"""Genera src/years.hpp con el primer ID de nivel de cada año (datos de GDHistory)."""
import json, re, sys, time, urllib.request, urllib.error

URL = "https://history.geometrydash.eu/api/v1/date/level/{}/"
FIRST, LAST = 2014, 2026
cache = {}

def date_of(level_id):
    if level_id in cache:
        return cache[level_id]
    req = urllib.request.Request(URL.format(level_id), headers={"User-Agent": "levelage"})
    for attempt in range(3):
        try:
            with urllib.request.urlopen(req, timeout=30) as r:
                body = r.read().decode()
            break
        except urllib.error.HTTPError as e:
            if e.code == 404:
                cache[level_id] = None
                return None
            if attempt == 2: raise
        except urllib.error.URLError:
            if attempt == 2: raise
        time.sleep(3)
    dates = re.findall(r"20[12]\d-\d\d-\d\d", body)
    if not dates:
        sys.exit(f"Respuesta inesperada para el ID {level_id}, pasame esto:\n{body[:800]}")
    cache[level_id] = min(dates)
    time.sleep(0.3)
    return cache[level_id]

def first_id(year):
    lo, hi = 128, 200_000_000
    while lo < hi:
        mid = (lo + hi) // 2
        d = date_of(mid)
        if d is None or d >= f"{year}-01-01":
            hi = mid
        else:
            lo = mid + 1
    return lo

starts = [128]
for y in range(FIRST, LAST + 1):
    starts.append(first_id(y))
    print(y, starts[-1])
if starts != sorted(starts) or len(set(starts)) != len(starts):
    sys.exit("Los datos no salieron en orden, pasame la lista de arriba.")

with open("src/years.hpp", "w") as f:
    f.write("#pragma once\n// generado por years.py (aproximado)\n")
    f.write("static bool yearRange(int year, int& from, int& to) {\n")
    f.write(f"    static const int starts[] = {{{', '.join(map(str, starts))}, 2000000000}};\n")
    f.write(f"    if (year < 2013 || year > {LAST}) return false;\n")
    f.write("    from = starts[year - 2013];\n    to = starts[year - 2012];\n    return true;\n}\n")
print("Listo: src/years.hpp")
