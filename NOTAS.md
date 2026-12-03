# LevelAge: estado del proyecto

Mod de Geode para Geometry Dash 2.2091, solo Android64. Geode SDK 6.1.0.
Desarrollado desde Termux, compilado con GitHub Actions.

## Qué tiene
- Filtro de niveles por edad (LevelBrowserLayer::loadLevelsFinished, usa GJGameLevel::m_uploadDate)
- Noclip, safe mode, auto safe mode, velocidad del juego (ajustes de Geode)
- Botón LevelAge en el menú principal que busca e instala actualizaciones desde las Releases de GitHub

## Pendiente o sin verificar
- Formato real de m_uploadDate: se asume texto tipo "2 years"
- Firmas de destroyPlayer, savePercentage, levelComplete y onQuit no verificadas
- Safe mode llama onQuit() dentro de levelComplete: puede crashear
- El actualizador reemplaza el .geode con el juego abierto: no probado
- No incluye CBF ni TPS bypass reales (se recomienda instalar esos mods aparte)

## Flujo
1. Editar src/main.cpp o mod.json
2. Subir el número de "version" en mod.json (el tag de la Release sale de ahí)
3. git push: Actions compila y publica la Release con el .geode
4. gh release download <tag> -D ~/levelage --clobber

## Errores de build
ID=$(gh run list --limit 1 --json databaseId -q '.[0].databaseId')
gh run view $ID --log-failed | grep -i error | head -n 20
