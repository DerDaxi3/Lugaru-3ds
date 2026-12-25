# Lugaru-3ds

Port von [Lugaru: The Rabbit's Foot](https://osslugaru.gitlab.io) für den Nintendo 3DS.

Wolfire Games hat Lugaru 2014 unter der GPL freigegeben; dieser Port bringt die
Original-Kampagne mit Modellen, Animationen, Texturen und Sounds als
Homebrew-CIA auf altes und New 3DS.

## Features

- 3D-Terrain direkt aus der Original-Höhenkarte, mit Nebel am Levelrand
- Originale Skelettanimationen von Hasen und Wölfen, inklusive Konter-System
- Dialoge, Minimap mit Wegweiser, 3 Speicherslots mit Prüfsumme
- Getrennte Builds für altes 3DS (268 MHz) und New 3DS (804 MHz)

## Steuerung

| Eingabe | Funktion |
| --- | --- |
| Circle Pad | Laufen |
| L / R, Steuerkreuz oder C-Stick seitlich | Kamera drehen |
| C-Stick hoch/runter oder Touch-Wischen | Kamera neigen |
| A | Springen (mit B: hoher Sprung), Gespräch starten |
| B | Konter, wenn ein Gegner ausholt |
| Y | Tritt (laufend) / Derby (im Stand) |
| X | Kamera zum aktuellen Ziel drehen |
| START / SELECT / Pause-Feld | Pausemenü |

Im Pausemenü: Speichern, Kapitel wechseln, Hauptmenü. Im Spielstand-Menü
löscht X den gewählten Slot. Einstellungen (Drehtempo, Blick umkehren,
Karte) werden dauerhaft gespeichert.

## Bauen

Der Workflow [CIA](.github/workflows/build.yml) baut bei jedem Push beide
CIA-Dateien und lädt sie als Artefakt hoch. Lokal geht es so:

1. devkitARM von devkitPro installieren (`$DEVKITPRO` gesetzt)
2. `makerom` und `bannertool` in den PATH legen
3. Originaldaten verfügbar haben, z. B. `git clone --depth 1 https://gitlab.com/osslugaru/lugaru`
4. Daten konvertieren: `python3 prepare.py old|new <lugaru-repo> <projektordner>/source/map.h`
   (`old` = altes 3DS, `new` = New 3DS; benötigt Python mit Pillow)
5. Kopie von `$DEVKITPRO/examples/3ds/graphics/gpu/simple_tri` als Projektordner
   anlegen, `main.c` und `vshader.v.pica` nach `source/` kopieren, dann `make`

## Kollision

Der Spieler gleitet an steilen Felsen entlang statt hängen zu bleiben und wird
aus Felsdreiecken herausgeschoben, damit niemand im Stein stecken bleibt.

## Lizenz

Lugaru ist ursprünglich von Wolfire Games entwickelt und als freie Software
veröffentlicht worden. Dieser Port steht unter der GNU General Public License
Version 2 oder später, siehe [LICENSE](LICENSE).
