# Der fünfte Faden

![Titelgrafik zu Der fünfte Faden: Helle und krapprote Seidenfäden formen aus einem losen Knäuel ein Gewebe.](docs/der-fuenfte-faden.svg)

**From Noise to Order.** Ein loser Faden fängt Licht. Aus dem Knäuel wird ein Gewölbe aus Saiten, aus Saiten wird Stoff. Wenn nach 45 Sekunden der fehlende fünfte Ton erklingt, steht im Gewebe ein Wort: **Alex**.

**62,5 Sekunden · Apple Silicon · Metal + CoreAudio · Bild und Ton in Echtzeit**

[Starten](#bauen-und-starten) · [Ablauf](#drei-phasen-ein-faden) · [Technik](#aufbau) · [Spezifikation](Spec.md)

## Drei Phasen, ein Faden

| Zeit | Bild und Ton |
| :--- | :--- |
| **00,0–20,0 s · Entstehung** | Ein Glanzlicht macht den ersten Faden sichtbar und hörbar. Eine Ratsche zieht das Knäuel straff, und aus einzelnen Klicks entsteht ein Puls. |
| **20,0–45,0 s · Verwandlung** | Ein Ruck spannt die Fäden zum Gewölbe. Dann schießt ein roter Faden quer durchs Bild: Das Gewebe entsteht, der Rhythmus beschleunigt, und bei 42,5 s reißen Bild und Ton ab. |
| **45,0–62,5 s · Auflösung** | Das zuvor ausgesparte Fis macht aus dem offenen Klang D-Dur. Licht fällt auf „Alex“. Am Ende bleibt wieder ein einzelner Faden, diesmal gespannt. |

Die [Regiepartitur](DIRECTION.md) beschreibt Licht, Harmonie und Übergänge im Detail. Die Titelgrafik ist eine Illustration, kein Standbild aus der Demo.

## Bauen und starten

Zum Bauen brauchst du einen Mac mit Apple Silicon, macOS 15 oder neuer und eine aktuelle Apple-Clang-Toolchain. Für die Offline-Prüfung mit `make check` muss auch der Metal-Compiler installiert sein.

```bash
git clone https://github.com/arn0ld87/alexdemo2.git
cd alexdemo2
make
./alexdemo-64k
```

**Escape** beendet die Demo jederzeit. Sonst endet sie von selbst.

Die Demo ist eine einzelne signierte Mach-O-Datei. Geometrie, Shader und Musik brauchen keine externen Produktionsdateien und keinen Netzwerkzugriff. `alexdemo-64k` ist weiterhin der Dateiname aus dem ursprünglichen Benchmark; **es gibt kein 64-KiB-Limit mehr**.

| Ziel | Zweck |
| :--- | :--- |
| `make` | Baut und signiert `alexdemo-64k`. |
| `make test` | Prüft Partitur, Zeitbereiche und Messring mit Clang ohne Apple-Frameworks. |
| `make check` | Prüft den Shader, zeigt Dateityp und Bibliotheken, verifiziert die Signatur und gibt die tatsächliche Dateigröße aus. Die Größenangabe ist kein Grenzwert. |
| `make debug` | Baut `build/alexdemo-debug` mit WAV-Export, Einzelbildern, Zeitsprung und Zeitmessung. Für einen unsichtbaren, stummen Lauf gibt es `--hidden --mute`. |
| `make test-audio` | Prüft Limiter, Signalweg, Neustart, verschiedene Blockgrößen, WAV und Audiofehler. |
| `make test-native` | Ergänzt Kamera, Regie und negative CLI-Tests auf macOS. |
| `make sanitize` | Führt ASan/UBSan und TSan getrennt aus. |
| `make test-render` | Rendert 17 PNGs und prüft Fehlerfälle auf einer Metal-GPU. |
| `make test-live` | Prüft Start, Gerätefehler, Escape und fehlende Drawables in einer grafischen Sitzung, versteckt und stumm. |
| `make benchmark` | Misst Szene und Film an festen Zeitpunkten nach dem Aufwärmen. |
| `make regression REFERENCE=/pfad/zur/referenz` | Vergleicht PNGs und prüft die Kamerafahrt an der Webkante. |
| `make verify REFERENCE=/pfad/zur/referenz` | Führt Build, native Tests, Sanitizer, Bildvergleich und versteckte Live-Tests aus. |
| `make clean` | Entfernt die erzeugten Dateien. |

Die [technische Anleitung](docs/technik.md) beschreibt Voraussetzungen, Signalweg, Zeitmodell, Bildvergleich und Messgrenzen. Nur der Bildvergleich benötigt Pillow. Ein normaler Start öffnet das Vollbild mit Ton.

```bash
make debug
build/alexdemo-debug --wav build/musik.wav
build/alexdemo-debug --frames build/standbilder 3 23 33 46
build/alexdemo-debug --size 1280 832 --frames build/webkante 27:31:0.1
build/alexdemo-debug --hidden --mute --from 27 --to 31 --log build/probe.csv
```

## Aufbau

**Eine Partitur, eine Uhr.** Zeit, Schaft, Stärke und Ort eines Ereignisses treiben Klang und Bewegung zugleich. Die Bildzeit folgt der für die nächste Präsentation berechneten Audioposition. Fehlt die Audioausgabe, läuft das Bild mit der Systemuhr weiter. Die Demo meldet den Ausfall und endet mit Status 1.

| Baustein | Aufgabe |
| :--- | :--- |
| [Partitur](src/score.c) | 25 Takte bei 96 BPM; musikalische Ereignisse, Streicher und Bass, Spannungskurve und reine Stimmung. |
| [Synthese](src/synth.c) · [Audioausgabe](src/audio.c) | Gezupfte Wellenleiter, gestrichene Wavetables, modales Schlagwerk und Hall; CoreAudio liefert die Zeitbasis. |
| [Regie](src/stage.c) · [Shader](src/shader.metal) | Kamera, Licht und Webmuster; der Seidenfaden als einziges grafisches Grundelement. |
| [Video](src/video.m) · [Zeit- und Frameparameter](src/config.h) | Metal-Pipeline mit HDR, 4× MSAA, Lichthof und Hochskalierung. |
| [Einstieg](src/main.m) · [Debug](src/debug.m) · [Partiturtest](tests/score_test.c) | Fenster und Laufzeit, Werkzeuge für Einzelbild und Audio sowie Tests der Musikregeln. |

[Begriffe](CONTEXT.md) · [Messwerte und Build-Umgebung](ENVIRONMENT.md)

## Herkunft und Lizenz

Die Benchmark-Aufgabe stammt von Cedric Mössner ([TheMorpheus407](https://github.com/TheMorpheus407)) aus dem [morphdemo-benchmark](https://github.com/TheMorpheus407/morphdemo-benchmark). [`prompt.txt`](prompt.txt) dokumentiert die Vorlage; [`Spec.md`](Spec.md) enthält die für dieses Repo gültige Fassung.

[MIT](LICENSE). Bei Weitergabe bleiben beide Urheberhinweise erhalten.
