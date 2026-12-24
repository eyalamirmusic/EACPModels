# Web performance plan

Goal: get our web demos close to the speed of
https://github.com/fanhhh1103/afterlight-abandoned-pool-3d, which bakes its
bounce light, draws its sun shadow once and reuses its reflections. We never
timed that demo ourselves.

## Current state (2026-12-24)
- Everything is on branch `web-performance`, in a pull request against `main`, on
  top of 471b2c3 (Raceway).
- **Tested: tree cdb25e4e** (all but later edits to this file). Full ctest on
  linux, win and studio: 183 of 184 passed on each,
  `BlenderExport.exportWithBlender` skipped. All 11 web pages build.
- **Left before merging:** the Chrome checks under "Next". On 2026-12-24
  `studio`'s screen was locked and other jobs kept it busy, so none ran.
- Before the merge: `refs/backup/web-performance-before-main` and the top stash.
- eacp `develop` 40475a94 or later has all we need; no eacp change is needed.
- This file used to hold the Vault demo's plan; `git show f2691a2:plan.md` has
  it. The Raceway demo's plan is at `git show 471b2c3:plan.md`.

## Built
- **Frame-time readout**: `Y`, Settings or `--frame-times`; on the web
  `Page.html?arg=--frame-times`. README "Frame times" has the details.
- **Lighter defaults at `DeviceQuality::Reduced`** (web, iOS, Android): ray
  tracing starts off in Conservatory and RallyCockpit (`--rt` turns it on), and
  Conservatory draws fewer shadow maps a frame.
- **Light Conservatory** for web and mobile: 1.66M triangles instead of 7.51M,
  12.1 MB instead of 30.4 MB.
- **RallyCockpit** draws its repeated objects as instances, grouped by 100 m
  cell: 151 scene draws instead of 3854, on every platform.
- **Shadows**: posed casters redraw only when their pose changes. New
  `cascadeMargin` and `windInterval` are off, and no demo sets them.
- **Conservatory's lantern shadow** refreshes every 2 frames at Reduced, not
  every 6 (`pointFacesPerFrame` 3, was 1). At 6 it visibly jumped, worst at 75 s
  of the tour. Costs 2 more 256 px maps a frame; not timed yet.
- **Reflection probe**: captures a room once and reflects it with box
  projection. Vault uses it only while ray tracing is off.
- **Exposure and glass**: 3 reduce passes instead of 6, and no glass work when
  no glass is visible. No measurable gain on an RTX 5070 Ti.
- **Adaptive quality** at Reduced in Conservatory, SunkenTemple, Vault and
  RallyCockpit: lowers the render scale, then drops ray tracing. Steadily missed
  frames now count as late below about 57 fps; before, 54 fps passed as on time.
- **Ray tracing switch without a freeze** (`Tracing/TracingSwitch`): on the web
  the old picture keeps drawing while the new pipelines compile.

## Fixed on 2026-12-24: tests pass, not yet seen in a browser
- **Vault's probe capture is spread over frames**, to shorten the pause when ray
  tracing goes off.
- **How adaptation drops ray tracing**: a drop that did not help, or a try that
  was interrupted (slow CPU, a new resolution, `T`, adaptive quality turned
  off), is taken back and never counts as a success. After `T` during a scale
  try, expect a few seconds at full scale.
- **RallyCockpit, `T` at 100% scale**: the wait drew a single-sample depth pass
  inside a 4x scene pass, so frames were rejected.
- **Probe capture's sun shadows** came from the wrong cascade. No demo showed it:
  only Vault uses the probe, and it has no directional light. A probe well
  outside the scene bounds could still pick a wrong cascade.
- **RallyCockpit on D3D12** compiles no shader at first use, with or without ray
  tracing (off-screen runs; it was 8 and 10).

## Browser results
Chrome 159 on `studio` (M4 Max), pixel ratio 2, output about 2560 wide,
uncapped, average frame ms (GPU ms, CPU ms), from snapshot 2b576abf, before
adaptive quality and the lantern shadow change.

| Demo | Old, no RT | New, no RT | New, RT |
|---|---|---|---|
| Conservatory | 16.6 (13.5, 8.6) | **9.9** (8.1, 7.3) | 23.8 (21.3, 8.9) |
| RallyCockpit | 79.4 (10.2, 67.5) | **8.5** (8.3, 3.1) | 17.2 (15.2, 3.7) |
| Vault | 2.4 (2.6, 0.4) | 2.4 (2.6, 0.4) | 3.9 (4.2, 0.5) |
| SunkenTemple | 5.2 (3.4, 4.3) | 5.4 (3.4, 4.5) | 6.3 (5.4, 5.0) |

