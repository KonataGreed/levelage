import json

s = open("src/main.cpp", encoding="utf-8").read()
pairs = [
 ('"No se pudo descargar la actualización."','"Could not download the update."'),
 ('"No se pudo guardar el archivo."','"Could not save the file."'),
 ('"Actualizado. Reinicia el juego para aplicar."','"Updated. Restart the game to apply."'),
 ('"No se pudo consultar GitHub."','"Could not reach GitHub."'),
 ('"Ya tienes la última versión."','"You already have the latest version."'),
 ('"Hay una versión nueva: {} (tienes {})."','"New version available: {} (you have {})."'),
 ('"Luego", "Actualizar"','"Later", "Update"'),
 ('"No hay datos para ese ano."','"No data for that year."'),
 ('"Sal del nivel primero."','"Leave the level first."'),
 ('"Velocidad: {:.1f}x"','"Speed: {:.1f}x"'),
 ('"Reinicia el nivel desde el inicio para empezar."','"Restart the level from the beginning to start."'),
 ('"Grabando"','"Recording"'),('"Reproduciendo"','"Playing"'),('"Apagado"','"Off"'),
 ('"{} - {} toques"','"{} - {} clicks"'),
 ('"Jugador"','"Player"'),('"Niveles"','"Levels"'),('"Ajustes"','"Settings"'),
 ('"Ocultar jugador"','"Hide player"'),('"Ocultar intentos"','"Hide attempts"'),
 ('"Ano:"','"Year:"'),('"Explorar ese ano"','"Explore this year"'),
 ('"Niveles al azar de ese ano"','"Random levels from that year"'),
 ('    addToggle("enabled", "Filtrar busquedas", 80.f);\n',''),
 ('"Grabar"','"Record"'),('"Reproducir"','"Play"'),('"Detener"','"Stop"'),
 ('"Guarda un solo macro"','"Stores a single macro"'),
 ('"Buscar actualizacion"','"Check for updates"'),
]
for a, b in pairs:
    assert a in s, "No encontrado: " + a
    s = s.replace(a, b)

i = s.index("class $modify(AgeBrowser")
s = s[:i].rstrip() + "\n"
open("src/main.cpp", "w", encoding="utf-8").write(s)

m = json.load(open("mod.json", encoding="utf-8"))
m["version"] = "v1.4.1"
m["description"] = "Floating menu: explore levels by year, noclip, safe mode, bot and auto-updater."
m["settings"].pop("enabled", None)
names = {"noclip":"Noclip","safe-mode":"Safe mode","auto-safe":"Auto safe mode",
 "speed":"Game speed","year":"Year","hide-player":"Hide player","hide-attempts":"Hide attempts"}
for k, n in names.items():
    m["settings"][k]["name"] = n
m["settings"]["safe-mode"]["description"] = "Progress is not saved"
m["settings"]["auto-safe"]["description"] = "Enables safe mode when using noclip, speed or the bot"
json.dump(m, open("mod.json", "w", encoding="utf-8"), indent=2, ensure_ascii=False)
print("OK")
