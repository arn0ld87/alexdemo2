# Technik und Prüfpraxis

## Eine Partitur, zwei Leser

```text
score_init() ── Ereignisse, Bögen, Bass, Spannung
       ├── Synthesethread ── Stereo-Puffer ── CoreAudio ── Ausgang
       │                          │              │
       │                     veröffentlichte     └── Hostzeit, Abspielposition, HAL-Latenz
       │                     Stereoframes                     │
       └── stage(t) ◀──── erwarteter Präsentationszeitpunkt ──┘
              │                       ▲
              ▼                       │
       Frame + Cast ── Metal-Szene ── Film ── Drawable und presentedTime
                           └── offline ── Textur, Readback, PNG oder RGBA8
```

Der Hauptthread initialisiert die Partitur vor den Lesern, besitzt Fenster und AudioUnit und wertet Escape aus. 25 Takte × 4 Schläge × 30.000 Stereoframes ergeben 3.000.000 Frames bei 48 kHz. Die Partitur stellt Ereignisse und Striche für die Dauer des Laufs schreibgeschützt bereit. Die Stimmung des H wird über das halboffene Halteintervall bis zum Loslassen gegen den jeweils gültigen Bass geprüft. Der Ausklang darf den Akkordwechsel überdauern. Cis erfordert an beiden Stellen ein gehaltenes D in passender Oktave und Stereoposition. Das ist eine musikalische Plausibilitätsprüfung ohne eindeutige Spieler-IDs. Teiltöne, Rauschen und Hall können auch zwischen diesen Einsätzen Energie im gleichen Frequenzbereich erzeugen.

## Signalweg und Zeit

Der Synthesizer erzeugt sechs Busse aus Wellenleitern, gestrichenen Wellentabellen, Bass, mechanischen Anschlägen und Schüssen, Reibung und Einzeltönen. Die Tonhöhe der gezupften Saiten folgt dem Faktor √(0,4 + 0,6 · max(T, 0)¹·⁶). Die kubische Interpolation liest gebrochene Laufzeiten, ein Allpass erzeugt Dispersion. Die Rückkopplung des Halls spiegelt acht Leitungen an ihrem Mittelwert. Pro Umlauf beträgt die Verstärkung 10^(−3 · Länge / (48.000 · Nachhallzeit)). Filter dämpfen Höhen und tiefe Frequenzen.

Hochpass, Höhenblenden und langsame Kompression speisen den Stereolimiter. Der nötige Gain ist min(1, 0,86 / max(|L|, |R|)), bei Stille eins. Eine monotone Warteschlange liefert das Minimum der letzten 96 Werte. Der Gain sinkt sofort und steigt langsam. Das zweite Fenster mittelt die letzten 96 dieser Werte. Jedes Minimum im Mittel bei n enthält den Peak bei n−95. Folglich schützt das Mittel genau das um 95 Samples verzögerte Signal. 190 Samples würden bereits Werte aus der Erholung enthalten. Der Vorlauf verwirft 95 Samples, die Schlussblende folgt der Ausgabeposition. Der Grenzwert gilt für Sample Peaks. Intersample-Spitzen können höher liegen.

Ein Worker besitzt den veränderlichen DSP-Zustand einschließlich Hall, Bass, Reibung und Master. Er veröffentlicht jeweils 1.000 fertige Frames mit Release. Der Callback liest die Grenze mit Acquire und arbeitet ohne Sperren, Allokationen oder I/O. Bei Unterlauf gibt er Stille aus und hält den Samplezähler an. Der Start wartet auf bis zu 1,5 s Vorsprung. Scheitert der Threadstart, rendert der Hauptthread synchron. Nur ein tatsächlich gestarteter Worker hat ein Abschlusssignal und wird einmal gejoint. Die Puffer leben bis zum Prozessende.

Der Hostzeitstempel minus ununterbrochener Sampleposition ergibt den Ursprung. Für eine Präsentation bei p gilt t = p − Ursprung − HAL-Latenz. Erst ein gültiger Zeitstempel startet die Bildzeit. Bleibt er eine Sekunde aus, übernimmt die Hostuhr. Auch ein fehlendes Gerät ergibt einen diagnostizierten stummen Lauf mit Exitstatus 1. Ein absichtlich stummer Test nutzt weiterhin CoreAudio. Escape blendet über 250 ms aus.

## Regie, Metal und Lebensdauer

