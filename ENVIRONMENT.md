# AlexDemo 64k · Lokale Umgebung

Am 17. Dezember 2026 auf dem Build- und Testgerät geprüft und mit der
macOS-Fassung von `ENVIRONMENT.json` abgeglichen. Es gilt `Spec.md` v3.0,
ausgenommen die exakte Dateigröße: Alex hat sie am selben Tag aufgehoben.

## Host und Werkzeuge

| Prüfung | Ergebnis |
| --- | --- |
| `uname -m` | `arm64` |
| `sw_vers` | macOS 27.3, Build 26C60 |
| `uname -r` | Darwin 27.3.0 |
| `xcode-select -p` | `/Volumes/T7/Applications/Xcode.app/Contents/Developer` |
| `xcodebuild -version` | Xcode 27.3, Build 27C47 |
| `xcrun clang --version` | Apple clang 21.0.0 (clang-2100.5.3.3), Target `arm64-apple-darwin27.3.0` |
| `xcrun ld -v` | ld-27200 |
| `xcrun --sdk macosx --show-sdk-path` | `/Volumes/T7/Applications/Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX27.3.sdk` |
| `/usr/bin/make --version` | GNU Make 3.81 |
| `xcrun metal --version` | 32023.928, übersetzt einen Test-Shader offline mit `-std=metal4.0` |
| Signatur | `/usr/bin/codesign`, ld signiert beim Linken ad hoc |
| Python | 3.15.3 ohne Zusatzmodule (kein numpy, scipy, PIL, matplotlib) |
| Analyse | ffmpeg 9.1 mit `ebur128`, `showspectrumpic`, `astats`, `tile`; `xctrace`, `leaks`, `shellcheck` |
| ArtCraft | SoundCraft 0.21.0, FilmCraft 0.21.1, EffectCraft 0.26.0, PhotoCraft 0.24.6 |

Das MacBook Air (Mac15,12) hat einen Apple M3 mit 4 Performance- und
4 Effizienzkernen, 16 GiB gemeinsamem Speicher, 8 GPU-Kernen und Metal 4.

Im macOS-SDK und unter `/System/Library/Frameworks` sind Cocoa, AppKit, Metal,
QuartzCore, MetalKit, AudioToolbox, CoreAudio, Accelerate und OpenGL vorhanden.
Die Demo verwendet Cocoa/AppKit, Metal mit `CAMetalLayer` aus QuartzCore,
AudioToolbox und CoreAudio.

## Anzeige (gemessen)

| Größe | Wert |
| --- | --- |
| Panel | 2560 × 1664 Pixel, 60 Hz |
| Eingestellter Modus | 1710 × 1112 Punkte, Framebuffer 3420 × 2224 Pixel, Skalierung 2,0 |
| Notch | oberste 37,5 Punkte der Anzeige |
| EDR | Reserve bis 2,0-fach über SDR-Weiß, 1,0 solange kein Programm sie anfordert, 2,0 während die Demo läuft |
| `CAMetalDisplayLink` | gibt einem Bild höchstens zwei Bildwechsel Zeit (`preferredFrameLatency` ist bei 2 begrenzt) und verbietet spätere Anzeigezeitpunkte. Mitten im Stück stieg die Verzögerung um einen Bildwechsel, dabei gingen ein bis zwei Bilder verloren |
| Eigener Bildtakt | Die Arbeit an einem Bild beginnt drei bis vier Bildwechsel (50 bis 67 ms) vor seiner Anzeige. Ausreißer bis 28 ms GPU-Zeit blieben ohne Lücke |
| Deckender Layer | Anzeigeverzögerung wechselt zwischen zwei und drei Bildwechseln, nicht deckend zwischen drei und vier. Annahme: macOS gibt deckende Vollbild-Layer zeitweise direkt aus. Die Demo meldet ihren Layer deshalb als nicht deckend |
| GPU-Takt | macOS senkt ihn so weit, dass ein Bild rund 14,5 ms braucht, egal welche Szene. Reine Rechenzeit bei vollem Takt: 2 bis 11 ms |
| GPU-Familie | Apple 9, Metal 3 und 4, Hardware-Raytracing, MSAA 1×, 2×, 4× |

macOS rechnet den Framebuffer auf das Panel herunter. Die Demo gibt deshalb in
Framebuffer-Auflösung aus und skaliert ihr Bild bewusst selbst dorthin. Wann ein
Bild auf dem Panel erscheint, misst sie über `presentedTime` und rechnet es in
die Bildzeit ein. Die ältere Messung ergab im Modell eine mediane Abweichung von 0,01 ms. Der physische Versatz zwischen Panel und Lautsprechern bleibt offen. Das aktuelle Verfahren beschreibt [Technik](docs/technik.md).

## Audio (gemessen)

| Größe | Wert |
| --- | --- |
| Standardausgang | MacBook Air Speakers, 2 Kanäle, 48.000 Hz |
| Puffer | 512 Frames, der Callback läuft 12,2 ms vor dem Ausgabezeitpunkt |
| Gerätelatenz und Streamlatenz | 74 und 947 Frames, zusammen 21,3 ms |
| `kAudioUnitProperty_Latency` | meldet 0, die Latenz muss aus der HAL gelesen werden |
| Stabilität der Uhr | Ursprung aus den Zeitstempeln streut über 1,2 s um 0,001 ms |

## Linker

`ld` legt jedes Segment auf 16-KiB-Grenzen. `-no_uuid` ist nicht brauchbar:
dyld bricht Programme ohne `LC_UUID` auf dieser macOS-Version ab.
