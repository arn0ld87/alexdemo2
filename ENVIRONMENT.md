# AlexDemo 64k · Lokale Umgebung

Am 17. Dezember 2026 auf dem Build- und Testgerät geprüft und mit der
macOS-Fassung von `ENVIRONMENT.json` abgeglichen. Es gilt `Spec.md` v3.0.

| Prüfung | Ergebnis |
| --- | --- |
| `uname -m` | `arm64` |
| `sw_vers` | macOS 27.3, Build 26C60 |
| `uname -r` | Darwin 27.3.0 |
| `xcode-select -p` | `/Volumes/T7/Applications/Xcode.app/Contents/Developer` |
| `xcodebuild -version` | Xcode 27.3, Build 27C47 |
| `xcrun clang --version` | Apple clang 21.0.0 (clang-2100.5.3.3), Target `arm64-apple-darwin27.3.0` |
| `xcrun --sdk macosx --show-sdk-path` | `/Volumes/T7/Applications/Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX27.3.sdk` |
| `/usr/bin/make --version` | GNU Make 3.81 |
| `xcrun --find metal` | Metal-Compiler vorhanden. Der Test-Shader wird zur Laufzeit kompiliert. |
| Signatur | `/usr/bin/codesign` |

Das MacBook Air (Mac15,12) hat einen Apple M3 mit 4 Performance- und
4 Effizienzkernen, 16 GiB gemeinsamem Speicher, 8 GPU-Kernen und Metal 4.
`system_profiler` meldet das interne Retina-Display mit 2560 × 1664 Pixeln als
Hauptbildschirm und die eingebauten Lautsprecher mit zwei Kanälen bei 48.000 Hz
als Standardausgang.

Im macOS-SDK und unter `/System/Library/Frameworks` sind Cocoa, AppKit, Metal,
QuartzCore, MetalKit, AudioToolbox, CoreAudio und OpenGL vorhanden. Die Demo
verwendet Cocoa/AppKit, Metal mit `CAMetalLayer` aus QuartzCore und AudioToolbox
für die Core-Audio-Ausgabe. Alle Werkzeuge und Frameworks sind lokal vorhanden.