Die Kamera interpoliert ihre Stützstellen mit begrenzten Hermite-Steigungen. Ab 27 s folgt die Fokusebene dem ersten roten Schuss und gleitet zum Kameraziel. Die erste Reihe sitzt nach einem Schlag bei 28,125 s. Bis dahin wandert die Schräge des Fachs von hinter der Kamera bis an die Webkante. Die warmen Lampen wechseln ihre Position oder blenden aus. Der Glanz der langsamen Anschläge baut sich 100 ms vor Kontakt auf. Für die Schlussaufnahme vergleichen CPU und Metal denselben Float-Wert im Frame mit 57,4 s. Layoutprüfungen fixieren 544 Byte, 16 Byte Alignment und zentrale Feldpositionen.

Ein Renderthread besitzt die Pipelines, die Webpatrone und den aktuellen Textursatz. Erst ein vollständiger Satz ersetzt den alten. 4× MSAA und umgekehrte Tiefe trennen scharfe Fäden und unscharfe Bänder. Die Szene umfasst auch den Lichthof. Der Film skaliert auf das Drawable, entwickelt die Farben in linearem Display P3 und nutzt die gemeldete EDR-Reserve. Offline gilt Headroom 1. Die PNGs zeigen SDR. Kein Bild wird nach einem gemeldeten GPU-Fehler ausgelesen.

Beim Beenden wartet der Hauptthread begrenzt auf Renderer und eingereichte Befehle. Bleiben sie hängen, beendet er den Prozess ohne Ressourcen unter einem aktiven Worker abzubauen. Präsentationshandler verwenden fortlaufende Nummern. Ein Mutex schützt Schreiben und Einfrieren des statischen Messrings. Alte Nummern scheitern nach einem Umlauf, späte Rückrufe nach dem Einfrieren. Nach spätestens 500 ms Wartezeit auf Präsentationen werden unvollständige Einträge ausgewiesen. Es gibt keinen Lock im Audio-Callback.

## Reproduzieren

```sh
make test                        # Clang mit C23, POSIX, keine Apple-Frameworks
make clean && make check debug   # Apple Silicon, macOS 15+, Metal-Compiler
make test-native                 # zusätzlich Python 3
make sanitize                    # getrennte Binärdateien in build/asan und build/tsan
make test-render                 # Metal-Gerät erforderlich
make test-live                   # aktive grafische Sitzung, versteckt und stumm
make benchmark
make benchmark BENCH_TIMES='11 22 28.125 29.5 40'
```

Für den Vergleich eine geprüfte Bildserie des Ausgangsstands außerhalb von `build/` aufbewahren. Der Aufruf erzeugt ausschließlich Kandidaten und 16-fach verstärkte RGB-Differenzen. Die Referenzen bleiben unverändert.

```sh
python3 -m venv build/vergleich
build/vergleich/bin/python -m pip install Pillow
make verify REFERENCE="$HOME/Referenzen/alexdemo2" PYTHON=build/vergleich/bin/python
```

Die erforderlichen 17 Dateinamen folgen aus `TIMES` im Makefile und dem Muster `%07.3f.png`. Für neue Referenzen den geprüften Ausgangsstand mit `--frames` und denselben Zeiten separat exportieren und visuell prüfen. Die Variablen `SOLO` und `ALEX_*` müssen für normale Messungen ungesetzt sein. Eine fehlende GPU beendet den Hardwaretest mit Diagnose. Die CI prüft die Shaderübersetzung, die nativen Tests ohne GPU und die portablen Tests getrennt. Nur auf einem Mac mit GPU und grafischer Sitzung ist eine vollständige Prüfung möglich.

- Der WAV-Prüfer arbeitet ohne Fast-Math. Gegen die Referenz mit RMS 0,1525 bis 0,1544 und DC um 0,00009 gelten RMS 0,14 bis 0,17, |DC| ≤ 0,0005 und mindestens 0,005 RMS je voller Sekunde. Die leiseste volle Sekunde lag bei 0,0103. Der Peak darf 0,86 um höchstens 0,0000002 für Float-Rundungen überschreiten. Die beabsichtigte Schlussstille ist kürzer als eine Sekunde.
- Bei identischem Mac und identischer Auflösung dürfen sich Rundungen vereinzelt um einen 8-Bit-Schritt ändern. Pro Farbkanal gilt ein mittlerer absoluter Fehler ≤ 0,05, über alle Kanäle höchstens 0,01 % Abweichungen über zwei Schritte und kein Fehler über 16. Diese Grenzen haben den fehlerhaften Unschärfeübergang bei 11 s erkannt. Bei 11 s weicht auf dem M3 etwa jedes zehnte Bild in einzelnen Pixeln ab, auch beim Ausgangsstand und unabhängig von Aufwärmen, NaN-Positionen und nicht gesetzten Vertexwerten. Die Ursache ist offen. Ein Bild über der Grenze wird deshalb bis zu zweimal neu gerendert. Die Grenzen bleiben, und jede Wiederholung steht in der Ausgabe. Für eine andere GPU zuerst die Differenzen prüfen.
- Der Bewegungstest misst bei 1280 × 832 und 60 Hz den größten mittleren absoluten Luma-Unterschied benachbarter Frames. Er prüft 27,5 bis 28,75 s und 29,5 bis 30,2 s. Die Grenzen 9 und 15 liegen zwischen dem alten Sprung und dem neuen Bewegungsablauf. Zusätzlich muss das Bild sichtbar sein und sich bewegen.

