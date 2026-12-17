# Der fünfte Faden (AlexDemo)

`Spec.md` (v3.1) is the contract: every requirement, limit, stage and the final verification live there. `ENVIRONMENT.json` describes this Mac. This file adds the quality bar and the working method the spec leaves open. Where they disagree, `Spec.md` wins.

## Quality bar

The measure is the **jury**: a demoscene jury and a musician in front of this MacBook Air, sound on, lights off. Iterate until you would show the demo to them. The spec checklist is the floor. Time, tokens and iterations are unlimited (`ENVIRONMENT.json` → `limits`), so spend them.

- **Quality over bytes.** `alexdemo-64k` is the historical filename, not a byte budget. There is no required binary size or upper limit. Keep the executable unpacked; do not pad it to a target size. Record the signed file size for reference only, as specified in `Spec.md`.
- **One work.** One visual language (palette, light, materials, motion), one musical idea that develops, and every phase growing out of the one before along FROM NOISE TO ORDER.

## Direction first

Before any code, write `DIRECTION.md`: the core idea in two or three sentences, palette, motifs, musical concept (tempo, key or mode, instrumentation, form), and a timeline with second marks that maps phases, transitions and musical events onto each other. Measure all later work against it, and update it whenever the direction changes.

## Craft

**Visuals**
- Clean on the 2560 × 1664 Retina display: anti-aliasing, deliberate tone mapping, dithering or grain in gradients.
- Steady 60 fps on the M3, measured. When full resolution costs too much, render at a lower internal resolution and upscale deliberately.
- Transitions are designed moments (morph, emergence, resolution).
- "Alex" is built procedurally (SDF or geometry), ideally as the moment order arrives.

**Audio**
- Music in its own right: harmony, rhythm, arrangement, dynamics. Real synthesis plus mixing, reverb or delay, and a stereo image.
- Click-free at note boundaries, start, end and Escape. Soft limiter on the master. Roughly -16 to -12 LUFS integrated, with low end that carries on MacBook Air speakers.
- The audio callback is real-time safe: preallocated, lock-free, I/O-free.

**Sync**
- One clock: visual time derives from the audio playback position.
- Beats, accents and section changes show in the image by design, selectively.
- About 60 s, ending on a designed final moment.

## Self-review loop

Build a debug target from the same source (`make debug`, a compile-time define that is absent from the shipping binary) with:
- an offline WAV render of the full track to `/tmp/alexdemo/`;
- deterministic PNG frames at fixed times (every 0.5 s plus around each transition) to `/tmp/alexdemo/frames/`;
- seek to any time `t` and loop a window, for fast work on one scene;
- a per-frame CPU/GPU time log.

Each **round**: look at the frames (contact sheets and full-resolution details), analyze the audio (peak, loudness over time, spectrum per section, discontinuities), judge as the jury, write down the three biggest weaknesses, fix them, render again. A stage is done when a round turns up no weakness you would still fix. Stage 3 gets the most rounds. Check which Python modules exist before using one.

## Tools

Every tool on this Mac is available for development and verification. Shipped content stays procedural inside the binary. Working files, app projects and exports go to `/tmp/alexdemo/` or the project folder. Before using an ArtCraft app from `/Volumes/T7/Applications/`, read its skill in `~/.claude/skills/<name>/SKILL.md`.

- **Xcode 27.3**: `xcrun metal` to validate the embedded shader offline, `xctrace` (Metal System Trace, Time Profiler), `MTLCaptureManager` in the debug build, `otool`, `size`, `codesign`, `leaks`.
- **SoundCraft**: listening, spectrum and loudness of the WAV render, A/B between versions.
- **FilmCraft**: frames and WAV together, sync judged frame by frame.
- **EffectCraft**: motion and timing sketches for transitions.
- **PhotoCraft**: contact sheets, color and banding checks.
- **macOS**: `afinfo`, `afconvert`, `sips`, `screencapture`.

When a tool fails or asks for a permission, note it in the stage report and move to the next best tool.

## Done

The spec's final verification passes, shown with real command output in the final report. `README.md` and `DIRECTION.md` are current. The report names where the work is strong and where it is still weak.
