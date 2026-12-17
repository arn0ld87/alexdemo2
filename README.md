# alexdemo-64k

Echtzeit-Demo für macOS auf Apple Silicon, 62,5 Sekunden, Thema „From Noise to Order“. Ein loser Faden, ein Knäuel, ein Ruck, ein Gewölbe aus Saiten, ein Webstuhl ohne Webstuhl, ein Wort.

Bild und Ton entstehen vollständig zur Laufzeit in einer einzigen ausführbaren Datei. Sie lädt nichts nach, öffnet keine Dateien und nutzt nur Frameworks von macOS.

Größe: 137.648 Byte, signiert und ungepackt (gemessen am 17.12.2026, `make check` zeigt den aktuellen Wert). Die ursprüngliche Vorgabe von 64 KiB aus `Spec.md` gilt nicht mehr, der Name ist geblieben.

## Bauen und starten

Voraussetzung: Apple Silicon, Xcode oder die Command Line Tools.

```bash
make
```

```bash
./alexdemo-64k
```

Escape beendet die Demo jederzeit. Sonst endet sie von selbst.

| Ziel | Zweck |
| --- | --- |
| `make` | baut und signiert `alexdemo-64k` |
| `make test` | prüft die Partitur gegen die Musikregeln aus `DIRECTION.md` |
| `make check` | prüft Shader, Dateityp, Signatur und Bibliotheken |
| `make debug` | baut `build/alexdemo-debug` mit WAV-Export, Einzelbildern, Sprung zu jeder Stelle und Zeitmessung, auf Wunsch unsichtbar (`--hidden --mute`) |
| `make clean` | entfernt alles Gebaute |

## Aufbau

Alles folgt aus einer Partitur. Ihre Ereignisse (Zeit, Schaft, Stärke, Ort) treiben Ton und Bild: Was klingt, bewegt sich, und was sich bewegt, klingt. Die Bildzeit kommt aus der Position der Audioausgabe, einschließlich Geräte- und Anzeigelatenz.

| Datei | Inhalt |
| --- | --- |
| `src/config.h` | Zeitraster und Parameter pro Bild, gemeinsam für C und Metal |
| `src/score.c` | Partitur: 25 Takte bei 96 BPM, Ereignisse, Striche von Streichern und Bass, Spannungskurve, reine Stimmung |
| `src/synth.c` | Synthesizer: gezupfte Saiten als Wellenleiter, gestrichene Saiten aus Wavetables, Bass, Webstuhl als modales Schlagwerk, Hall, Limiter |
| `src/audio.c` | CoreAudio-Ausgabe, Uhr |
| `src/stage.c` | Regie: Kamera, Licht, Webmuster mit dem Wort „Alex“ |
| `src/shader.metal` | ein Grundelement, der Faden: Kurven, Seidenglanz, Unschärfe, Filmkurve |
| `src/video.m` | Metal-Pipeline: 4× MSAA in HDR, Lichthof, Hochskalierung |
| `src/main.m` | Fenster, Bildtakt, Escape, Laufzeit |
| `src/debug.m` | nur im Debug-Ziel |
| `tests/score_test.c` | Regeltest der Partitur |

Idee, Musik und Zeitplan stehen in [DIRECTION.md](DIRECTION.md), die Begriffe in [CONTEXT.md](CONTEXT.md), die Messwerte dieses Macs in [ENVIRONMENT.md](ENVIRONMENT.md).

## Herkunft

Prompt und Idee stammen von Cedric Mössner ([TheMorpheus407](https://github.com/TheMorpheus407)) aus dem [morphdemo-benchmark](https://github.com/TheMorpheus407/morphdemo-benchmark). `prompt.txt` ist von dort übernommen, `Spec.md` ist eine angepasste Fassung der dortigen `SPEC.md`.

## Lizenz

[MIT](LICENSE). Beide Namen im Lizenztext müssen bei jeder Weitergabe erhalten bleiben.