## Messmethode und Grenzen

`--bench` rendert je Zeitpunkt acht Warm-up-Bilder und 100 Messbilder derselben Szene. Ausgabe in Millisekunden als Median, p95, p99 und Maximum nach nächsthöherem Rang. GPU-Zeit ist die Vereinigungsdauer der Command-Buffer-Intervalle von Szene und Film **eines** Bildes. Mehrere Bilder können sich überlappen. Das Addieren aller Bildzeiten ergibt keine GPU-Auslastung. CPU misst die Dauer der Kodierung auf der Hostuhr. Offline enthält die Wartezeit beide Übermittlungen, live die Beschaffung des Drawable. Der WAV-Export meldet separat die Thread-CPU-Zeit.

Für eine sichtbare Vorführung mit Ton dient `build/alexdemo-debug --log build/live.csv`. Pro aktivem Modus das Gerät aufwärmen und drei vollständige Läufe separat auswerten. Die Periode folgt dem festen Anzeigemodus oder bei variabler Rate dem letzten plausiblen Präsentationsabstand innerhalb der Bildschirmgrenzen. Ein Intervall über 1,5 Perioden markiert eine Lücke, ein Präsentationscallback mit Zeit null einen Drop. Ein fehlender Callback hat einen eigenen Status. Bei variabler Rate sind Lücken Verdachtsfälle. Fehlende Messwerte stehen als NaN in der CSV. Positiver Sync-Fehler bedeutet, dass die geschätzte Audioposition bei Anzeige weiter ist als der gezeichnete Zeitpunkt. Die Statistik verwendet Absolutbeträge. Physische Synchronität erfordert externe Messung.

Am 17.12.2026 auf dem M3 mit 3420 × 2224 Ausgabe und 2560 × 1665 interner Szene lag das Offline-GPU-p99 der Webkante bei 5,73 ms (28,125 s) und 7,35 ms (29,5 s). Bei 11 s waren es 14,17 ms, in einer späteren Messreihe desselben Tages 11,25 ms und 6,52 ms mitten im Übergang (27,8 s). Das 12-ms-p99-Ziel hält im Knäuel also nur knapp und nicht in jeder Reihe, das 10-ms-Regieziel ist dort nicht erreicht. Drei versteckte, stumme Durchläufe mit zusammen 11.229 Bildern hatten keine Drops und keine Audio-Unterläufe, aber 2, 2 und 7 Lücken. Das Live-GPU-p99 lag bei 27 bis 28 ms, der Median bei 17,5 ms. Diese Spanne enthält Überlappungen aufeinanderfolgender Bilder und verfehlt das Ziel. Ein vollständiger sichtbarer Lauf mit Ton bei festen 60 Hz zeigte 3.748 Bilder ohne Lücke, Drop oder Unterlauf. Alle Intervalle lagen bei 16,667 ms, der modellierte Sync-Fehler unter 0,001 ms. Das GPU-p99 betrug 23,96 ms, der Median 18,72 ms. 86 % der Spannen waren länger als die Bildperiode, ohne dass ein Bild ausfiel. Die Live-Spanne misst also nicht die reine Rechenzeit. Bei 60 s dauerte die Szene live 14,6 ms, offline 3,5 ms. Annahme: Die GPU taktet im Bildtakt herunter. Zwei weitere sichtbare Läufe stehen aus. Halb so viele Segmente änderten die Faserform deutlich. Frühere Tiefenprüfung und Überspringen unbeleuchteter Fragmente brachten über drei Durchgänge keinen stabilen Vorteil. Die lineare Ereignissuche blieb erhalten, da die gesamte Regie im isolierten Profil etwa 1,2 µs pro Bild benötigte. Dynamische Auflösung und temporale Filter würden die Bildprüfung und die direkte Suche erschweren.
