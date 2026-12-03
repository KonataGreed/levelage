#!/usr/bin/env python3
"""Genera src/years.hpp con el primer ID de cada año (GDHistory). Salta niveles borrados."""
import re, sys, time, urllib.request, urllib.error

URL = "https://history.geometrydash.eu/api/v1/date/level/{}/"
FIRST, LAST = 2014, 2026
cache = {}

def fetch(level_id):
    if level_id in cache:
        return cache[level_id]
    req = urllib.request.Request(URL.format(level_id), headers={"User-Agent": "levelage"})
    for attempt in range(5):
        try:
            with urllib.request.urlopen(req, timeout=30) as r:
                body = r.read().decode()
            dates = re.findall(r"20[12]\d-\d\d-\d\d", body)
            cache[level_id] = min(dates) if dates else None
            time.sleep(0.25)
            return cache[level_id]
        except urllib.error.HTTPError as e:
            if e.code == 404:
                cache[level_id] = None
                return None
        except Exception:
            pass
        time.sleep(3)
    return None

def date_of(level_id):
    # si el ID fue borrado, usa el siguiente que exista
    for off in range(40):
        d = fetch(level_id + off)
        if d:
            return d
    return None

def first_id(year):
    lo, hi = 128, 200_000_000
    while lo < hi:
        mid = (lo + hi) // 2
        d = date_of(mid)
        if d is not None and d >= f"{year}-01-01":
            hi = mid
        else:
            lo = mid + 1
    return lo

starts = [128]
for y in range(FIRST, LAST + 1):
    starts.append(first_id(y))
    print(y, starts[-1], flush=True)
if starts != sorted(starts) or len(set(starts)) != len(starts):
    sys.exit("Datos fuera de orden: " + str(starts))

with open("src/years.hpp", "w") as f:
    f.write("#pragma once\n// generado por years.py\n")
    f.write("static bool yearRange(int year, int& from, int& to) {\n")
    f.write(f"    static const int starts[] = {{{', '.join(map(str, starts))}, 2000000000}};\n")
    f.write(f"    if (year < 2013 || year > {LAST}) return false;\n")
    f.write("    from = starts[year - 2013];\n    to = starts[year - 2012];\n    return true;\n}\n")
print("Listo: src/years.hpp")
