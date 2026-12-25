# Web performance plan

Goal: get our web demos close to the speed of
https://github.com/fanhhh1103/afterlight-abandoned-pool-3d, which bakes its
bounce light, draws its sun shadow once and reuses its reflections. We never
timed that demo ourselves.

## Current state (2026-12-24)
- **Merged to `main`** as 672d514 (PR #28), and the web pages are deployed.
- **Tested: tree cdb25e4e.** Full ctest on linux, win and studio: 183 of 184
  passed on each, `BlenderExport.exportWithBlender` skipped. All 11 web pages
  build. The Chrome checks ran after the merge and found no errors.
- Before merging 471b2c3 in: `refs/backup/web-performance-before-main` and the
  top stash.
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
  of the tour. Costs 2 more 256 px maps a frame: about 0.4 ms in Chrome.
- **Reflection probe**: captures a room once and reflects it with box
  projection. Vault uses it only while ray tracing is off.
- **Exposure and glass**: 3 reduce passes instead of 6, and no glass work when
  no glass is visible. No measurable gain on an RTX 5070 Ti.
- **Adaptive quality** at Reduced in Conservatory, SunkenTemple, Vault and
  RallyCockpit: lowers the render scale, then drops ray tracing. Steadily missed
  frames now count as late below about 57 fps; before, 54 fps passed as on time.
- **Ray tracing switch without a freeze** (`Tracing/TracingSwitch`): on the web
  the old picture keeps drawing while the new pipelines compile.

## Fixed on 2026-12-24
- **Vault's probe capture is spread over frames**, to shorten the pause when ray
  tracing goes off.
- **How adaptation drops ray tracing**: a drop that did not help, or a try that
  was interrupted (slow CPU, a new resolution, `T`, adaptive quality turned
  off), is taken back and never counts as a success. After `T` during a scale
  try, expect a few seconds at full scale. This is for lateness of unknown cause:
  when GPU times show the GPU is the limit, the lowest level is kept on purpose
  (`QualityGovernor/aHopelessGpuEndsAtTheLowest`).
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
adaptive quality and the lantern shadow change. These are at the web's default
render scale: 54% in RallyCockpit (1390x663) and 55% in Conservatory.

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
  slow CPU change nothing, and `U` and `T` choices stick.
- **Checked on tree cdb25e4e**, all with no console or WebGPU errors:
  - Raceway loads and draws. RallyCockpit's `T` works at 100% scale.
  - Vault's longest pause at the first switch, 6 loads each way: 20-32 ms off,
    31-45 ms on. No 4 s pause.
  - Conservatory without RT: 10.3 ms (8.0, 8.2), 3 clean runs.
  - Conservatory held at 53 fps steps down to 75, then 67%, and reaches 60 fps.
  - Vault under a hopeless load: without GPU times, ray tracing comes back after
    its drop fails to help; with them it stays off, as intended.
- **RallyCockpit at 100% scale without RT is slow**: about 45 ms (GPU 44), against
  18 with RT. Snapshot `pages-new` is the same, so it is not a regression.
- **Longest pause when switching ray tracing** (first press, before to after,
  ms, tree 46d0d8ae):

| Demo | Turning off | Turning on |
|---|---|---|
| SunkenTemple | 584 to 20 | 515 to 59 |
| RallyCockpit | 538 to 62 | 551 to 53 |
| Conservatory | 735 to 75 | 854 to 109-125 |
| Vault | 723 to 245-306 | 240 to 32 |

## Next
1. Try the pages on a phone and a slower laptop; every browser number so far is
   from an M4 Max. Raceway's page is 40 MB and Conservatory's 35 MB.
   - iPhone: a throwaway app with a web view that opens each page and logs its
     frame times and errors. Web views run at 60 fps by default.
   - The iOS 27.0 simulator can't run the pages: `navigator.gpu` exists, but
     `requestAdapter()` returns null. WebKit added support on 2026-12-11.
2. RallyCockpit without RT at 100% scale. Likely cause, from reading only:
   `CockpitView::setRayTracing` uses 4x MSAA when ray tracing is off and one
   sample when it is on.

3. Without a WebGPU adapter a page says it is running and shows an empty box (seen
   with LitScene): show a message instead.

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
  (branches `web-perf-*`): their changes are staged there too. Confirm they are in
  `main`, then remove them.
- The backup ref and top stash above, `linux:~/Code/tmp-webperf-merge` and
  `win:C:/Code/tmp-webperf-win`.
- On `studio`, after the phone and RallyCockpit work: `/tmp/ft-studio` (pages and
  timing scripts), `/tmp/ft-adaptive` (`run.mjs`, slowed-GPU runs),
  `/tmp/ft-switch` (`switch.mjs`, switch pauses) and `/tmp/ft-final`.