- With vsync, all four hold 60 fps at their web defaults. All ten demos load
  and draw with no console errors.
- In Conservatory without RT, shadows cost 1.4 ms of GPU and 1.8 of CPU, water
  1.1. No other single effect is worth cutting.
- Whole-frame GPU times are reliable. Per-pass times are not on Metal.
- **Adaptive quality**, under a simulated GPU load, before the 54 fps fix: steps
  down 75, 67, 50%, then RT off, and climbs back. No flashes. A hidden tab and a
  slow CPU change nothing, and `U` and `T` choices stick. The path without GPU
  times has not run in a browser.
- **Longest pause when switching ray tracing** (first press, before to after,
  ms, tree 46d0d8ae):

| Demo | Turning off | Turning on |
|---|---|---|
| SunkenTemple | 584 to 20 | 515 to 59 |
| RallyCockpit | 538 to 62 | 551 to 53 |
| Conservatory | 735 to 75 | 854 to 109-125 |
| Vault | 723 to 245-306 | 240 to 32 |

## Next
1. In Chrome on `studio`, with its screen unlocked and nothing heavy running. The
   pages of tree cdb25e4e are in `/tmp/ft-studio/pages-cdb25e4e`.
   - Vault's switch, first press on a fresh page, 6 loads each way (goal: under
     100 ms; it was 245-306 ms off, and once an unexplained 4 s). For off:
     `node switch.mjs <new log name> <pages> Vault "--no-adaptive-quality --rt"`
     in `/tmp/ft-switch`; for on, the same with `--no-rt`.
   - RallyCockpit's `T` at 100% scale: no console errors.
   - Raceway loads and draws (never tried in a browser).
   - The slowed-GPU Conservatory run that used to read "on time" at 54 fps, and
     ray tracing coming back when dropping it did not help.
   - Conservatory's time with the new lantern shadow.
2. CI on the pull request, then review and merge.
3. Try the pages on a slower laptop and a phone; every browser number so far is
   from an M4 Max. Raceway's page is 40 MB and Conservatory's 35 MB.

## Later
- Raceway accepts `--rt`, `--frame-times` and `--adaptive-quality` but ignores
  them: make them work or don't offer them.
- ClockworkWorkshop compiles 6 shaders at first use on D3D12.
- While ray tracing switches on, particles or blur may briefly show through thick
  or rough glass (from reading only).
- Readout: the end of its Frame line is cut off at the right edge.
- `U` and `T` do nothing on the web until the picture is clicked.
- RallyCockpit is uneven uncapped: p50 3.8 ms, p95 30.5 ms, from one clean run.
- Vault: the gem in the glass case looks almost black in one screenshot, and
  nobody has checked whether that is meant.
- Lights don't follow animated nodes: Conservatory's lanterns sway, their light
  doesn't (`GpuModel.cpp:154` reads lights once, at upload).
- Conservatory's CPU time (7.3 ms) is close to its GPU time. Splitting still and
  moving shadow casters into separate maps would cut both.
- Vault's probe leaves a grey rim on the door that ray tracing doesn't.

## Decisions for the user
- **Baked bounce light for Vault**: designed (a probe grid of about 80 KB, baked
  with our own tracer), not started. It would make Vault brighter and warmer
  than today. On these numbers Vault doesn't need it for speed.
- **Vault's rect lights cast no shadow without ray tracing**: a separate
  follow-up, if wanted.

## To clean up
- Worktrees `~/Code/eacpmodels-shadows`, `-conservatory`, `-probes` and `-rally`
  (branches `web-perf-*`): their changes are merged into `web-performance`, but
  they are staged there too, so remove them once this is committed.
- Once this is committed: the backup ref and top stash above,
  `linux:~/Code/tmp-webperf-merge` and `win:C:/Code/tmp-webperf-win`.
- On `studio`, once the checks above are done: `/tmp/ft-studio` (pages and
  timing scripts), `/tmp/ft-adaptive` (`run.mjs`, slowed-GPU runs) and
  `/tmp/ft-switch` (`switch.mjs`, switch pauses).
