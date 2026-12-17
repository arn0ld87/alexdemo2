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

Voraussetzung für den Build: Mac mit Apple Silicon, macOS 15 oder neuer und Xcode oder die Command Line Tools.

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
| `make test` | Prüft die Partitur gegen die Musikregeln aus [DIRECTION.md](DIRECTION.md). |
| `make check` | Prüft den Shader, zeigt Dateityp und Bibliotheken, verifiziert die Signatur und gibt die tatsächliche Dateigröße aus. Die Größenangabe ist kein Grenzwert. |
| `make debug` | Baut `build/alexdemo-debug` mit WAV-Export, Einzelbildern, Zeitsprung und Zeitmessung. Für einen unsichtbaren, stummen Lauf gibt es `--hidden --mute`. |
| `make clean` | Entfernt die erzeugten Dateien. |

## Aufbau

**Eine Partitur, eine Uhr.** Zeit, Schaft, Stärke und Ort eines Ereignisses treiben Klang und Bewegung zugleich. Die Bildzeit folgt der Audioausgabe, einschließlich Geräte- und Anzeigelatenz.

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
