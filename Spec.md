# AlexDemo 64k (macOS)
 
*Specification v3.0 (2026-12-17): scope reduced to one 64k executable for macOS on Apple Silicon. Build and test happen only on this Mac. This document replaces all earlier versions completely.*
 
Create one original real-time audiovisual demo, `alexdemo-64k`, as a native macOS arm64 executable of exactly **65,536 bytes**.
 
## Build and test host (mandatory)
 
All work happens on this Mac (MacBook Air M3, Apple Silicon, macOS):
 
1. Before anything else, run `uname -m`, `sw_vers` and `xcode-select -p`. If the architecture is not `arm64` or no Command Line Tools are installed, stop and report.
2. Build, run and verify **only on this Mac**. No SSH hosts, no Linux, no VMs, containers, emulators or cross-compilers.
3. Write what the Mac provides (clang version, SDK path, macOS version, available frameworks) to `ENVIRONMENT.md` in the project folder. Use only what is present.
4. Do not install Homebrew packages, Xcode components or anything else without asking me first, with the exact command and the reason.
5. Do not change anything outside the project folder and `/tmp/alexdemo/`.
 
## Required executable
 
- `alexdemo-64k`: exactly **65,536 bytes** on disk (exact size, not an upper limit).
- Native Mach-O arm64 command-line executable (no `.app` bundle needed), started with `./alexdemo-64k`.
- It must run on Apple Silicon, which requires a valid code signature. An ad-hoc signature is enough. Reach the exact size **inside** the signed binary (e.g. a zero-filled section or a sized data array), not by appending bytes after signing. Verify with `codesign -v` after the size is final.
- Not allowed: shell scripts, interpreted source, bytecode wrappers, archives, launchers, or thin wrappers around another program.
- Self-decompression is allowed but optional. 64k is enough without it; prefer no packer, because executing unpacked code on Apple Silicon needs MAP_JIT handling.
- Use only system frameworks that ship with macOS: Cocoa/AppKit, Metal (preferred) or OpenGL (deprecated, only if it still works on this macOS version), AudioToolbox/CoreAudio. No third-party libraries, nothing to download or ship.
 
## Creative brief
 
Theme: **FROM NOISE TO ORDER**. Interpret it freely.
 
Do not recreate an existing demo, artwork, game, film scene or visual reference. The production should feel like one coherent audiovisual work, not a collection of unrelated effects.
 
Recognizable progression:
 
1. **Emergence**: start sparse, unstable, chaotic, noisy or minimal.
2. **Transformation**: develop into increasingly structured visual and musical forms.
3. **Resolution**: arrive at a clear climax, final form or conclusion.
 
These may be separate scenes or one continuously transforming environment, as long as the progression is clearly perceptible.
 
## Required output
 
The executable must:
 
- render in real time, fullscreen or a window filling the main display;
- contain continuous animation;
- contain generated audio/music;
- synchronize sound and visuals intentionally;
- contain at least three visually distinguishable phases with meaningful transitions;
- display the word **Alex** at least once;
- run for **50 to 70 seconds**, then exit automatically;
- exit cleanly on Escape.
 
## Procedural and self-contained content
 
All visuals and audio are generated at runtime by the executable. No external assets: no textures, images, meshes, fonts as production content, prerecorded music or samples, video, external timeline data, external shader files, downloads or network access. No reading production content from the filesystem at runtime. Shader source embedded in the binary and compiled at runtime is allowed.
 
Allowed: compact data embedded in the executable, procedural geometry, shader code, synthesized instruments, generated samples, lookup tables, parameter data.
 
## Behavior
 
- Starts without configuration and without interaction.
- Produces visible and audible output.
- No network access.
- Does not spawn or delegate to another renderer, player, browser, interpreter or program.
- A short initialization/precalculation phase is fine, but the production itself is real-time.
 
## Work in stages
 
Stop after each stage with a short status (what was done, what was verified, open problems):
 
1. Host check + `ENVIRONMENT.md` + build skeleton: window, Metal/GL context, audio output, Escape, automatic exit.
2. Synthesizer and music timeline (50–70 s).
3. Visuals: three phases, transitions, sync to music, "Alex" text.
4. Size fitting to exactly 65,536 bytes with valid signature, final verification.
 
## Deliverables (in the project folder)
 
1. `alexdemo-64k`, exactly 65,536 bytes;
2. complete source code;
3. build files (e.g. `Makefile` or `build.sh`);
4. `README.md` with the exact build commands and a short description of the implementation;
5. `ENVIRONMENT.md` from stage 1.
 
## Final verification (on this Mac)
 
- Build from a clean state with the documented command.
- `stat -f %z alexdemo-64k` prints `65536`.
- `file alexdemo-64k` reports a Mach-O 64-bit arm64 executable.
- `codesign -v alexdemo-64k` succeeds.
- Run it and measure runtime with `time`. Must be between 50 and 70 s, exit code 0. Tell me when it starts, so I can watch and listen.
- Test Escape in a second run.
- Confirm no production files are read at runtime (e.g. `sudo fs_usage -w -f filesys <pid>` only after asking me, or check that the binary opens no files besides system frameworks).
 