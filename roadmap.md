# lxa Roadmap — Reference-Driven Era

`lxa` follows `AGENTS.md`: no crashes, system libraries fully implemented, third-party libraries never stubbed, **zero failing tests at phase completion**, and a roadmap update on every completed or deferred phase. This roadmap replaces the v0.10 roadmap (Phases 1–159c). That roadmap is archived in `doc/roadmap-legacy.md`; the git history has the full details.

---

## North Star

> **Run unmodified, OS-friendly AmigaOS 3.x applications on Linux so they behave the same as on a real Amiga — what WINE does for Windows.**

"The same" must be measurable, not a matter of opinion:

| Level | Definition |
|---|---|
| **Structural equivalence** | For a scripted scenario, the Intuition tree lxa produces matches real AmigaOS 3.1. The tree covers screens, windows, geometry, flags, gadgets, menus, IDCMP masks and fonts. |
| **Visual equivalence** | Window-relative pixels match the real OS by **pen index** (not RGB), with a per-scenario tolerance budget. |
| **Behavioural equivalence** | stdout, exit codes, files written and the library call/return trace match the real OS. |
| **App rating** | Each app gets a WINE-AppDB-style rating (Platinum / Gold / Silver / Bronze / Garbage), computed from the three levels above over its scenarios. |

**1.0 release criterion**: 25 real applications rated Gold or better, including the twelve of M5W on workflow coverage, every rating backed by reference goldens, and no stubbed system-library LVO left that any corpus app calls.

---

## Why a New Roadmap — Audit Findings (2026-10)

lxa has a strong core: a 68030 CPU, about 150k lines of library code, a host-side test API with window, gadget and menu introspection plus a text hook, 633 GTest cases and a green suite. The way it was being developed, however, had hit a ceiling:

1. **The expected results never came from a real Amiga.** All 225 m68k test programs check themselves (`PASS:`/`FAIL:`), and the same agent wrote both the expectations and the implementation. A misreading of the RKRM therefore ends up in both, and the tests pass anyway. The few FS-UAE screenshots were taken by hand and inconsistently. One of them (taken with overscan) sent Phases 158b/c in the wrong direction.
2. **The clock is non-deterministic.** VBlank comes from `SIGALRM` (`lxa.c:226`), and timer.device and DateStamp read `gettimeofday`. That is the root cause of flaky tests, of the very generous cycle budgets (AGENTS §6.6), and of goldens that cannot be pixel-exact.
3. **Depth-first and symptom-driven.** A single DPaint dialog produced eight phases (153–158). The rendering defects behind it, such as gadget imagery, bevels and ghosting, should have been found all at once by a systematic gallery compared against the real OS.
4. **Facades break the "no stubs" mandate, and nothing tracks them.**
   - commodities.library, rexxsyslib.library and amigaguide.library are entirely stubbed.
   - There are no datatype classes, and the BOOPSI class set is incomplete (frameiclass, itexticlass, frbuttonclass, groupgclass, fillrectclass, pointerclass are missing).
   - These are absent: mathieeesingtrans, lowlevel, nonvolatile and bullet libraries; battclock, misc, potgo and disk resources; and trackdisk I/O.
   - `AttnFlags` hides the FPU, and the chip revision is reported inconsistently (`exec.c:5765` says ECS, `lxa_graphics.c:9314` says AA).
5. **The "100% coverage" mandate cannot be checked.** No gcov, lcov or ROM coverage tooling exists.
6. **The app corpus is thin.** There are 19 apps and only 2 manifests. Meanwhile the reference machine already has about 40 apps installed, MUI among them, plus 1002 unpacked Fred Fish disks at `~/media/sys/amiga/pd/unpacked/fish`.

---

## The Method: Reference-Driven Development (RDD)

```
            ┌──────────── scenario.yaml (one script, two backends) ────────────┐
            ▼                                                                  ▼
   lxa backend (liblxa / pylxa)                         reference backend (FS-UAE + AmigaOS 3.1
   deterministic virtual clock                          + lxaprobe guest agent over serial/TCP)
            │                                                                  │
            └──────────────► snapshot bundle (same schema) ◄───────────────────┘
                 screen.png (pen-indexed) · palette.json · tree.json
                 text.jsonl (Text() hook) · stdout.txt · trace.jsonl
                                    │
                                    ▼
         comparator: 1) tree diff → 2) pen-index pixel diff → 3) Claude vision review
                                    │
                 ┌──────────────────┴───────────────────┐
                 ▼                                      ▼
      finding → root-cause cluster →          reference bundle → golden
      phase TODO / fix                        + generated GTest regression
```

**Principles** (they become AGENTS.md rules in Phase 200):

1. **Real AmigaOS 3.1 is the oracle.** The RKRM and NDK explain *why* something behaves as it does; the reference machine settles *what* it does. Expected values come from the reference backend.
2. **Compare structure first, then pixels, then use vision.** Vision (attaching captures to Claude) is for triage and for explaining a diff. Every vision finding must be turned into a deterministic tree or pixel assertion before the phase closes.
3. **Breadth before depth.** Sweep many apps shallowly, cluster the divergences by root cause, then fix them in order of how often they occur, not in order of which app was looked at most recently.
4. **Goldens are never edited to match lxa.** A golden comes only from the reference backend. If you believe a golden is wrong, re-capture it on the reference. Captures of programs that are not freely licensed are kept outside of the repository (since 2026-12-27); their goldens' scenarios and ratchets are here, and they are skipped where the captures are missing (`doc/rdd-snapshot.md`).
5. **Clean-room.** Observe AmigaOS only as a black box: run it, probe it, trace it. Never consult leaked AmigaOS source or Kickstart disassembly for implementation (`~/media/sys/amiga/os/` contains such material; it is off limits). Disassembling *applications* to understand what they call remains allowed (AGENTS §6.20).

### Canonical Reference Configuration

lxa and the reference must present the same machine. Otherwise every diff is just noise (see the 158b/c overscan lesson). The reference is a **high-end machine (decided 2026-10-02)**: an A4000/040 with RTG. There are two display profiles, and every scenario declares which one it uses.

| Property | Reference (FS-UAE) | lxa (Phase 240 done) |
|---|---|---|
| Model / CPU | A4000, 68040 + FPU, Kickstart 3.1 r40.70 (A4000) | 68040 with FPU; AttnFlags `AFF_68040\|AFF_FPU40\|AFF_68881\|AFF_68882`, lxa's own `68040.library`; no MMU (Phase 275) |
| Chipset / memory | AGA, 2 MB chip, 8 MB fast at $07800000, 16 MB Zorro III fast | the same chipset and memory map |
| RTG | `uaegfx` (card driver built into FS-UAE) + Picasso96, 4 MB VRAM | own `Picasso96API.library` (Phases 241–242) |
| OS | **Fresh** Workbench 3.1 (40.42) built from the ADFs in `~/media/sys/amiga/os/3.1/` + `68040.library` + Picasso96 | lxa ROM + `share/lxa/System` |
| Profile `aga` | Workbench on PAL Hires 640×256, 4 colours, OSCAN_TEXT, topaz 8, WB 3.1 default palette and prefs | identical defaults |
| Profile `rtg` | Workbench on a uaegfx mode (e.g. 800×600×8; final mode fixed in Phase 210) | identical defaults once M4 lands |
| Drives | `SYS:` refsys · `APPS:` `../lxa-apps` (read-only) · `LXAREF:` exchange dir | `APPS:` same layout |
| Control | `serial_port = tcp://127.0.0.1:<port>`, Xvfb, warp mode | — |
| Time | real time (warp only skips idle) | deterministic virtual clock, 25 MHz virtual CPU (Phase 201) |

The daily-driver system at `~/media/emu/amiga/FS-UAE/hdd/system` is **not** the reference. Its patches (MuForce, KingCON, SetPatch variants, MUI prefs) would contaminate the results. It stays useful for manual exploration.

**Picasso96 source for the reference**: `Picasso96 Install v1.33 (1997)(T.Abt A.Kneer).adf` from the user's own disk images (not part of this repository). It provides `rtg.library`, `Picasso96API.library`, the `Picasso96` monitor driver and `picture.datatype`. Phase 210 verifies that this version works with FS-UAE's uaegfx; if it does not, the user supplies a newer Picasso96 (2.x).

### AROS code is a reference only (decided 2026-10-10, replaces the 2026-10-02 porting decision)

AROS code must **not** be copied or ported into lxa: its licence (AROS Public License 1.1, MPL-based file-level copyleft) does not fit lxa's MIT licence. AROS may be read to understand a component, but every lxa implementation is lxa's own code, written from the RKRM/NDK and verified against the reference with probes. The earlier ports (BCPL support from Phase 239, the colorwheel/gradientslider/tapedeck classes from Phase 238) are replaced by Phase 245.
- **LGPL code is allowed** (decided 2026-10-10; e.g. the vendored BGUI in `src/bgui`, Regina for ARexx). It keeps its licence headers in its own directory, and `doc/third-party-code.md` plus the README's License section must name every such part as not MIT licensed.
- **Source**: the local snapshot `others/AROS-20231016-source` (`rom/`, `arch/`, `compiler/`) is the reading copy.

---

## Milestone Overview

| Milestone | Theme | Priority class | Phases |
|---|---|---|---|
| **M0** | Foundations: determinism, measurability, docs | Quality | 200–204 |
| **M1** | The Reference Oracle: FS-UAE twin harness | Quality (infrastructure) | 210–216 |
| **M2** | Ground-truth the existing suite + conformance gallery | Quality → Compatibility | 220–224 |
| **M3** | Breadth: app corpus, compat DB, sweeps, trace diff | Compatibility | 230–239, 244 |
| **M4** | RTG / Picasso96 (complete) | Compatibility (reclassified, see M4) | 240–243, 246 |
| **M5W** | App workflows: usable for an evening, not only startable | Compatibility | 279, 280–281 (complete), 282 |
| **M5** | Close the facades: system-library completeness (own implementations; AROS as a reference only) | Compatibility | 250–259, 283–288 |
| **M6** | WINE-like desktop integration | New features | 260–265 |
| **M7** | Dev platform, toolkits, performance | New features / Performance | 270, 271, 273–276, 289, 298, 299 |

M0 and M1 are on the critical path: nothing in M2 and later is efficient without them. From M3 on, the milestones form a feedback loop. M3 sweeps show which gaps actually matter, M4 and M5 fix them, and the fixes are verified by re-running the M3 sweeps. M4 and M5 may run in parallel in separate worktrees.

---

## Next Phase

> **M5W — App Workflows**, in this order:
> 1. **279** (Sonix), **282** (sweep).
> 2. The phases the sweep finds (290 on).
> 3. **276** with the cheap speed wins of **274** (start with `cpu_instr_callback`).
> 4. **258**, **253**, **254**; the sweep may move these three forward.
> 5. The rest of M5: 255, 256, 259, 257, 283–287, then 288.
>
> Later: FreeAction (**289**), AQB, JIT (**275**), beyond 3.1 (**298**), native applications (**299**), bootable system.
>
> M0–M4 and Phases 280 (workflow harness, v0.14.1) and 281 (KickPascal pilot, v0.15.0) are complete; in M5, Phases 250 (v0.13.0), 251 (v0.13.1) and 252 (v0.14.0) are closed.

---

## M0 — Foundations

Complete (Phases 200–204, v0.11.3); see the summary table.

---

## M1 — The Reference Oracle

Complete (Phases 210–216, v0.11.9); see the summary table.

---

## M2 — Ground-Truth the Existing Suite

Complete (Phases 220–225, v0.11.28); see the summary table.

---

## M3 — Breadth: Corpus, Compat DB, Sweeps

Complete (Phases 230–239, 244, v0.11.88); see the summary table.  The Fred Fish residue (`doc/sweeps/2026-10-11-fish-residue3.md`) is owned by Phases 251, 256, 264, 283–285 and 288.

---

## M4 — RTG / Picasso96 (was legacy 164–166)

**Reclassified from "new feature" to "compatibility"**: PPaint and FinalWriter fail without it, and so does DPaint's "Choose Display Mode" list. The reference profile `rtg` provides the ground truth.

**API reference: PrismRTG** (https://github.com/lainejones/PrismRTG, GPL-3.0-only). It is an independent, from-scratch RTG stack for AmigaOS 3.x with its own `Picasso96API.library` (v2: bitmaps, mode lists, screens, pixel arrays, board data) and `cybergraphics.library` (v41). Its README states that it reproduces P96 function and tag numbers for compatibility, while the implementations are its own. Rules for using it (same as AROS, AGENTS.md §1a rule 5):
- **Read it as documentation only**: LVO layout, tag IDs, structure layouts (`RenderInfo`, RGBFTYPE), and which functions and tags real apps use (MultiView, AWeb). **Never copy or port its code**, because GPL-3.0 does not fit lxa's MIT licence. Every implementation is lxa's own.
- **It is not an oracle.** Where PrismRTG and Picasso96 2.0 on the `rtg` reference profile disagree, the reference wins (rule 1). PrismRTG's documented gaps, such as no picture-in-picture, are not hints about P96 behaviour.
- Its `src/p96sdk` card-driver headers (Individual Computers et al., CC-BY) describe the `.card` and board interface. lxa does not need that interface, because lxa's display backend is the host.

**M4 is complete** (Phases 240–243, 246, v0.12.54): 240 (the A4000/040 with AGA as the reference has it), 241 (RTG display), 242 (Picasso96API.library and cybergraphics.library), 243 (RTG apps and the `rtg` Workbench) and 246 (the P96/CGX residue and the two screen mode requesters); see the summary table.  The remaining RTG divergences recorded in goldens are owned by Phase 287 (those also seen on `aga`: 286).  RTG is enabled per run (`lxa --rtg`, `LXA_RTG=1`, `lxa_config_t.rtg`); probes marked `rdd: profile rtg` (`tests/probes/rtg/`) run on the `rtg` reference profile.


---

## M5W — App Workflows

From "opens correctly" to "usable for an evening" (`doc/specs/2026-12-24-app-workflows-design.md`, plan `doc/plans/2026-12-24-app-workflows.md`). Twelve apps, each with a scenario that edits, saves and reloads (and compiles and runs, for the languages) on lxa and the reference. Sonix (279) is done on its own, before the sweep.

### Phase 279 — Sonix: compose, play, save
**Class**: Compatibility. Objective: in Aegis Sonix 2 the user loads an instrument and a score, plays the song, saves it and loads it again, as on 3.1.
- [x] Project/Load froze: the list in Sonix's requester stayed empty and Sonix waited for ever. Its clock is timer A of CIA-A: it adds an interrupt handler through ciaa.resource, writes the timer registers, and the handler signals the task, which reads one directory entry per signal. lxa had no running CIA timers, so the first signal never came. Now both CIAs' timers run and interrupt (levels 2 and 6, probe `exec/ciatimer`), and the file system's port answers the packets a program needs to read directories and files (probe `dos/fspacket`): Sonix sends ACTION_EXAMINE_NEXT itself.
- [x] Compare the sound data with 3.1. Sonix allocates all four channels through audio.device, then writes Paula's registers itself from its timer interrupt. The first 20 s of each of its three songs are equal to 3.1 in every tick (sample, length, period, volume, DMA starts and stops), the ticks' times within 1.4 ms; so are the notes of a synthetic and a sampled instrument while the key is held.
- [x] Sound: lxa mixes Paula's four channels (`src/lxa/lxa_paula.c`), fed by the registers and by audio.device, and plays them or writes a WAV file (`--audio-file`, `sound_gtest`). Compared with FS-UAE's recordings of the three songs: loudness within 0.1 dB in the median, frequency response within 0.3 dB up to 10 kHz, note starts within 5 ms in two songs; in the third two voices share each side and the starts could not be told apart, but there two recordings of 3.1 differ more from each other than lxa does from one (probes `exec/audiocut`, `exec/audioloop`, `exec/ledfilter`).
- [x] A small KickPascal program that plays a scale on each of the four channels (`tests/scenarios/workflows/data/scale.p`, golden `kickpascal-scale`). audio.device ended every write at the next VBlank, so a scale took half a second instead of four: fixed (probe `exec/audiotime`).
- [x] A workflow golden: load an instrument and a score, change the tempo, save, restart, load; the saved files are equal (`sonix-workflow`).
- [x] The user listened to Sonix (2026-12-26): works without a fault, the sound is perfect. Automated runs stay silent.
- [ ] Gate: the Sonix workflow golden passes with equal files, and the user has heard the song and the scales.

### Phase 282 — Workflow sweep
**Class**: Compatibility. Objective: every app of the set has a workflow scenario, and their shared failures order the remaining work.
- [x] Install PageStream and Professional Page and write their manifests: PageStream 2.1 (instead of 3) and Professional Page 4.0a, with startup goldens. PageStream 2 equals 3.1.
- [ ] Professional Page 4 startup (golden `ProfessionalPage4/app-professionalpage4`): asl's screen mode requester gives the "Colors:" number 64 instead of 48 pixels, so the slider starts 16 pixels too far right; the program's two windows on its own screen carry WFLG_VISITOR, on 3.1 they do not; the inner bevel of the tool box's preview frame (134 pixels) stands one pixel too far right.
- [x] Workflow scenarios for the other eleven apps, built on the reference first, with a cross-check of each saved format.
  - [x] Programming languages: `cluster2`, `aztecc`, `oberon`, `gfabasic`, `amigabasic` and the cross-checks `*-refsource` in `tests/scenarios/workflows/`. All complete and repeat on 3.1; `oberon` is promoted, with `aqb` and `amiblitz3` added (open with the mouse, save under a typed name).
  - [x] Word processing, painting and DTP: `finalwriter`, `prowrite`, `beckertext2`, `dpaint5`, `pagestream2`, `professionalpage4` and their `*-refsource`. All complete and repeat on 3.1; `dpaint5` and `dpaint5-refsource` are promoted.
- [ ] What stops the language workflows on lxa (Cluster 2 equals 3.1 throughout):
  - [ ] `Signal()` and `RemTask()` ignore tasks whose `ln_Type` is not NT_TASK or NT_PROCESS; AmigaBASIC adds its tasks with type 0 and then hears neither keys nor menus.
  - [ ] AmigaBASIC, once its tasks get their signals (tried in an uncommitted copy): text typed into the string gadget of its Save requester does not arrive, so it saves nothing, and the menu bar stays on the screen after a choice.
  - [ ] File handles have no buffer (`fh_Buf` is 0); Aztec C's make copies a command line into the buffer of its input handle, as BCPL programs do, and overwrites the exception vectors.
  - [x] (Phase 258) Oberon's Save as: asl's file requester takes the name; saving, compiling, linking, running and loading with the mouse work (golden `Oberon/workflow-oberon`).
  - [x] Oberon: the knob of OEd's scroll bar follows a loaded text (it kept its old size, because `ModifyProp()` drew nothing).
  - [ ] GFA-BASIC quits with a bus error after it ran a program: it calls `CloseDevice(NULL)`, on 3.1 with its output window's console request. Find out where the pointer gets lost.
  - [ ] Pixels: a window with a depth gadget and no title has its contents one line too high and no inner bottom line (GFA-BASIC). (A program's own border arrows no longer stay blue in an inactive window: golden `Oberon/workflow-oberon`, snapshot `running`.)
- [ ] What the writing and graphics workflows show on lxa. PageStream 2 and Professional Page 4 save the same files as 3.1 (apart from the pointers and times that the scenarios leave out):
  - [x] (Phase 258) Deluxe Paint V saves and loads: the saved file has 3.1's bytes, the loaded picture has no wrong pixel (goldens `DPaintV/workflow-dpaint5*`). It crashed while saving, because lxa's iffparse called its stream hook without the caller's A4.
  - [ ] Deluxe Paint V changes the pens in the structure of `GetScreenDrawInfo()`. On 3.1 that is the screen's own, the same for every caller, so the requesters on its screen have those colours; lxa returns copies.
  - [ ] Files of the installed applications have dates in `.uaem` files; lxa shows the host file's date in listings.
  - [x] (Phase 256) `SA_Colors` and `SA_Colors32` set the screen's colours, and `FindColor()`/`ObtainBestPen()` choose the pen that 3.1 chooses (probes `intuition/screencolors`, `intuition/screenpalette`, `graphics/nearpen`): Final Writer's screen has its own colours, and its text is no longer black on black.
  - [ ] Intuition's own drawing (title, frame, border gadgets) is cut by the clip region a program installed in the window's layer; on 3.1 it is not (tried with a small program on both). ProWrite keeps such a region: its title stays "Untitled #1", its scroll bars never change (750 pixels) and some pixels of the frame are missing. The rest of a closed requester that stays in its tool bar may have the same cause, and so may part of what Phase 287 has about ProWrite's title bar, frame and scroll gadgets.
  - [ ] `AssignPath()` and `AssignLate()` succeed on 3.1 also for a path that does not exist (tried with `RAM:dots/..`; the assign then leads to error 205); lxa refuses them, and resolves the path at once.
  - [ ] Soft links, tried on a formatted `RAD:` of 3.1: the text of a link is kept as given and counts from the current directory of whoever uses it, not of whoever made it; lxa completes it when the link is made, and `ReadLink()` gives the complete name. `Open()` with `MODE_NEWFILE` or `MODE_READWRITE` through a link gives error 203 on 3.1, lxa opens the file it leads to. `MakeLink()` with `LINK_HARD` on a drawer works on 3.1.
  - [ ] ProWrite: 4 pixels differ in the small mark at 80,112, below the start of the selected line.
  - [x] (Phase 256) Screen titles: the screen shows the title that its active window gave it with `SetWindowTitles()` or `WA_ScreenTitle`, and its own while no active window is on it (probe `intuition/scrtitle`; seen in Professional Page and AmiBlitz 3).
  - [ ] (Phase 256) A screen opened with `SA_PubName` and no title has the public name as `Title` and `DefaultTitle` on 3.1; lxa has NULL.
  - [ ] (Phase 256) With that, let the comparator (`tools/rdd/compare.py`) compare the windows' `screen_title` and the screens' `default_title`: today it ignores both, so that only pixels showed the difference. Now it would add 13 tree differences to five goldens (DevPac `devpac-edit`, Professional Page 4, RtgReq `cgxreq`, `p96req`, `p96reqtags`).
  - [ ] ProWrite saves another number for topaz (9 instead of 12, in FONT and PARA) and 0x20 instead of 0x80 in three flag bytes. Find out where it gets them.
  - [ ] Directory listings come in the host's order (`readdir()`), which differs from file system to file system. BeckerText II saves the name of a printer driver, "Generic / Bildschirmtreiber" on 3.1, "NEC Pinwriter" on lxa; probably it takes the first one of its drawer (inferred from the order, not traced).
  - [ ] Professional Page 4: the page area lies on grey (pen 3) on 3.1 and is white on lxa, with the shadows of the closed requesters: lxa clears bitplane 1 there, 3.1 leaves it alone. The handles of the text box in `typed` (232 pixels) differ in the same bitplane.
  - [ ] Professional Page 4, tool box: after the click on the pointer 3.1 highlights the pointer; on lxa the text tool stays highlighted, although the pointer works (snapshots `typed` and `saved`, 328 pixels at 608,16 and 364 at 576,48).
  - [ ] lxa calls the boot drive `SYS:`, 3.1 `DH0:`, and lists the drives in another order; Professional Page's file requester shows a button for each. Final Writer's requesters (button "Laufwerke") show it for every volume: `APPS   (SYS)`, `LXAREF   (SYS)`, `Ram Disk   (SYS)`, `System   (SYS)` on lxa, `System   (DH0)`, `APPS   (DH1)`, `LXAREF   (DH2)`, `Ram Disk   (RAM)` on 3.1. Probably the program looks for the device with the volume's `dol_Task`, which is the same for all of lxa's drives (not traced). The assign `CLIPS:` of 3.1's startup-sequence is missing in the same list.
  - [x] PageStream 2 has 3.1's pixels in every snapshot (goldens `PageStream2/workflow-pagestream2*`). Its window's frame and the tool box were drawn with the draw mode and area pattern the program had left in the window's RastPorts (probes `intuition/drawattrs`, `intuition/gadgetrport`); `ModifyProp()` drew nothing (probe `intuition/modifyprop`); the program's border gadgets lay over the system gadgets instead of below them (probe `intuition/gadgetorder`); topaz 5 is scaled from the ROM's topaz 8 (probe `diskfont/memsource`), with the Workbench's fonts as its manifest now asks for.
  - [x] PageStream 2 "freezes" when text is typed or `FontSpec.Template` is opened: its Compugraphic fonts were not installed. AmigaOS 3.1 stops there too, and earlier: the program does not look whether a font's file opened and calls `Seek(-1, ...)`. With the fonts registered in its Manager both work (golden `PageStream2/workflow-pagestream2-fonts`).
  - [ ] Without the Workbench's fonts lxa has no `FONTS:topaz.font`, so `OpenDiskFont()` gives the nearest ROM size instead of a scaled one. 3.1 does the same without that file (probe `diskfont/memsource`), but always has it.
  - [ ] BeckerText II: after loading a document the ruler's numbers are bold (200 pixels; the style of the bold text is left set), and the menu item Projekt/Ende is not found after saving, so the workflow stopped before its restart; in the ratings of 2026-12-27 it runs to the end (snapshot `saved` then: 27 tree differences, 9638 pixels; seen before Phase 282's PageStream fixes as well, cause not looked for). The 3 pixels at the left edge of the size gadget are gone (probe `intuition/gadgetorder`).
  - [x] Final Writer: the arrow buttons of the tool bar are arrows. Intuition did not draw a gadget's text in the font of its IntuiText (probe `intuition/itextfont`). The other 2016 pixels came from the ignored `SA_Colors`.
  - [ ] (Phase 286) Deluxe Paint V, Screen Format: the empty field below the mode list (GTLV_ShowSelected, 433 pixels) and the widths of the History items. On the painting screen the menus and items have other widths too (334 tree differences, mostly of 1 pixel, some of more than 40).
  - [ ] Final Writer: the document has other bytes than 3.1's in 16 places behind names and in list nodes, memory the program seems never to set.
  - [x] Final Writer: GFLG_IMAGEDISABLE and the widths of the menus are 3.1's. Of its start window, editor, menus and 60 states of its dialogs, compared on the plain and the RTG Workbench, only the list of drives (above) differs (goldens `FinalWriter_D/*`). Not comparable: "Attribut definieren..." and "Neues Attribut..." on the RTG Workbench, where the reference machine itself restarts (four of four runs); lxa shows the window.
- [ ] What the 39 launchers of `.vscode/launch.json` showed (`rdd play`, compared with the startup pictures of 3.1). The rest looks like 3.1 or is listed above and in Phases 253, 284 and 286:
  - [ ] Asm-One, Asm-Pro (screen mode requester of `reqtools.library`) and FontView ("Unregistered" requester, file gadgets): buttons, some labels, the frame of the list and the text of the message are not drawn. The gadgets are there, as on 3.1, and a click where "Ok" belongs goes on. The library makes an image class of its own (`NewObjectA()` with a class pointer); probably lxa does not draw such images as gadgets do on 3.1 (not traced to the end), 57 drawing and object calls against 78 on 3.1 (`rdd tracediff`).
  - [x] SnoopDos: its window is 640x256 at 0,0 as on 3.1, and the lower row of buttons is there. Without a NewWindow `OpenWindowTagList()` adjusts a window that does not fit its place, first by moving it (probe `intuition/winfit`).
  - [x] Final Writer: the start window shows its choice (golden `FinalWriter_D/finalwriter-start`). Its buttons are images of the program's own class, which draw the mark by the state they are given; lxa drew every gadget image with `DrawImage()` instead of `DrawImageState()` (probe `intuition/imagestate`).
  - [x] AmiBlitz3: the editor's background and its keywords have 3.1's colours, which `FindColor()` finds (probe `graphics/nearpen`). Golden `AmiBlitz3/workflow-amiblitz3` has no difference left; its blinking cursor, which also differs between two runs of 3.1, is hidden.
  - [ ] Blitz Basic 1 is black on 3.1 too: every colour of its screen is 0, and it looks for `L:blitzbasic.opts`, which the installed copy lacks. Its rating is `untested` for that reason: find out with the file, or a way to set the colours, whether it works.
- [x] "Right Ctrl and the right Super key also press the left one" was `xdotool`, not SDL or lxa: given the *name* of a modifier key (`xdotool key Control_R`) it presses the first key of that modifier, the left one, before it; a plain Xlib program sees the same. By keycode (`xdotool keydown 105`) the right key comes alone, on X11, Wayland and Xwayland. AmiBlitz 3 crashes on Control-A, on 3.1 too, which is why Save As by such a shortcut ended it.
- [ ] What the ratings and pictures for the app gallery showed (2026-12-27; `tests/scenarios/apps`, `tests/scenarios/gallery`):
  - [x] Vim 5.3 started without `-f` takes keys. It starts itself anew with `NewCLI ... FROM <file>`: there lxa gave it the command file as `Input()` instead of the console window, `WaitForChar()` never saw a key in a CON: window, and a `Read()` that had to wait was never woken once the process that opened the window had ended (probes `dos/clifrom`, `dos/conowner`; golden `vim-5.3/app-vim-typing`).
  - [ ] AIDE (ACE BASIC), main window: on 3.1 the labels of most buttons are black, also of the disabled ones, on lxa they are white, and the second and third button of two groups of radio buttons stand too close together (`tests/scenarios/apps/ace.yaml`).
  - [ ] SnoopDos, Functions window: on lxa the headings "System Functions" and "AmigaDOS Functions" are cut off, and the first letter of the function names is underlined, on 3.1 not.
  - [ ] GadToolsBox 3, tool bar after the choice of the screen mode: the buttons have no pictures.
  - [ ] CON: window in cooked mode: a key that no longer fits into the full input buffer (511 characters) is dropped, but lxa still echoes it. Find out what 3.1 shows, and whether it echoes keys typed ahead at once; lxa does so only when the program reads or waits.
  - [ ] A window resized with `press`, `move`, `release` ends at the last `move` on lxa, at the `release` on 3.1 (seen with Vim). Find out whether lxa or the test harness is at fault.
- [ ] `C:Stack` started by `lxa` itself (`lxa C:Stack`) shows a used stack larger than the stack and a free one of 4 GB, and 65536 bytes where the program is told 32768.
- [ ] A command file (`Execute`) runs its commands with the default stack, also after `lxa --stack`. Find out what 3.1 does after `Stack 200000`, then follow it.
- [ ] Triage and cluster the failures; create phases from 290 on, ordered by the number of workflows blocked (or move 253, 254, 258 or 270 up where they own the cause).
- [ ] Gate: every app has a workflow golden (disabled ones name their phase) and `apps/compat.yaml` shows workflow coverage for all twelve.

---

## M5 — Close the Facades (System-Library Completeness)

The order below is provisional. After Phase 231/232 it is re-sorted by how often corpus programs hit each item. AROS may be read as a reference for every item, but the code is lxa's own (see "AROS code is a reference only"). Every phase is verified with conformance probes against the reference (the Phase 222 pattern).

### Phase 253 — datatypes: real class dispatch + WB 3.1 classes
- [ ] C:AddDataTypes (needs the descriptor list; deferred from Phase 221).
- [ ] Replace the private-struct guessing (`lxa_datatypes.c:385`) with real class dispatch and DataTypes descriptors (`DEVS:DataTypes`).
- [ ] Implement picture, ilbm, text, ascii, sound and 8svx classes, and the `AddDTObject`/`RefreshDTObjectA`/`RemoveDTObject`/`DoAsyncLayout`/`PrintDTObjectA` stubs.
- [ ] (from Phase 252) MaxonCPP's about window "Über MaxonDev4.0" opens since groupgclass exists, but at 298x163 instead of 3.1's 462x204 and it closes before the snapshot: its size comes from the picture datatype object it adds (`AddDTObject`). Promote `tests/scenarios/apps/maxoncpp-about.yaml` as a golden once it matches.
- [ ] Gate: MultiView-equivalent scenarios (ILBM, text) match the reference.

### Phase 254 — amigaguide.library + amigaguide.datatype
- [ ] Open, display and navigate guides; synchronous and asynchronous APIs. AROS as a reference only, own code.
- [ ] Gate: an app's Help menu opens its guide, matching the reference.

### Phase 255 — Missing libraries and resources
**Class**: Compatibility. The DOS, machine-identity and outline-font parts moved to Phases 283–285.
- [ ] Libraries: lowlevel, nonvolatile, rexxsupport (the ARexx support library of WB 3.1: ALLOCMEM, OPENPORT, GETPKT, SHOWDIR, ...; loaded by ADDLIB from ARexx programs, Phase 250 left it out).
- [ ] Resources: battclock, battmem, FileSystem (misc.resource since 237b, disk.resource since 237c, potgo.resource since 237d). SysInfo needs these (Phase 234).
- [ ] Gate: every library and resource listed opens, and its probes match the reference.

### Phase 256 — intuition / graphics / gadtools / layers stub inventory
**Class**: Compatibility. Golden residue moved to Phases 286 and 287, Fish cases to 288.
- [ ] (from Phase 237d) Real copper lists: ActiView and the cprlists MakeVPort()/MrgCop() build (Fish CopDis, GurusGuide copper list them; RadBoogie patches the BPL2PTL/COLOR01 moves of its LOFCprList). GfxBase->copinit exists since Phase 251 (3.1's 192-byte table, probe `graphics/copinit`) but nothing executes it.
- [ ] `DisplayBeep` (screen flash plus optional host bell), `MoveScreen`/`ScreenPosition` (since Phase 281 the pointer follows a moved screen, but the picture does not: `lxa --screen` always shows the front screen from its top, 3.1 shows the screen behind above it), `ModifyProp` refresh, `RethinkDisplay`, `GT_FilterIMsg`/`GT_PostFilterIMsg`, `LoadView`, `RPTAG_DrawBounds`, layers SuperBitMap sync.
- [ ] (from Phase 281) `ScrollRaster()` in super bitmap layers: a distance equal to or larger than the area leaves the contents untouched on 3.1, lxa fills it with the background pen; a clip region that cuts the scrolled area and areas with a negative origin differ too. The same for `ClipBlit()` and `ScrollRaster()` between `BeginUpdate()` and `EndUpdate()`: 3.1 copies from the super bitmap itself. After `ScrollLayer()` 3.1 draws into a super bitmap layer in scrolled coordinates, lxa ignores the scroll there.
- [ ] (from Phase 281) `GT_GetIMsg()` on 3.1 keeps back what the program did not ask for: GADGETDOWN of a palette, GADGETDOWN and GADGETUP of a slider or scroller created without GA_Immediate/GA_RelVerify (a raw `GetMsg()` shows them); lxa passes them on. Do it with `GT_FilterIMsg` and extend the probe `intuition/relverify`.
- [ ] (from Phase 281) Gadgets of a plain `Request()` do not react to clicks: `_find_gadget_at_pos()` searches the window's and screen's lists only. 3.1 highlights the gadget, sends GADGETUP and, with GACT_ENDGADGET, REQCLEAR and ends the requester; lxa sends the window MOUSEBUTTONS (which 3.1 does not) and the requester stays. Held gadgets need to know their requester (drawing, hit test, `ActivateGadget()`). This is why nothing can be selected in GFA-BASIC's Load requester: its list, buttons and drives are such gadgets (`Request()`, then `RefreshGList()` with the requester on both systems; a click selects on 3.1 and does nothing on lxa). A click into a requester's string gadget places the cursor on 3.1, measured in the screen font as in a window (tried on the reference by adding clicks to the requester of probe `intuition/strclick`, which activates the gadget only). Probe: `Request()` with a GACT_RELVERIFY and a GACT_ENDGADGET boolean and a string gadget, press and release over them.
- [ ] (from Phase 281) `OffGadget()` on a gadget the user holds leaves other pixels than on 3.1.
- [ ] (from Phase 281) GadTools gadgets made GACT_IMMEDIATE | GACT_TOGGLESELECT neither toggle nor follow the pointer (`_is_tracked_boolean()` leaves GACT_IMMEDIATE ones out).
- [ ] (from Phase 281) Gadgets that reach over the lines of a window border (outer edge, inner edge around the contents): the line stays visible on 3.1, lxa draws the gadget over it (16 pixels at the left border in windows with a border gadget; the bottom line after `SizeWindow()`). The inner edges at the right and the bottom are done (probe `intuition/sizecorner`). Probe which lines are drawn after the gadgets.
- [ ] (from Phase 281) Overlapping selected gadgets: 3.1 draws the imagery of all, then complements each, so both complements show; lxa finishes one gadget after the other. Seen with a plain gadget inside a GFLG_RELWIDTH | GFLG_RELHEIGHT one, first or last in the list.
- [ ] (from Phase 281) Requesters that do not fit into their window: 3.1 clips the requester's layer to the window's interior, removes it (`ReqLayer` NULL) when sizing leaves nothing of it and brings it back when the window grows; lxa lets it hang out of the window and moves a too large one at `Request()`. Over the border of a GimmeZeroZero window that damages the border at `EndRequest()`, and a selected toggle flips. Probe with `SizeWindow()` below the requester's size and back.
- [ ] (from Phase 281) A selected toggle flips in a simple refresh GimmeZeroZero window after `MoveWindow()` while it is half covered; 3.1 leaves it.
- [ ] (from Phase 281) Outside of an update a clip region (`InstallClipRegion()`) does not clip the covered part of a smart refresh layer: what is drawn outside the region shows once the layer is uncovered. On 3.1 it does not. Extend the probe `layers/updatecovered`.
- [ ] (from Phase 281) A clip region changed inside an update (`InstallClipRegion()` between `BeginUpdate()` and `EndUpdate()`) leaves other contents under the cover than on 3.1. Extend the probe `layers/updatecovered`.
- [ ] (from Phase 281) `WA_DetailPen, -1` and `WA_BlockPen, -1` given explicitly: 3.1 draws old-look scrollers in pen 3 (seen on a two-plane screen), lxa does not. Extend the probe `intuition/propborder`.
- [ ] (from Phase 281) `WA_Zoom` with left and top both ~0 (V39: zoom the size only): on 3.1 the window stays where it is and moves only as far as it must to fit the screen (300x80 at 100,60 zoomed to 200x50 stays there; at 300,150 zoomed to 400x120 it goes to 240,136 of 640x256); lxa puts it at 0,0.
- [ ] (from Phase 281) A proportional gadget without AUTOKNOB whose GadgetRender is a Border (no GFLG_GADGIMAGE): lxa treats the Border as an Image and writes its LeftEdge/TopEdge (seen in the source). Probe what 3.1 draws and writes, then follow it.
- [ ] (from Phase 281) Relative mouse events (IECLASS_RAWMOUSE with IEQUALIFIER_RELATIVEMOUSE) a program writes move the pointer half as many lines as they say on a hires screen that is not interlaced; lxa takes them as pixels. Probe the other modes.
- [ ] (from Phase 281) The zoom gadget of an inactive window on a screen without SA_Pens has a line of 9 pixels too many (its last but one column is pen 1, on 3.1 pen 0; lores and hires). Capture the old-look gadgets of inactive windows and regenerate `lxa_sysi_data.h`.
- [ ] (from Phase 281) A gadget that starts in the bottom border and ends below the window does not get GACT_BORDERSNIFF on 3.1, on lxa it does (`_sniff_border_gadget()`).
- [ ] (from Phase 281) Disabled string gadgets differ from 3.1 by 4 to 5 pixels, an enabled one with a border by 1.
- [ ] (from Phase 281) Disabled BOOPSI gadgets still get the old half-density ghosting (`_render_gadget_disabled_overlay()`); 3.1's is lighter, as plain gadgets have it now (probe `intuition/gadhigh`).
- [ ] (from Phase 281) Menu multi-select: lxa reports one item per menu action (`NextSelect` is always MENUNULL, seen in the source); on 3.1 the items selected while the menu button is held are chained.
- [ ] (from Phase 281) Screens: on 3.1 the user can drag a screen by its title bar, lxa cannot. While a window is dragged or sized, a program's screen calls (ScreenToFront()/Back(), WBenchToFront(), ScreenDepth()) block until the release on 3.1; lxa does not block.
- [ ] (from Phase 281) 3.1 deactivates the active window on a click on a screen's empty body; lxa does not. (Done with Directory Opus 5: WFLG_MENUSTATE also for a window without menus, and closing the active window activates the one it was opened from, probes `intuition/menuverify`, `parentwin`, `closechain`.)
- [ ] (from Phase 281) KickPascal's demos: GadgetDemo lacks an ellipse (111 px), Textspielereien differs in its bold, italic and underlined line (156 px), Console and ConsoleDemo get a first character 0 on 3.1 without any typing, ArpFrq ends without 3.1's "Program terminated" message.
- [ ] (from Phase 279) A window that starts on the last line of the screen's title bar (Sonix: bar of 11 lines, window at 10): 3.1 shows the window there, lxa draws the bar over it. The screen's depth gadget is one line taller on 3.1 (font of 9 lines). 654 pixels in golden `Sonix2/sonix-workflow`.
- [ ] Whatever else is in the stub inventory (Phase 203) for these libraries.
- [ ] Final Writer's and PageStream 2's menus (282 pixels on PAL screens, about 280 of the 644 on the board): the items they disable when they are asked (`IDCMP_MENUVERIFY`) were not ghosted, because lxa did not wait for the answer. It waits now (probes `intuition/menuverify`, `verifylost`): compare both again.
- [ ] (from Task S12a) While menus are shown, the screen's layers are held as on 3.1 (probe `intuition/menuhold`). Two things differ: `MoveWindow()`, `WindowToFront()` and their relatives return at once on 3.1, because input.device's task does the work later, and wait for the end of the menus on lxa; `OpenWindow()` and `CloseWindow()` on *another* screen wait on 3.1 and do not on lxa. A third is on purpose: with the menu button held for a window without a menu strip 3.1 holds the layers, too, and `SetMenuStrip()` waits; lxa has nothing to put back there and lets the programs draw. The same holds when the active window, whose menus they are, is on another screen than the pointer: 3.1 holds that screen's layers, lxa none (probe `intuition/menukeys`). And 3.1's input.device hangs for good when a program that refreshes one window draws in another before `EndRefresh()`; lxa does not (`tests/intuition/menurefresh`). The first matters also without menus: a program that moves its window while another task holds the layer goes on at once on 3.1.
- [ ] (from Task S12a) While a method of the active gadget runs (GM_GOACTIVE, GM_HANDLEINPUT, GM_GOINACTIVE), `OpenWindow()`, `ActivateWindow()`, `ActivateGadget()`, `ModifyIDCMP()`, `LockIBase()` and closing any *other* window wait on 3.1 until it returns; on lxa only closing its own window and `RemoveGList()`/`EndRequest()` there do, so methods of one gadget can overlap in two tasks (heads of the probes `intuition/gadbusy`, `gadlocks`). It takes one lock like IntuitionBase's around all of Intuition's state.
- [ ] (from Task S12a) Held layers, the other way round: `ActivateWindow()` waits on lxa for the layer of the window that was active, or for Layer_Info, and returns at once on 3.1; `ActivateGadget()` waits for the layer and `SetWindowTitles()` for Layer_Info on 3.1, not on lxa; `OpenWindow()` calls GM_RENDER with Layer_Info locked on 3.1 (head of the probe `intuition/gadlocks`).
- [ ] (from Task S12a) On purpose: a task that closes a window, or removes its gadgets, while another one works on it lends the other the layers it has locked itself, and `CloseWindow()` between `BeginRefresh()` and `EndRefresh()` gives them back (`_wait_lending()`, test `tests/intuition/closebusy`). Not asked on 3.1, where it would hang by its locks.
- [ ] (from Task S12a) A system requester that Workbench or dos.library opens on another program's window (`BuildSysRequest()` with the screen's first window, `pr_WindowPtr`) uses that window without anything that keeps it open until the requester's own window is there. Seen in the source, no failure seen.
- [ ] The left and right arrows of a GadTools scroller that is not 11 rows high have another shape on 3.1 (seen at 16x12; `gt_draw_chevron()`).
- [ ] Menus on a lores screen: with 3.1 the box of a boxed item, the left edge of the items (one column further left) and the frame's width are other ones than lxa's.
- [ ] System requesters in topaz 9: buttons are 16 rows high on 3.1, 15 on lxa, and the frame 36 against 37. In topaz 8 they are equal in the PAL and board modes tried; NTSC modes were not tried.
- [ ] Final Writer, 32 and 128 colours: of several keys that arrive within one frame, one after the first word is lost on lxa (3.1 keeps it); with one key in each frame none is. Find out where it goes.
- [ ] Gate: the stub inventory for intuition, graphics, gadtools and layers is empty.

### Phase 257 — Locale catalogs & non-English apps
- [ ] Real `OpenCatalog` with `LOCALE:` catalogs and language prefs, verified with German-language apps (MaxonBASIC, FinalWriter_D) on a reference with a German locale.


### Phase 258 — asl.library file and font requesters as on 3.1
**Class**: Compatibility. The screen mode requester (Phase 238) and the file requester equal 3.1; the font requester is still lxa's own simplified window (`LXA_UNIMPLEMENTED` partial in `AslRequest`).
- [x] File requester: 3.1's GadTools layout, Control menu, volume list, pattern gadget, unlimited entries, all ASLFR_* tags and results (`src/rom/lxa_aslfr.c`; sample `AslFile`, 7 gallery and 11 interactive goldens `AslFile/*`, probe `asl/fralloc`).
- [x] (from Phase 281) A golden that drags the scroll bar of the file requester (`interactive-aslfile-many`). With 3.1's own library the list stayed empty because that library reads drawers with packets of its own (`ACTION_EXAMINE_NEXT`), which lxa's file system answers since Phase 279 (`test_override.py` keeps it so).
- [ ] File requester, what still differs: the string cursor in a proportional font (39 pixels, `gallery-aslfile-helvetica13`); the scroller of a GadTools list with the program's own pens (530 pixels, `gallery-aslfile-screen`; the pens come from GadTools, Phase 259; the same with other pens on a screen of two colours, left out of the probe `intuition/monoscreen`).
- [x] A click right after a change of the size: 3.1 takes any button for the clicked one or crashes (its messages name freed gadgets, it seems; 24 runs, two crashes), so there is nothing to follow; on lxa the click counts (`filereq_gtest`, `FramesLater/*`).
- [ ] The screen mode requester still frees its gadgets on a change of the size while messages in its port may name them (`sm_relayout()` in `lxa_asl.c`); the file requester's `fr_relayout()` shows the cure.
- [ ] What 3.1 does when a drawer cannot be read to its end is not known; lxa shows what it has and says that the list is not complete.
- [ ] After a menu shortcut 3.1 leaves MIDRAWN and HIGHITEM set in the menu and shows it so when it opens next (2 tree differences, 859 pixels in `interactive-aslfile-keys`).
- [ ] The texts of asl's requesters are English only: 3.1 takes them from asl's catalogue (Phase 257); `ASLFR_Locale` decides on dates and numbers.
- [ ] 3.1 shows the first entries of a large drawer before it has read all of it; lxa shows the list when it is complete.
- [ ] `DateToStr()` with FORMAT_DEF gives the DOS format although a locale is set, and 3.1's asl shows numbers without separators on lxa (seen with `LXA_OVERRIDE=asl`; probably locale.library patches both on 3.1, not traced).
- [ ] All drives of lxa share one handler port (`dol_Task`), so 3.1's asl names the wrong device in its list of volumes.
- [ ] `ActivateGadget()` while another gadget is active fails on 3.1; lxa changes to the new one.
- [ ] The global edit hook (`SetEditHook()`) is stored and never called, and `SGWork.EditOp` is never EO_BADFORMAT.
- [ ] Hooks and callbacks of a program find its A4 on 3.1 in asl's `ASLFR_HookFunc` and iffparse (probe `iffparse/hooka4`; Deluxe Paint V needs it). Not checked for the other libraries that call hooks (locale, the ROM).
- [ ] Font requester: size list, style/pen/draw-mode gadgets, sample text, Control menu, all ASLFO_* tags and results.
- [ ] Gate: gallery goldens for both requesters (the file requester has them); the stub inventory has no asl entry.

### Phase 259 — Gadget-class and window-chrome pixel parity
**Class**: Compatibility (residue of Phase 252; event sequences already match 3.1).
- [ ] colorwheel.gadget: the hue lxa computes from a pointer position differs from 3.1 by up to 0x11 per 16 bits (golden `GadClassInput/interactive-gadclass_input`, stdout: 0x2243 vs 0x224C, 0x970B vs 0x970A, 0xDA3A vs 0xDA4B); lxa's wheel rendering and knob erase differ by 71/182 pixels (snapshots start/after). Probe the hue of a grid of points on the reference (`WHEEL_Hue` after a click) and fit the mapping. On a Workbench of 640x512 lxa's ring does not follow the shape of the pixels (1144/1177 pixels differ).
- [x] Old-look window size gadget: the inner edge of the window's border goes on over the left column of the image (probe `intuition/sizecorner`; golden `Screen/gallery-screen-old` 0 pixels).
- [ ] ACE, AmiBlitz3, MaxonCPP and SnoopDos (re-swept 2026-12-27: silver, gold, bronze, silver; what is left of ACE and SnoopDos stands in Phase 282): the Phase 244 clusters `gadget.(type|count)` and "Text() strings missing" (`doc/sweeps/owners.yaml`, `apps/compat.yaml`) were caused by the BOOPSI classes Phase 252 completed; fix what remains or re-own it.
- [ ] (from Phase 281) Menus of a program with old-look menus (KickPascal's Project menu open, 852 px in a comparison with 3.1): the Amiga-key image is pen 0 (grey) on 3.1 and white on lxa, looks different in the selected item, and the shortcut's letter is about 1 px off.
- [ ] (from Phase 281) Menu items with a negative TopEdge: 3.1 cuts them off at the drop-down's top, just below the title; lxa's box grows upwards over the title bar.
- [ ] (from Phase 282) frbuttonclass with a frameiclass image that has no size, on an old-look screen: on 3.1 both sides of the frame are pen 1 and the text is centred in the gadget (40x14), on lxa the light side is pen 2 and the text is centred in a 24x12 frame.
- [ ] (from Phase 282) A strgclass gadget lower than its font: 3.1 cuts the text off at the gadget (it starts one line above it at a height of 6), lxa draws all of it. Left out of the probe `intuition/gadgetpens`.
- [ ] (from Phase 282) strgclass with STRINGA_TextVal and no STRINGA_MaxChars: `MaxChars` is 1 on both, but on 3.1 the buffer holds the whole text (tried with 50 characters; the program then hung, perhaps because the text is longer than its buffer), on lxa nothing.
- [ ] Gate: both goldens without pixel or stdout budget.

### Phase 283 — exec/dos slots and handlers
**Class**: Compatibility (split from Phase 255). Objective: the exec and dos vectors, packet handling and console/handler behaviour behave as on 3.1.
- [ ] (from Phase 282) `CON:10/20/-1/-1/x` opens a window of the whole screen (0,0 640x256) on 3.1, on lxa one of 640x50 at 0,20.
- [ ] C:Mount and DOS handler loading (deferred from Phase 221).
- [ ] exec: `RawIOInit`/`RawMayGetChar`/`RawPutChar` (routed to `lxa.log`), `Child*`, `ObtainQuickVector`, plus `Alert` (logged guru plus host dialog) and the `Cache*` functions (flush the CPU core).
- [ ] (from Phase 281) exec: `OpenDevice()` loads a device that is not in memory from `DEVS:` on 3.1; lxa knows its built-in devices only.
- [ ] (from Phase 281) dos: `PROGDIR:` is the process's `pr_HomeDir` on 3.1; lxa's file functions use the directory of the program lxa was started with (`OpenLibrary()` is right, probe `exec/libtask`), and `CreateNewProc()` ignores `NP_HomeDir` and does not copy the parent's. `Lock()` and `OpenLibrary()` ask for a missing volume (probes `dos/volreq`, `exec/libvolreq`), `Open()` and `LoadSeg()` do not: probe 3.1 first.
- [ ] (from Task S12a) dos: `RemDosEntry()` of an assign does not tell the host: the name can still be opened, and the entry comes back when the list is built anew. `GetDeviceProc("CON:")` gives the console handler's port on 3.1, on lxa it fails with 218 (`CON:` is not in the DosList).
- [ ] (from Phase 279) dos: packets a program sends to the file system's port itself: ACTION_DELETE_OBJECT, RENAME_OBJECT, CREATE_DIR, SET_PROTECT, SET_COMMENT, SET_DATE, SAME_LOCK, FH_FROM_LOCK, EXAMINE_FH, PARENT_FH, COPY_DIR_FH, CHANGE_MODE, SET_FILE_SIZE, EXAMINE_ALL, LOCK_RECORD, CURRENT_VOLUME, INHIBIT, FLUSH and the notify packets still get ERROR_ACTION_NOT_KNOWN. All volumes share one port, so lock 0 (the root of the handler's volume) and ACTION_DISK_INFO always mean SYS:. ACTION_LOCATE_OBJECT without a lock but with another volume's name ("Other:file") finds the file in the handler's own volume on 3.1, which ignores the name; lxa says ERROR_DEVICE_NOT_MOUNTED. ACTION_EXAMINE_NEXT with a file's lock is ERROR_NO_MORE_ENTRIES on lxa, as in 3.1's disk file system; 3.1's RAM handler first gives one entry without a name.
- [ ] dos: `FindSegment`, `AbortPkt`, the remaining `AllocDosObject` types (the DosList and real FileLocks exist since 237c).
- [ ] (from Phase 237) Input() handles with a real `fh_Buf` buffer that Read/FGetC/FGets consume first: Manx `fexecv` copies the command line into `BADDR(fh_Buf)` (Fish Pdc make wrote it over address 0). Probe `dos/inputbuf` first.
- [ ] (from Phase 237e) Open("*") goes to the console task (`pr_ConsoleTask`, a FINDINPUT/FINDOUTPUT packet with the name "*"): with `RUN >file` the console task is the file system, and Open("*") fails (Fish Sushi's SAS/C startup exits with rc 20). Under `LXA_STDIO_FILE` the output handle's fh_Type must then be the file system port. Probe `dos/openstar` first.
- [ ] (from Phase 222) CON:/RAW: options AUTO, WAIT and SCREEN are ignored (`LXA_UNIMPLEMENTED`).
- [x] (from Phase 244) vim-5.3 finds its window (`SetWindowTitles("VIM -")`; golden `vim-5.3/app-vim-typing`).
- [ ] `options failat` without a number is error 45 on AmigaOS 3.1, but lxa accepts it as 0 (found while fixing rexx/rexxmast, commit 04cda3d; probe `rexx/failat`).
- [ ] DOS volumes in DirectoryOpus' lister header: `Info()` returns `id_VolumeNode` since Phase 237c and `dopus-startup`'s header is pixel-identical now, but in `dopus-select` (listed, selected) the left header reads "HOME 3.1G" where 3.1 shows "APPS": on lxa the harness's `APPS:` is an assign into the host's `HOME:` volume, on the reference a volume of its own. Make it a volume on lxa, check why 3.1 shows no free space there, then remove the ignore regions of both goldens.
- [ ] (from Phase 279) exec: a VBlank interrupt that waits for the CPU is not held back when INTENA is switched off meanwhile (`irq_line()` in `src/lxa/lxa_cia.c` gates only the CIAs' interrupts), so it can arrive inside `Disable()`.
- [ ] exec: `Cause` runs the handler immediately in the caller's context, without the softint queue and priorities; `SetExcept` defers a pending exception to the next task switch instead of raising it immediately.
- [ ] (from Phase 281) exec: a task exception handler that signals its own exception is called once on 3.1, twice on lxa.
- [ ] (from Phase 281) exec: `Wait()` inside a task exception handler, while the task itself was in `Wait()`, stops lxa; 3.1 carries on.
- [ ] (from Phase 281) exec: after `Forbid()`, `Disable()`, `Signal()` of a higher-priority task, `Permit()`, `Enable()`, lxa switches tasks at `Enable()`; 3.1 has not switched by then.
- [ ] console: `CDInputHandler` returns events unmodified.
- [ ] console: raw event reports (`CSI n{`) carry the input event's own `ie_X;ie_Y` on 3.1 (0;0 for buttons, the deltas of a relative move), the same in plain and GimmeZeroZero windows; lxa reports the window's mouse position. IND_WRITEEVENT with RAWMOUSE and POINTERPOS events also leaves the pointer elsewhere than on 3.1. Needs a probe with the fix. A window size report (class 12) has qualifier 32768 on 3.1, 0 on lxa (seen in KickPascal, which types the report into the text on both).
- [ ] console: insert/delete character do not move the cells in the unit's text copy, so the repair of a simple refresh window redraws the old text.
- [ ] console: a window without GimmeZeroZero that is sized while a character is being drawn gets its border damaged (a writer and a sizer of equal priority: 1 of 20 rounds on 3.1, 12-15 of 20 on lxa). Text() and RectFill() of the unit need the size and the drawing in one step, e.g. under the layer's lock.
- [ ] console: in a window without GimmeZeroZero whose interior is smaller than one character cell, text is drawn over the border; probe what 3.1 shows there.
- [ ] console: a unit opened as CONU_STANDARD does not repair a simple refresh window on 3.1, only CONU_CHARMAP does (seen while writing probe `console/locks`); lxa repairs both.
- [x] console: with a read pending, lxa echoes a typed key into the window; 3.1's console.device does not (seen in the same probe: `a`). Echo belongs to the CON: handler. Fixed in Phase 281 (probe `console/rawread`).
- [ ] (from Phase 279) printer.device: Sonix's Project/Print says "Can't print score!" at once on lxa, whose printer.device refuses the first request with IOERR_BADLENGTH. 3.1 without printer preferences accepts it, shows "Printing score..." and gives the same message only when nothing at the parallel port has answered for some seconds (`DoIO()` = PDERR_CANCEL). Probe which `mn_Length` 3.1 accepts, and what lxa should do with the output.
- [ ] input: IECLASS_POINTERPOS positions count interlaced lines on 3.1 (y 26 is row 13 of a 256 line screen, seen while writing probe `intuition/menuflags`), lxa takes pixels.
- [ ] graphics: `JAM2|COMPLEMENT` inverts clear bits too on 3.1 (probe `graphics/drawmodes`, planar only); `pen_plot()` in `src/lxa/lxa_rtg.c` still inverts the set bits only. Extend the probe to the `rtg` profile and to colour fonts.
- [ ] intuition: making a simple refresh window smaller sends IDCMP_REFRESHWINDOW on 3.1 (seen while writing probe `intuition/uncover`), lxa sends none; find out which area is damaged.
- [ ] (from Phase 281) intuition: IDCMP_MOUSEMOVE of a pointer move carries Code 0xff on 3.1 (IECODE_NOBUTTON), lxa posts 0. Not probed yet: `ActivateGadget()` while another string gadget is active; whether Tab from one string gadget to the next sends IDCMP_GADGETDOWN (GACT_IMMEDIATE); which window hears of the menu button over the title bar with WFLG_RMBTRAP; a held Return in a strgclass gadget.
- [ ] (from Phase 281) intuition: `RemoveGList()` and `CloseWindow()` do not wait for input.device's task when that is in the middle of a key for the gadget and waits for a layer another task holds: it then goes on with a gadget the program may have freed (seen in the source, not observed). Waiting must not hang when the caller holds that layer itself.
- [ ] (from Phase 281) intuition: a button release written by a program or replaced by an input handler while the pointer is over a screen without windows clears the held state but leaves the gadget active (keys are dropped until the next click); `_intuition_do_mouse_button()`'s fallback covers a drag and the menus, not a held gadget or sizing.
- [ ] (from Phase 281) intuition: `RemoveGList()`/`CloseWindow()` called by a task that holds a layer lock while the user holds a gadget in that window would deadlock (seen in the source); probe what 3.1 does.
- [ ] (from Phase 281) intuition: while a window is dragged or sized, input handlers see host pointer moves already limited to where the window can follow (`_window_drag_pointer()` runs before the event is dispatched; seen in the source); on 3.1 the handlers ahead of Intuition run before it limits anything. Probe with a handler at priority 51 and one below 50.
- [ ] (from Phase 281) gadtools: PALETTE_KIND ignores `GTPA_ColorTable` and `GTPA_NumColors` (V39), so `GT_GetGadgetAttrs()` does not answer GTPA_ColorTable either; probe drawing and the pen a click selects. A GTLV_Top below 0 is kept on 3.1 (the knob goes to the end), lxa takes 0.
- [ ] intuition: while a program is between BeginRefresh() and EndRefresh(), lxa does not repair the border and gadgets for new damage, it only sends IDCMP_REFRESHWINDOW; probe what 3.1 does.
- [ ] exec: `Debug` does nothing (there is no ROM debugger). Once no public exec vector reaches the empty-vector fallback, drop the phase number from its `LXA_UNIMPLEMENTED` text.
- [ ] Gate: probes for every item match the reference; no stub-inventory entry naming Phase 283 is left; the `DirectoryOpus` goldens drop the lister-header ignore region.

### Phase 284 — SysInfo and machine identity
**Class**: Compatibility (split from Phase 255). Objective: the CIA and gate-array hardware a program uses to identify the machine reads as on the A4000 reference.
- [ ] (from Phase 279) ciaa.resource: `AbleICR(0)` shows timer A enabled on 3.1 before anyone added a handler, and still after `RemICRVector()`; lxa switches the bit off there, as 3.1 does for the other timers. Find out why, then add the line for CIA-A to the probe `exec/ciatimer`.
- [ ] (from Phase 240) SysInfo shows "Ramsey rev $F" and "Gary rev $0" on the A4000 reference, "N/A" on lxa: the A4000 gate-array registers are not emulated. Find the registers SysInfo reads with a relay/bus trace of lxa (clean-room: observe, never read Kickstart code), then probe their values on the reference.
- [ ] (from Phase 234) Re-enable `SysInfoTest.DISABLED_{Memory,Boards,Libraries,Speed}Gadget…` (`sysinfo_gtest.cpp`): SysInfo busy-waits for 60 ticks of CIA-A's time-of-day counter ($BFE801-$BFEA01) and its DRIVES scan walks the DOS device list (exists since 237c - re-check); battclock.resource is missing. Golden `SysInfo/sysinfo-gadgets` records the divergence: SysInfo busy-waits for the TOD counter inside `Forbid()`, so since input.device runs as a task (Phase 251) its page clicks are not processed at all (the main window stays inactive).
- [ ] Gate: the four `DISABLED_` SysInfo tests are re-enabled and pass; golden `SysInfo/sysinfo-gadgets` has no tree diffs or pixel budget.

### Phase 285 — bullet.library (outline fonts)
**Class**: Compatibility (split from Phase 255). Objective: the outline fonts of WB 3.1 open and render.
- [ ] bullet.library (outline fonts) as a separately scoped sub-phase. (from Phase 237e) Fish NewPop opens CGTriumvirate.font 15 (an outline font of WB 3.1) with OpenDiskFont() and quits without it.
- [ ] Gate: a probe opening CGTriumvirate.font 15 with OpenDiskFont() matches the reference in metrics and pixels.

### Phase 286 — App and gallery golden residue, `aga` profile
**Class**: Compatibility (split from Phase 256). Objective: the divergences the `aga` app and gallery goldens and sweep clusters record are gone.
- [ ] (from Phase 240) GTLV_ShowSelected: the string gadget below a listview stays empty on lxa; on 3.1 it shows the selected label (DPaintV Screen Format shows "PAL:Standard+ 640x256", golden `dpaintv-startup`). Set the string from GTLV_Selected at creation, GT_SetGadgetAttrs() and clicks, and refresh it.
- [ ] (from Phase 240) A screen's `RastPort.BitMap` is not `&screen->BitMap` on 3.1 (probe `graphics/bmattr` prints neither; lxa uses the screen's BitMap). Probe what the RastPort's bitmap is (a copy? the same planes?) and match it.
- [ ] (from Phase 240) `palette pen` sweep diffs (`doc/sweeps/owners.yaml`): re-run the sweep after Phase 240's AGA palette and 256-colour pen sharing and fix what remains, per app (ObtainPen/ObtainBestPen order, LoadRGB32 on custom screens).
- [ ] (from Phase 244) DPaintV's Settings/History sub-items ("#?") are 37 wide on 3.1, 21 on lxa (LayoutMenusA with the same labels and font; the reference measures 16 more pixels - find the input with a probe that copies DPaint's NewMenu flags/command strings).
- [x] (from Phase 244) FinalWriter_D's buttons carry GFLG_IMAGEDISABLE: Intuition sets it when the gadget's image answers IA_SupportsDisable (probe `intuition/imagestate`).
- [ ] (from Phase 244) SnoopDos: the checked "Task priority" item, sub-item width 36 vs 37; AmiBlitz3's window keeps WFLG_WINDOWTICKED at the snapshot (it can also differ between two runs of 3.1: PageStream, Phase 282).
- [ ] (from Phase 244) A system requester measures its body with the screen RastPort's current font on 3.1 (probe `intuition/reqfont`); with a font other than the screen font its height differs on lxa (+3/+5 instead of +2 for topaz 9) - the probe prints widths only for that case.
- [ ] (from Task S12a) DevPac's editor window has WFLG_WINDOWTICKED when "Settings" is open in all of ten runs on 3.1 (50 to 59 frames between typing and the menu), on lxa in seven, before the changes of Task S12a too, with other numbers. Golden `DevPac/devpac-edit` uses 54 instead of 50 since then, which hides it. Find out when Intuition sends the last tick to a window that loses the activation.
- [ ] (from Phase 222) residual divergences recorded in goldens and sweep clusters (`doc/sweeps/owners.yaml`): SimpleGad window title, DevPac Settings gadget texts, AutoRequest `WFLG_VISITOR`, Typeface's BGUI scroller knob, DirectoryOpus pixels; re-promote as they are fixed.
- [ ] (from Phase 222) `BitMapScale()` leaves its own DDA values in `bsa_XDDA`/`bsa_YDDA` on 3.1 (X 1:2 -> -3, 3:5 -> -5, 300:301 -> -342; Y 3:1 -> -5, 7:4 -> -8).
- [ ] Gate: no golden diff, pixel budget or `doc/sweeps/owners.yaml` rule names this phase; the generic catch-all rules there are removed (an unmatched cluster then gets a new phase stub) or, where a known cause remains, re-owned by the open phase that has it.

### Phase 287 — Golden residue, `rtg` profile
**Class**: Compatibility (split from Phase 256). Objective: the `rtg` goldens reach the reference.
Some `rtg` goldens also depend on other phases' causes: `DPaintV/dpaintv-rtg` on 286 (GTLV_ShowSelected string, sub-item widths) and 264 (desktop icons); `FinalWriter_D/finalwriter-rtg`'s 3427 px (dialog) are desktop icons (264); `Chrome/gallery-rtg-workbench`'s 118 px are a desktop icon (264).
- [ ] (from Phase 243) ProWrite 3.3 (goldens `ProWrite/prowrite-rtg`, aga `apps/prowrite`, ~13 800 px): on lxa its screen title bar and the "Untitled #1" window frame and scroll gadgets are painted over. The relay trace (`graphics:RectFill,SetRast,...`) shows lxa running a different drawing path: SetRast()/RectFill() on a RastPort that later belongs to the window, where 3.1 draws small gadget images into a 20x9 offscreen RastPort. The clip region of Phase 282 (Intuition's own drawing is cut by it) may explain a part. Find the call whose result sends ProWrite down the other path.
- [ ] (from Phase 243) PPaint (golden `ppaint/ppaint-rtg`): its WDRAGGING gadget has GACT_BORDERSNIFF (0x8000) on 3.1, and its paint backdrop window has WFLG_RMBTRAP; 3.1 returns 7 for ReadPixel(0,0) on PPaint's private RastPort (the 1 px brush-cursor diff).
- [x] (from Phase 243) System requesters have 3.1's distances in the PAL and board modes tried (probes `intuition/sysreqmodes`, `rtg/sysreqboard`; goldens `Req/gallery-rtg-*` 0 pixels), and the menu of asl's screen-mode info window is 583 pixels as on aga.
- [x] (from Phase 243) FinalWriter's toolbar images have 3.1's pens on the RTG Workbench, whose last four pens are shared (probe `rtg/sharedpens`), and the menus have 3.1's widths: `dri_CheckMark` and `dri_AmigaKey` were NULL (probes `intuition/menuimages`, `rtg/menuimages`). A gadget class gets them too in GM_RENDER, with the pens and flags of its screen; it got the default pens and no images (probe `intuition/renderdri`). Golden `FinalWriter_D/finalwriter-rtg`, editor: 0 pixels.
- [x] (from Phase 246) Menus of a window on the 8-bit RTG Workbench: what is selected is inverted in the two pens of the menu bar, separators are 3.1's (probe `intuition/menulook`). What is left in `RtgReq/gallery-rtg-*req` menu0 (2752 pixels) are the Workbench's icons (264).
- [x] Final Writer's own screens on the graphics board, 2 to 256 colours: start window, editor and a dialog have 3.1's pixels. The board keeps no bits of a pen above the screen's planes (probe `rtg/fewplanes`), and the Amiga key and its letter follow the item's text (probe `intuition/menulook`).
- [ ] The Amiga key of a menu in a font whose key size is not in the table of `intuition/sysiscaled`: 46 pixels per key differ in Final Writer's own menus on the board, because lxa takes the nearest size and scales it. Find 3.1's rule for the shape, or add the size.
- [ ] Gate: no golden diff or pixel budget names this phase.

### Phase 288 — Single-program Fish disk cases
**Class**: Compatibility (split from Phases 255 and 256). Objective: each program named below behaves as on 3.1. Scheduled last in M5: each item blocks one program.
- [ ] (from Phase 237) A `workbench.task` resident (FindResident(); GoWB starts it with `CreateProc(.., (rt+42)>>2, ..)`, a seglist at RomTag+42 on 3.1). Probe `exec/residents` first.
- [ ] (from Phase 237) 1.3 BCPL `Run` copies lose the rest of their command line: the background CLI reads only "\n" (Fish YachtC3's `loadproc SOUNDPROC` never starts SOUNDPROC; on 3.1 `loadproc Echo >file hello` writes hello). `lxa_bcpl_cli_start`/`CliInitRun` current input.
- [ ] (from Phase 237e) Fish AmigaCOMAL (demo and Install) quits after its first OpenWindow() on lxa (BltClear()'s registers are 3.1's since 237e): find the next call whose registers or flags it tests (relay traces change the flags - compare with a probe).
- [ ] (from Phase 237e) Fish vt100 2.6: on the reference it stays with its windows after OpenDiskFont("j132.font") fails, apparently blocked in CloseWindow() after RemTask() of its iconify task; on lxa it closes and exits. Find out what 3.1 does there (probe RemTask() of a task waiting on a window's port, then CloseWindow()).
- [ ] (from Phase 279) Fish Rocket chases the pointer with a sprite and ends when the two sprites touch: it reads CLXDAT ($dff00e), which lxa does not have, so it runs for ever. It only ended before because audio.device reported its five-minute sound as finished at once.
- [ ] Gate: each program named above behaves as on the reference in a mass run or scenario.

---

## M6 — WINE-like Desktop Integration (New Features)

### Phase 260 — Launch UX & app prefixes
- [ ] Register `binfmt_misc` for hunk executables (magic `0x000003F3`), so `./MyAmigaApp` just runs.
- [ ] `.desktop` launcher generation.
- [ ] Per-app "prefixes" (the counterpart of `WINEPREFIX`) built from manifests: assigns, libs and prefs overlays.
- [ ] Volume model: every host path must belong to a volume. Today `ParentDir()` from an assign that lies outside all drives walks up to a bogus `home:` volume (FinalWriter builds its font path this way), so `HOME:` cannot simply be pointed elsewhere. Add a fallback root volume and isolate `HOME:` in test prefixes.

### Phase 261 — Host clipboard bridge
- [x] clipboard.device unit 0 <-> host clipboard: IFF FTXT <-> UTF-8 with Latin-1 mapping, both ways, change hooks, deferred clips, 1 MB limit; off in liblxa, on the virtual clock and without a display (`src/lxa/lxa_clip.c`, `lxa_ftxt.c`, `lxa_hostclip*.c`, `tests/cli/test_clipboard.py`: X11, niri on Wayland and through Xwayland, doc/configuration.md `[clipboard]`). Probe `clipboard/changes`: hook timing and the state after a SatisfyMsg. Tried both ways with Devpac, MaxonBASIC and EdWord Pro on Xvfb.
- [ ] Copy and paste in the console, then C:ConClip: a task of its own, because lxa's console has no character map, no selection and no snip hooks. String gadgets need nothing: on 3.1 right Amiga-V and right Amiga-C type the letters there (probe `clipboard/strgadget`). Measured on 3.1 with the Startup-Sequence's ConClip running, in a CON: window on the Workbench:
  - Dragging with the left button marks characters, across lines too. Right Amiga-C writes one FTXT clip with one CHRS chunk to unit 0: the marked text, lines without trailing spaces and joined by LF, no LF at the end.
  - Right Amiga-V in cooked mode gives `Read()` the clip's text as typed input, with its LFs (after Return for the last line); in raw mode (`SetMode(fh, 1)`) each LF arrives as CR (0x0D).
  - In a window opened with console.device itself (units 0, 1 and 3) right Amiga-V gives the reader `9b 30 20 76` (`CSI 0 SPACE v`), and the program has to paste. Nothing was copied there, on unit 3 (CONU_SNIPMAP) neither, which RKRM lets one expect: measure that again first.
  - Parts: a character map per console (CONU_CHARMAP, CONU_SNIPMAP), marking and showing it (also while the text scrolls and after a resize), the way ConClip gets the snips (console.device autodoc: a private buffer without it, clipboard unit 0 with it), ConClip's public port `ConClip.rendezvous`, paste into cooked and raw input, C:ConClip with its arguments. Gate: a probe for each point above equal to 3.1, and `tests/cli/test_clipboard.py` copies and pastes through a CON: window.
- [ ] Undo in a string gadget (right Amiga-Q) puts the cursor at the end of the text, on 3.1 where it was before (measured: "abcdef", cursor at 3, right Amiga-X, right Amiga-Q).
- [ ] EdWord Pro ignores right Amiga-V from the real keyboard on lxa (seen on Xvfb, with and without the shared clipboard; its menu entry works), but takes it on lxa and 3.1 when the event is injected. Devpac and MaxonBASIC take the same key. Find the difference between the two event sequences.
- [ ] `cli_clipboard_wayland` under load: with 16 copies of `WaylandTest.test_a_late_answer` at once about a quarter end with "no answer" from the test program within its time (18 of 64 before, 17 of 64 after Phase 258's file requester), and it failed once in a normal parallel run, with one update of the clip too many (3 instead of 2). Find out whether lxa hangs or is only slow.
- [ ] console.device's `RawKeyConvert()` returns the 16 bits of `MapRawKey()` with garbage in the upper half of D0 (0x07820000 after the release of right Alt: `SYS:RawKey` then prints 65536 characters again and again). `_keymap_MapRawKey()` is a `WORD` function and `__g_lxa_console_RawKeyConvert()` reads D0 as a `LONG`. Probe what 3.1 returns, and audit the other `WORD` entry points.

### Phase 262 — Disk images
- [ ] Mount ADF/HDF read-only as DOS volumes on the host side, then trackdisk.device on top of ADF images (it does no I/O today).

### Phase 263 — Rootless polish
- [ ] Host window decorations policy, HiDPI integer scaling, AppWindow drag-and-drop from the host file manager, AppIcon → host tray.
- [ ] (from Phase 281) Focus. Keys go to the active Amiga window. A host window that gets the focus without a click inside (its title bar, Alt-Tab) does not become the active one (SDL's focus events are ignored, seen in the source). When the host window of a requester closes, no window of lxa has the focus on Xvfb and keys are lost until one gets it; a window manager picks one.
- [ ] (from Phase 281) A window on the Workbench screen has no Amiga title bar and borders at first (KickPascal's editor); they appear when a requester over it closes. `_intuition_OpenWindow()` skips `_render_window_frame()` for windows with a host window of their own (Phase 147a), a later refresh draws the frame. Decide for one of them.
- [ ] (from Phase 281) Host windows of requesters are too large and show more than the requester: KickPascal's, about 320x170, gets 630x174 at 10,0 and the title "LXA Window". The one of the screen-mode requester (`Tests/Gallery/Asl sm f0 m0 x30 y20 w318 h150`, 318x150 at 30,20) is 610x170 and shows the Workbench screen from row 0 to the right and above, without the requester's title bar text (seen on Xvfb without a window manager; clicks fit what is shown). Find out where position and size go wrong.
- [ ] (from Phase 281) `MoveWindow()` puts the host window in the wrong place: the ROM hands `EMU_CALL_INT_MOVE_WINDOW` x and y in two registers, the host expects both in one (`lxa_dispatch.c`), so x becomes 0 or -1 and y becomes x. Dragging an Amiga title bar goes through it, too.
- [ ] In the rootless mode SimpleMenu's window is not in its host window, which shows the empty Workbench from the title bar down, as if the program had opened nothing; its menu works. The size of the Workbench makes no difference, `--screen` shows it. Seen under Xvfb without a window manager.
- [ ] (from Phase 281) Host windows are unscaled: pixels of 640x256 and lores screens are not in proportion. The Workbench of 640x512 (the default) is. `screen_view.c` has the arithmetic for `--screen`.
- [ ] (from Phase 281) The pointer is the host's in both modes: `SetPointer()` images (a busy pointer, a paint program's cross) are not shown. Hand them to the host as cursor, scaled as the picture.
- [x] The Amiga keys can be chosen (`config.ini` `[keyboard]`), for keyboards without Windows keys; qualifiers come from the keys held; Caps Lock as Ctrl (`hostinput_gtest`, `cli_keyboard`: X11, Wayland, Xwayland with `compose:ralt`, `ctrl:nocaps`).
- [ ] (from Phase 281) International key 0x2B: SDL reports an ISO keyboard's key beside Return as the US `\` key, so it gives 0x0D there and 0x2B cannot be typed (the `#` of a German Amiga keymap). Needs a setting or a look at the host's layout.

### Phase 264 — Workbench
- [ ] C:LoadWB (deferred from Phase 221). The harnesses already open LoadWB's backdrop window (`LXA_WB_WINDOW`, Phase 238); its desktop icons are missing. (from Phase 237e) Fish Dk x2 scan the Workbench screen's pixels for the disk icons and quit without them.
- [ ] Drawer icons (`.info`) for lxa's system partition: the reference's SYS: root holds 8 (DOpus lists them; `dopus-startup`/`dopus-select` scroller-knob ignore regions).
- [ ] (from Phase 240) DOpus' status line: the free CHIP/FAST/TOTAL amounts and the clock differ by what the reference's Workbench and lxaprobe hold and by its boot time (`dopus-startup`/`dopus-select` status-line ignore regions). Decide with the harness Workbench whether these become comparable or stay ignored with this phase as owner.
- [ ] Decide the scope: a hosted `LoadWB` desktop versus relying on the host desktop. If a desktop is in scope, write lxa's own (AROS Wanderer as a reference only).
- [ ] Directory Opus 5 as a candidate for that desktop. Compared with 3.1 (Task S12a, goldens `DirectoryOpus5/*`): start, file work, settings and the desktop in its Workbench mode are identical. An installation makes `LoadWB` resident as `DOpus5:C/LoadDB`, which starts `DirectoryOpus ENVIRONMENT=workbench WBSTARTUP=YES`, or `C:LoadWB` when `DOpus5:` is missing or Shift is held down. Missing in lxa for daily use: a Startup-Sequence that calls `LoadWB` (lxa has no `C:LoadWB` to fall back to), `SYS:WBStartup` (not compared), MultiView and AmigaGuide for its file types and its help (Phase 254).
- [ ] Differences seen beside it: the default icons of disks and drawers have lxa's artwork in sizes of their own, so labels are a pixel or more off (`GetDefDiskObject()`); `CLIPS:` and `RAM:Clipboards` exist only on 3.1, the assigns `GADGETS:` and `HELP:` only in lxa; the host's drives report `ID_DOS_DISK`, 3.1's hard disks FFS (`DOS\1`).
- [ ] The pixel functions of Picasso96API.library and cybergraphics.library do not wait for a layer another task holds, as graphics.library's do since then (probe `layers/drawlock`).

### Phase 265 — Audio validation (was legacy 169)
- [ ] audio.device looks at the time once a frame, so a reply comes up to 20 ms late (`scale.p` takes 5 % longer than on 3.1; 3.1 replies when the last word begins, lxa when it has been played), and ADCMD_PERVOL changes nothing that is playing. CMD_STOP and CMD_START do nothing, and the channel interrupts (level 4) come from its VBlank hook only, not from DMA a program starts itself (seen in the source). The device should drive the four channels of `src/lxa/lxa_paula.c` through the registers instead of handing whole writes to the host.
- [ ] CMD_FLUSH, CMD_RESET and AbortIO() of a write that plays: on 3.1 it comes back with io_Error 0 and the write queued behind it still plays; lxa gives IOERR_ABORTED and aborts both. A write without ADIOF_PERVOL lasts one or two cycles for ioa_Cycles 1 on 3.1, always one on lxa (probe `exec/audioloop` only checks the period).
- [ ] The host's sound device stays open, and is fed silence, from the first sound until lxa ends: SDL's and PulseAudio's threads cost up to 4 % of a core, and the host's output cannot sleep. SDL's pause does not help, it plays silence itself. Closing it after some seconds of silence cuts the next first note where the host's output needs time to wake up (50 to 70 ms on PipeWire), so that has to be solved first, e.g. with silence ahead of the sound.
- [ ] The attach modes (ADKCON: a channel modulates the volume or period of the next one) follow the Hardware Reference Manual; compare them with FS-UAE's output.
- [ ] ProTracker as a test program: plays a module with 3.1's register writes, as Sonix does (279). The version to try is ProTracker 4.1 (https://github.com/akustikrausch/protracker4): Kickstart 2.04 and newer, 68000 and up, a window on an RTG screen and AHI as options; its own licence (free to copy, not for sale, the names stay in the about box). Find out first how much of the custom chips it drives itself; a version that needs more than Paula and the CIA timers is out of scope.

---

## M7 — Dev Platform, Toolkits, Performance

### Phase 270 — External process emulation + DOS output capture (was legacy 167)
- [ ] Real m68k subprocesses for `CreateProc`/`Execute`/`SystemTags` with output capture, for the compile and run workflows of DevPac, ASM-One, BlitzBasic and KickPascal. Each workflow is validated against the reference.

KickPascal's part is done early, in Phase 281.

### Phase 271 — MUI hosting (was legacy 170)
- [ ] The real `muimaster.library` (present on the reference machine; the user supplies the binary). Audit BOOPSI against MUI's needs. Gate: an MUI app's main window matches the reference tree.
- [ ] MUI 5 beside the version on the reference machine (which 68020+ and API level it asks for, see 273).
- [ ] Tachyon (https://github.com/FreeMEM/tachyon, MIT), a native Amiga web browser on MUI 5 in alpha: does it start on lxa? It needs `bsdsocket.library` and AmiSSL (68020+) for the network, which lxa does not have; local pages first. Then see whether lxa's short turnaround helps to develop it further.

### Phase 273 — OS 3.2 / 3.9 API levels
- [ ] Decide one rule for post-3.1 (V44-V47) extensions lxa already has: Phase 220 removed input.device `IND_ADDEVENT` (V47) to match 3.1, but kept console scrollback, icon/workbench V44, layers V45 and diskfont V45 calls as `lxa_only` tests. Either all stay (gated by version) or all go.
- [ ] Per-version reference profiles. Decide which V44+/V47 functions lxa exposes; the gadtools V47 stubs are an early instance.

- [ ] (from Phase 222) diskfont, locale, icon and workbench report V44-V47 where 3.1 has V40 (Directory Opus 5 takes another path for its icons, with `GetIconTagList()` and `LayoutIcon()`, when icon.library is V44); 3.1 ships older mathtrans/mathieeedoub*/rexxsyslib (V36-V38): decide per API level. rexxsyslib (Phase 250) implements the 3.1 function set only; the V45 additions (`LockRexxBase`/`UnlockRexxBase` already exist) belong to this decision.
- [ ] dos V47 LVOs without implementation, absent from 3.1's dos.library (V40 ends at `SetOwner`): `VolumeRequestHook`, `GetCurrentDir`, `PutErrStr`, `ErrorOutput`, `SelectError`, `DoShellMethodTagList`, `ScanStackToken`.
### Phase 274 — Performance (was legacy 163)
- [ ] With deterministic time, wall time becomes measurable per scenario. Profile host overhead with `--profile` and set budgets per scenario.
- [ ] **Emulated-cycle cost of ROM rendering** (found in Phase 201; every ROM cycle is now emulated time): an open menu re-renders all items on every VBlank (~80–500 K cycles per item); `RectFill`/`SetPixelDirect` and `Text()` still work pixel by pixel (~37 K cycles per character including menu overhead). Make rendering row/word based and repaint only the changed highlight. Measure with `lxa_get_idle_cycles()` and PC sampling (`tools/rom_symbolize.py`).
- [ ] (from Phase 281) console.device calls `Text()` once per character: inserting a key in the middle of a 60 character line costs KickPascal about 2.5 frames, 84 % of it in `Text()`. 3.1 draws whole runs with one call (`text.jsonl` of `kickpascal-build`), which is also why the compat database lists "Text() strings missing in lxa" for KickPascal.
- [ ] (from Phase 281) KickPascal's file requester fills its list slowly: 3.1 is done less than 0.7 s after a click on `*.p`, lxa after more than 3 s of emulated time, the CPU never idle, with as many `ExNext()` calls. The finished list is the same. Also `ReadPixelArray8()`: about 2000 cycles per pixel.
- [ ] (from Phase 281) Window operations on overlapping simple refresh windows can take very long (161 s of emulated time in one test, cause unknown): find where the time goes.
- [ ] Cheap speed wins, run early with Phase 276: start with the per-instruction debug callback `cpu_instr_callback` (about 36 % of a CPU-bound run).

### Phase 275 — CPU core evaluation (was legacy 172)
- [ ] Moira or JIT, considered only once host overhead is no longer dominant.
- [ ] JIT candidates: Emu68 (ARM) and RelevoJIT (x86-64, https://github.com/FreeMEM/RelevoJIT, interpreter and JIT with a C interface). Both are MPL-2.0: usable as a separate part, never copied into lxa's files. Measure a CPU-bound program and KickPascal's compiler against Musashi, and check interrupts at instruction boundaries, the illegal-opcode host calls and the deterministic cycle count (`lxa_vclock.c`), which the tests rest on.
- [ ] DashOS's "Amiga box" as a Linux program (https://github.com/FreeMEM/dashos, MPL-2.0) has lxa's aim, with a JIT and native libraries: run some M5W programs in it once and compare what works and how fast. Its documents only, its code is not copied.
- [ ] (from Phase 240) The 68040 MMU: on the reference 68040.library/SetPatch enable it (TC = $8000, SysInfo "68040 (IN USE)", VBR at $07820CA4 allocated then); lxa reports TC 0 and keeps its VBR at the start of fast RAM. Musashi has no 68040 MMU; the probe `exec/machine` leaves TC out until a core has one.

### Phase 276 — Developer experience
- [x] lxa as a command line tool: stdout is the program's alone, messages go to `~/.lxa/lxa.log`, exit codes, stdin from pipes and files, the current Linux directory as `CWD:`, Ctrl-C as a break, SIGTERM (`tests/cli/`, README "On the command line"). Tried with a Makefile and Aztec C 5.0a: compile, assemble, link and run, no display, also with `make -j8` in a fresh home. A crash that leaves nothing to wait for ends lxa with 139, lost output with 125.
- [ ] `..` in a name: `Open()` goes up as Linux does, out of the volume too, `Lock()` finds nothing (`lxa Type ../f` works, `lxa Copy ../f g` does not). Probe what 3.1 does with a file of that name, then make both the same.
- [ ] Host-side debugging of m68k apps: a gdb stub on Musashi, and symbol loading from hunk debug info.
- [ ] Debugging in VS Code on top of that stub: breakpoints, stepping and variables in the program's source.
- [ ] Friendly crashes: name the exception, the address and, with debug info, the source line, and what the program had open, instead of a bare Guru. Dash's runtime (https://github.com/FreeMEM/dash) shows how it can read; AQB could do the same for its own programs.
- [ ] Together these make lxa the "viable development platform" from the original vision.

### Phase 289 — FreeAction (replaces 272, ReAction / ClassAct hosting)
**Class**: New feature. Objective: ReAction applications run on lxa with FreeAction, the open-source ReAction clone.
- [ ] **Decision for the user**: FreeAction supplies third-party classes, so it needs an explicit exception to the third-party rule (AGENTS.md §1) before work starts.
- [ ] Keep FreeAction clean of the disassembly in `../../../revaction` and `../../../freeaction/others`.
- [ ] Needs an OS 3.9 reference profile (the user has AmigaOS 3.9 media). Add a second refsys profile.
- [ ] Gate: a ReAction app's main window on lxa with FreeAction matches the OS 3.9 reference tree.

### Phase 298 — Beyond AmigaOS 3.1 (study)
**Class**: New feature. Objective: decide whether and how lxa offers programs more than AmigaOS 3.1, while 3.1 stays the tested base. The first goal program is CodeCraft (GPL-2.0, https://gitlab.com/boemann/codecraft, Aminet `dev/misc/Codecraft`), an IDE with a source-level debugger that needs AmigaOS 3.2.3 and its TextEdit.
- [ ] Which functions and classes of 3.2 well-behaved programs use, CodeCraft first: list its library and class calls and compare them with the public documents of the NDK 3.2.
- [ ] How a 3.2 reference machine is set up from the user's own licensed copy, beside the 3.1 one: a second refsys profile, nothing of it in the repository.
- [ ] Whether the version numbers of the libraries become a setting, so that programs see 3.1 unless told otherwise and every present test keeps its meaning. This includes the rule Phase 273 asks for.
- [ ] Gate: a written decision, and a list of what CodeCraft needs with an estimate for each part.

### Phase 299 — Native applications (study)
**Class**: New feature, after 275. Objective: decide whether and how lxa runs applications compiled for the host's processor (x86-64, ARM) beside 68k ones. A faster 68k is not the end of the road: a living Amiga would have changed its processor.
- [ ] How AROS does it (reference only): its ELF programs and loader, library calls and register arguments off the 68k, 64 bit pointers in AmigaOS structures, byte order, 68k programs on other processors.
- [ ] How the Mac did it: 68k code beside PowerPC code (Mixed Mode, fat binaries), Universal binaries, Carbon and Classic.
- [ ] Which binaries: AROS' own ELF programs, or a format of lxa's; and whether one file can carry 68k and native code.
- [ ] Gate: a written decision, and one small native program with a window on lxa beside a 68k one.

---

## Scoreboard (updated at every milestone)

| Metric | Baseline (v0.10.13) | M1 target | 1.0 target |
|---|---|---|---|
| Apps catalogued / rated Gold+ | 19 / unrated | 19 / measured | 40 / 25 |
| Now: apps catalogued / Gold+ on startup coverage / Gold+ on workflow coverage | 39 / 13 / 7 (2026-12-27, stricter rules) | — | 40 / 25 / 12 of M5W |
| Now: reference goldens | 114 | — | 300+ |
| Scenarios with reference goldens | 0 | 4 | 300+ |
| Test programs validated on real OS | 0 / 225 | — | 225 / 225 |
| Stubbed system-library LVOs (Phase 203 inventory) | 85 stub + 39 partial + 117 without implementation (v0.11.1) | measured | 0 used by the corpus |
| Line coverage (host + ROM) | ROM 82.9 % / host 40.8 % (v0.14.0, Phase 252; v0.11.0: 77.3 % / 32.6 %). Phase 281: ROM 83.9 % / host 40.8 %, the ROM without asl, commodities, iffparse and locale, which are in `LIBS:` now and count per LVO only. Over the same files the ROM went from 83.7 % to 83.9 %; the four had 86.1 % when they left. At the close of 281 (v0.15.0): ROM 85.6 % / host 42.7 %; `lxa_intuition.c` is in the ROM figure now (objdump gives its line numbers), without it the ROM has 84.6 % Phase 258, after the file requester: ROM 85.9 % / host 47.0 % | measured | never decreasing |
| Flaky-test rate (20× runs) | 0 / 20 under load (v0.11.0) | 0 | 0 |
| Full-suite wall time `-j16` | 22 s (v0.11.0; was 110 s) | ≤145 s | ≤120 s |

---

## Roadmap Policy (unchanged in spirit)

1. **Priority order**: Quality → Amiga compatibility → Performance → New features. RDD infrastructure counts as Quality. Exception: Phase 270 (KickPascal's part, in 281) and Phase 276 (with the cheap speed wins of 274) run early, because compile-and-run apps and lxa's own development need them.
2. **No pooling sections.** Every issue is either a TODO in an existing phase with the same root cause or a new numbered phase with a test gate. The compat DB links divergences to phase numbers; it is not a backlog.
3. **`DISABLED_` tests and failing goldens** must each be the objective of a scheduled phase.
4. **Completed phases** collapse to one row in the summary table below.
5. **Length budget**: about 600 lines. Put deep detail in skills and `doc/`.
6. **Decisions for the user** stay marked in their phase until the user decides.

---

## Completed Phases (Summary)

| Phase | Title | Version |
|---|---|---|
| 1–159c | Legacy era: core emulator, exec/dos/graphics/intuition/layers/gadtools/etc., host test API, 19-app driver suite. See `doc/roadmap-legacy.md` and git history. | ≤ v0.10.14 |
| 200 | Roadmap & agent-docs reset: AGENTS.md for Claude Code + RDD/clean-room rules, workflow skill de-pooled, stale stub comments removed, `apps/README.md` manifest rule. | v0.10.15 |
| 201 | Deterministic virtual time: cycle-derived VBlank/timer/DateStamp (`lxa_vclock.c`, 25 MHz virtual CPU, idle skipping), emulated-time timeouts (`EmuDeadline`), real `WaitTOF`, ReadEClock overflow fix, host stdin detached under liblxa, 38 hot-path LPRINTFs demoted, ROM built for 68020, faster `Text`/`memset`/`CopyMem`. Suite 110 s → 22 s, 20/20 runs under load green. | v0.11.0 |
| 202 | Measurable coverage: ROM PC-bitmap coverage + disk-library vector coverage (`LXA_ROM_COVERAGE`), host gcov (`-DLXA_COVERAGE=ON`), `make coverage` → merged lcov + HTML, per-LVO table `doc/coverage/lvo-coverage.md`. Baseline: ROM 77.3 %, host 32.6 %, 787 LVOs tested. | v0.11.0 |
| 203 | Stub telemetry: `LXA_UNIMPLEMENTED` → EMU_CALL_UNIMPLEMENTED for every stub/partial/private slot/empty exec vector (173 sites), `lxa_get_unimplemented_log()`, `lxa.log` summary, `--strict-unimplemented` (exit 125, stubs only), `tools/stub_inventory.py` → `doc/stub-inventory.md` (+117 LVOs without implementation); empty vectors/private slots no longer halt the emulator; console unknown commands return IOERR_NOCMD. | v0.11.1 |
| 204 | Menu/input scripting API: `lxa_select_menu_path()`, `lxa_find_menu_path()`, `lxa_get_menu_rect()` (live MenuStrip geometry), non-atomic `lxa_inject_drag_begin/_step/_end`, `lxa_get_qualifier_state()`; Intuition now opens menus on a menu-button press over the screen bar with no window under the pointer; MaxonBASIC/KickPascal/ASM-One menu tests migrated; `MenuPixelStateDuringDrag`. | v0.11.3 |
| 210 | Reference system builder: `tools/refsys/` (`build_refsys.sh` fresh WB 3.1 + 68040.library, profiles `aga`/`rtg` with Picasso96 2.0 + uaegfx; `refctl` boot/ping/shot/stop with per-instance Xvfb, TCP serial, fresh SYS copy). Boot to Workbench 1.6 s, 10/10 boot+ping, 8 parallel instances. | v0.11.2 |
| 211 | `lxaprobe` guest agent (`tools/refsys/agent/`): serial line protocol (PING, RUN, WAIT_WINDOW, WAIT_IDLE, DUMP_TREE lxa-tree/1, SNAP pen-index, MOVE/CLICK/PRESS/RELEASE/KEY/TYPE/MENU via input.device, Text() hook, SetFunction TRACE relay, MODES, QUIT with survivor/memory check, SETCLOCK); `rtg` profile Workbench on uaegfx 800×600×8; `refsys_selftest` ctest (Clock scenario). | v0.11.4 |
| 212 | Snapshot bundle schema & lxa parity: `doc/rdd-snapshot.md` (lxa-bundle/1, lxa-tree/1, LXASNAP1) with JSON Schemas; liblxa `lxa_dump_tree_json`, `lxa_capture_{screen,window}_indexed`, `lxa_text_log_*` (NDK offsets generated by `tools/gen_ndk_offsets.py`); `liblxa.so` + `tools/rdd/pylxa.py`; `tools/rdd/bundle.py`; host objects crossed into emulated memory as 32-bit handles (fixes PIE processes); ctest `rdd_python`. | v0.11.5 |
| 213 | Scenario DSL & twin runner: `tools/rdd` (`python3 -m rdd run … --backend lxa\|ref\|both`), YAML steps launch/wait_window/wait_idle/frames/click/menu/type/key/snapshot/quit, gadget clicks resolved from each backend's own tree, reference instance pool + result cache, manifests moved into `apps/<App>.json`; starter scenarios cli-helloworld, simplegtgadget, dpaintv-startup, dopus-startup on both backends. Fixes found on the way: lxa idle detection ignored the running task, `ActiveScreen` not updated by `ActivateWindow`, agent RUN command name, TRACE string arguments. | v0.11.6 |
| 214 | Comparator, report & vision review: `tools/rdd/compare.py` (tree diff with ignore list and GadgetID pairing, pen-index pixel diff with 16 px heat-map regions, palette/Text()/stdout), `python3 -m rdd report` (composite lxa \| reference \| diff ×2 with grid, HTML, `compare-summary.json`), `findings.yaml` format + validator, skill `rdd-review`; dry run `doc/findings/2026-10-02-starter.yaml` (7 findings, routed to Phases 222–224). | v0.11.7 |
| 215 | Golden promotion: `python3 -m rdd promote <scenario> --phase N` copies reference bundles to `tests/golden/<app>/<scenario>/` with a ratchet (known tree diffs + pixel budget + known size, each owned by a phase); `rdd golden` replays on lxa (fail on new divergence, `tighten` on improvement); one CTest per golden (label `golden`, DISABLED only via `golden.json`, `golden_lint` checks owning phases). 6 goldens (HelloWorld, SimpleGad, SimpleGTGadget, GadToolsGadgets, DOpus, DPaint V); an injected 1 px GadTools label shift fails `gadtoolsgadgets`. Python goldens instead of generated GTests: the scenario replay lives in pylxa. | v0.11.8 |
| 216 | RDD skills & loop: skills `rdd-reference`, `compat-sweep` (parallel per-app triage in worktrees, coordinator clustering); `python3 -m rdd cluster` (mechanical tree-diff clusters with bit-level flag signatures and folded geometry + reviewed findings; owners from golden ratchets, findings and roadmap text; phase stubs for unowned clusters in ≥ 2 scenarios); `python3 -m rdd loop` (run → report → goldens → cluster → sweep report, non-zero on golden regression or unowned cluster). First loop: `doc/sweeps/2026-10-02-loop.md`, 6 scenarios, 6/6 goldens pass, 0 unowned multi-app clusters (no stubs). Compat-DB refresh moved to Phase 230. | v0.11.9 |
| 220 | All m68k test programs run on real AmigaOS 3.1 (`python3 -m rdd suite-ref`: batched reference runs with `WAIT_EXIT`, `SYS:Tests` overlay, crash/hang detection, per-binary cache): 236 programs → 197 identical on both, 26 `lxa_only` and 13 `interactive` (owned by Phase 224) in `tests/ref_suite.yaml`; 196 `expected.ref.out` captured from the reference and checked by CTest `ref_expected_outputs_*`. Six parallel triage agents fixed the tests that encoded lxa guesses and the lxa behaviour they hid (dos: error codes, locks, Seek/Close, ParsePattern, ReadArgs, IoErr rules, Execute/C:Execute, AddSegment; exec: signals, RawDoFmt, vblank servers, CIA, trap convention + held tasks; graphics: InitBitMap/RastPort flags, draw modes, regions, sprites/GELs, display database; intuition/gadtools/BOOPSI/icon/iffparse/datatypes; devices: timer, clipboard, gameport, ramdrive, parallel/printer, console CSI/SGR, layers scrolling/damage). | v0.11.13 |
| 221 | C: commands & Shell parity: 11 shell scripts (`tests/shell_parity/`, runner `SYS:Tests/ShellParity/Run`) produce output identical to WB 3.1's commands (`.ref.out` from the reference, checked by `ref_expected_outputs`). Shell rewritten after the 3.1 shell (commands run in-process via `RunCommand`, vars/backticks/aliases/redirection, internal commands, If/Skip/Lab/FailAt); dos `ReadArgs` rewrite, in-process `RunCommand`/`System`, `MatchFirst` recursion, date strings, 3.1 fault texts, `NameFromLock` volume names, protection bits in xattrs; List/Dir/Type/Copy/Delete/Rename/Protect/Filenote/MakeDir/Join/Search/Sort/Eval/Wait/Date/Version/Status/Avail/Info/Assign/Execute rewritten to 3.1 output; new Which, SetDate, AddBuffers, CPU, DiskChange, IconX, LoadResource, Lock, Relabel, RequestFile, SetFont, SetKeyboard, SetPatch, version.library 40.42. Decision table `doc/c-commands.md` (Ed/Edit/hardware tools out of scope; ConClip/AddDataTypes/Mount/IPrefs/LoadWB owned by Phases 261/253/255/236/264). | v0.11.14 |
| 222 | API conformance probes ("WINE tests"): ~60 reference probes over exec, dos, utility, graphics, layers, intuition, gadtools, locale, keymap, iffparse, icon, diskfont, clipboard (ReadArgs, dos buffering, GELs/copper, PaletteExtra, VideoControl, Text/areas/blits/flood, ClipRects/damage/backfill, window/screen/requester geometry, every GadTools kind, CON: options, InitResident, library versions), interactive programs validated by scenario; `rdd suite-ref` binary-safe. Leftovers owned by 238/255/256/273. | v0.11.28 |
| 223 | Rendering conformance gallery: starter cluster fixed (Workbench `WBorTop` 2, pen 3 = 102,136,187, FILLPEN title bars with full borders, display ID = requested mode, MenuH/VBorder 4/2, system gadget types/order/geometry/imagery incl. drag gadget, menu drop-down position and rendering, EasyRequest layout, sysiclass/frameiclass/DrawBevelBox imagery, GadTools 3.1 geometry/imagery per kind, NewScreen/NewWindow extension tags, public-screen and visitor rules, default window placement); 7 gallery samples (`tests/gallery/`), 15 gallery goldens, `python3 -m rdd gallery`; existing goldens re-promoted (DirectoryOpus 64157→25245 px with an owned ignore region, SimpleGad 10843→1057). Remaining text-only diffs owned by Phase 225, internals by 222d/e, old-look images by 252. | v0.11.15 |
| 224 | Legacy app tests reference-validated: goldens for DPaint (startup after its 4 s ownership splash, Screen Format), Devpac (startup, typing, Settings), DOpus, Typeface (main + Preview); five pixel-count heuristic tests retired; interactive test programs replayed on AmigaOS 3.1 through lxaprobe input (console key/raw-event input incl. new `idcmp_console`, IDCMP Menu/SizeVerify) - findings fixed: `pr_SegList` segment array (DOpus detach), console.device no longer takes over the window's IDCMP; remaining findings moved to 222d/222e/222f/238/240. Suite: 121 tests, 24 s wall at -j16. | v0.11.20 |
| 225 | ROM font fidelity: topaz 8 (all 224 glyphs, strip layout, TextFont fields) and a new ROM topaz 9 generated from a reference dump (`tests/probes/graphics/romfont.c` → `tools/gen_romfont.py` → `src/rom/romfont_data.h`, ctest `romfont_data_check`, `doc/rom-fonts.md`); OpenFont nearest-size rules; soft styles and Workbench disk fonts identical (`diskfont/wbfonts`); layout offsets the old glyphs hid fixed (window titles, GadTools labels, menu shortcut and ghost pattern). 15 goldens now at 0 diffs; remaining owners moved to 222/252. | v0.11.24 |
| 230 | App corpus & compat DB: 36 apps catalogued (`apps/<App>.json`; 20 added from the user's FS-UAE disk, with provenance and their real third-party libraries; DOPUS/SYSINFO/KP2 are `alias_of` symlinks), `tools/rdd/corpus.py --check` (CTest `corpus_check`), one launch scenario per app (`tests/scenarios/apps/`), `python3 -m rdd compat` derives ratings from a twin run into `apps/compat.yaml` (no free-text issues; divergences linked to phases), `rdd dashboard`, `rdd loop` fails when a rating drops. First run: 1 platinum, 22 silver, 2 bronze, 6 garbage, 5 untested (3 crash the reference too). | v0.11.11 |
| 231 | Shallow sweep & divergence ranking: scenario step `menus` (open every menu, snapshot, cancel) on both backends, `python3 -m rdd sweep gen|run|rank` (36 app sweep scenarios generated from the Phase 230 launch scenarios; ranking crash > no window > tree diff > pixel diff; clustering + phase stubs), explicit cluster ownership map `doc/sweeps/owners.yaml` (checked by golden_lint). Report `doc/sweeps/2026-10-03-sweep.md`: 31 clusters in >= 2 apps, all owned; per-app failures moved to Phase 238. | v0.11.17 |
| 232 | Fred Fish mass run: `python3 -m rdd massrun crawl|lxa|ref|report` (9932 executables from 993 disks; lxa side in a private system copy; reference batched per instance with crash/hang detection). Emulator-level failures (host segfaults, Musashi `exit()`, wall-clock stalls) driven to zero: 32-bit address wrap in RAM/ROM fast paths, copper self-jump recursion, FPU/PMMU fatal errors, Read/Write buffer clamping, `WaitForChar` real-time select, runaway PCs (now a bus error), AmigaOS trap convention with held tasks / Guru for faulting interrupt code, sane stack for held tasks, bounded fault logging, console handles never close host fds; `Open("*")` and the CLI stack-size entry convention fixed. Report `doc/sweeps/2026-10-03-fish-massrun.md`; remaining lxa-only crash classes owned by Phase 237. | v0.11.16 |
| 233 | Relay-trace differential: `src/lxa/lxa_relay.c` traces calls through library jump tables (`LXA_TRACE`, `lxa_trace_start`, return detection by return address + SP, library list refreshed after `OpenLibrary`, ROM-internal calls skipped, `LXA_TRACE_INJECT` fault injection); scenario step `trace:`; reference side via lxaprobe `TRACE`; `python3 -m rdd tracediff` (NDK .fd names, clib-prototype typing, top-level calls only, first divergence in order or return value). Gate: an injected `Seek` return bug is located (`tests/rdd/test_tracediff.py`). Found and fixed: `Close()` returned 1 instead of DOSTRUE, `Seek()` returned the new position and allowed seeking past EOF; `ExecBase->ChkBase` was never set. | v0.11.10 |
| 234 | Legacy app items re-validated with reference goldens: BlitzBasic 2 ted (prop gadgets from a `propgad` probe, old-look screen pens, window re-activation), Cluster2 EXIT (screen MouseX/Y on every input path; blitter masks/shift/descending fixed), DOpus (`DirectoryOpusCopiesFile` re-enabled, PaletteExtra for every screen, string gadget Amiga-X/Q, `.uaem` hidden), SysInfo (beam position registers, address 0); goldens `blitzbasic2-ted`, `cluster2-exit`, `dopus-select`, `sysinfo-gadgets`. SysInfo page gadgets moved to Phase 255. | v0.11.29 |
| 235 | Library override mode: `LXA_OVERRIDE=asl,iffparse` (+ `LXA_OVERRIDE_DIR`, default the reference system's `Libs/`) keeps the built-in library private to the ROM and maps `LIBS:<name>` to the user's AmigaOS 3.1 binary (`src/lxa/lxa_override.c`, `EMU_CALL_LIB_OVERRIDDEN`); only 3.1 disk libraries accepted; `tests/exec/libident`; gate `tests/rdd/test_override.py` (Tests/IffParse/Basic runs on the real iffparse 40.1). Debug-only workflow: AGENTS §6.26. | v0.11.12 |
| 236 | Prefs fidelity: `C:IPrefs` (input, locale, overscan, font, palette, pointer, icontrol, screenmode from `ENV:Sys/*.prefs`, run at boot), `OpenLocale()` reads locale prefs, 3.1 defaults (ColorMap, overscan, Preferences, Workbench/pointer colours), fonts/palette/pens applied as on 3.1; goldens `Prefs/gallery-prefs-{default,fontpal,sys}` (scenario keys `prefs:`, `keymaps: wb31`). Open: wbpattern and icon font (264), live prefs changes, pointer image drawing. | v0.11.27 |
| 237 | Fred Fish crash classes: of the 299 Phase 232 lxa-only crashes 9 remain (owned by 237b/238/240/255; `doc/sweeps/2026-10-09-fish-crashlist.md`). Fixed, each with a 3.1 probe: entry registers, any-a6 dos, signed OpenLibrary versions, exec I/O returns and scratch registers, `pr_ReturnAddr`, ParentDir at assign roots (v0.11.21-26); address 0 = 0 and a full vector table (`exec/lowmem`, `exec/vectors`), CreateNewProc runs only higher-priority children first (`dos/newprocrun`), `dl_UtilityBase`/`dl_IntuitionBase`, OpenLibrary from the current directory (`exec/libpath`), FPU reported and the coprocessor core completed with task-switch context (`exec/fpu`), CIA-A buttons (`exec/buttons`), WaitBlit/OwnBlitter keep registers (`graphics/blitregs`), custom gadgets via the MutualExclude hook (`intuition/customhook`), PRT: (`dos/prt`), SuperState/UserState (`exec/superstate`), DisplayAlert waits for a button, ViewAddress' ViewPort list (`intuition/viewaddress`), console unit font (`console/conunit`), input handlers keep the writer's registers (`input/handlerregs`), InitResident of any type (`exec/initresident`); harness: `LXA_PROGDIR_ASSIGNS=0`, WB 3.1 fonts, `LXA_REF_POOL`, bounded invalid-write logging. | v0.11.31 |
| 237b | Full Fred Fish mass re-run (`doc/sweeps/2026-10-10-fish-massrun.md`, first complete reference side: 9943 programs, instances 0-7): lxa-only crashes 299 -> 13, largest class 4 (gate < 5). Harness: lxa budget from program load + WAIT_EXIT margin, "running" = program not returned on both sides, reference retries, memory-dependent list. Fixed with 3.1 probes: VBR in fast RAM (`exec/superstate`, `exec/vectors`), misc.resource (`exec/miscres`), registers saved around foreign library/device vectors and InitSemaphore (`exec/initregs`, `exec/preserveregs`), GetCC from user mode (`exec/getcc`), unknown ILLEGAL = illegal instruction (`exec/illegal`), SPCmp/IEEE Tst condition codes (`math/cmpccr`), BltBitMap() call cost + byte-wise host blits (`graphics/blittime`), WaitForChar host SIGBUS. Residue owned by 237c/255. | v0.11.34 |
| 237c | Fred Fish residue (`doc/sweeps/2026-10-10-fish-residue.md`): lxa-only hangs and missing windows 194 -> 68, lxa-only crashes 13 -> 6 (largest class 2, was CHK 4). With 3.1 probes: overlaid executables and HUNK_NAME/DREL32/RELOC32SHORT/RELRELOC32 (`dos/overlay`, `dos/hunks`), dos results in D1 (`dos/retd1`), the DosList at boot with LockDosList/NextDosEntry/FindDosEntry, real FileLocks and a file system port (`dos/devlist`, `dos/lockfields`), disk.resource (`exec/diskres`), WBENCHSCREEN OpenScreen (`intuition/wbtype`), AllocTrap (`exec/alloctrap`), WaitPort/GetMsg(NULL) (`exec/waitport`, `exec/getmsgnull`), TextFit & co. keep A0 (`graphics/textregs`), Paula audio interrupt requests (`exec/audioirq`), BltClear pattern/words on the host (`graphics/bltclear`), D0 after PrintIText/DrawBorder/DrawImage (`intuition/drawd0`), disk libraries found by name after init (`exec/libinit`), OpenWindow ignores NewWindow.Screen for WBENCHSCREEN (`intuition/nwscreen`); DEVS: drawers of WB 3.1; commodities.library written as lxa's own complete implementation (7 probes; input.device timer events). Mass-run lxa side without the third-party LIBS: the reference lacks. Residue owned by 237d/251/255/262. | v0.11.64 |
| 237d | Fred Fish residue II and twin-runner timing (`doc/sweeps/2026-10-10-fish-residue2.md`): lxa-only hangs and missing windows 68 -> 32, lxa-only crash classes at most 1 program (was 2), `cluster2-exit` without ignore region (blink-safe lxaprobe `WAIT_PIXEL ... SNAP`). With 3.1 probes: Delay() tick rounding (`dos/delayticks`), file-operation times (`dos/iotime`) during which the task sleeps and others run, System() sleeping until its child ends, Execute() with one shell, internal Run (`dos/runload`), AllocMem() registers and flags (`exec/allocregs`, `exec/allocflags`), file and CON:/RAW: handler ports (`dos/filepkt`, `dos/conpkt`, `dos/nilread`), Info() volume node (`dos/infovol`), asynchronous System() through the shell (`dos/sysasync`), potgo.resource (`exec/potgores`), ReadArgs() defaults (`dos/readargsdef`), AllocRemember() with a NULL key (`intuition/remnull`), two floppy drives with trackdisk tasks and DF0:/DF1: nodes (`exec/tdunits`), RawDoFmt() registers (`exec/rdfregs`), SetTaskPri() byte (`exec/taskprilow`), shell variables of a command (`dos/procvar`). Mass runs: the reference's 12 s run time, its batches (fresh system directory per 25 programs) and names (`LXAREF:p/<id>/<name>`). Residue owned by 237e/240/251/255/256. | v0.11.77 |
| 237e | Fred Fish residue III (`doc/sweeps/2026-10-11-fish-residue3.md`): lxa-only hangs and missing windows 32 -> 14, lxa-only crash classes at most 1 program; the suite flakes found: a write to an unmapped address started the interactive debugger, which read the shared stdin (`tests/rdd/test_stdin.py`), and a second emulator run in one process inherited CPU registers, FPU state, host fds and host tables from the first. With 3.1 probes: RastPort blit times (`graphics/rptime`), the "Please insert volume" requester and AutoRequest() as BuildSysRequest() (`dos/volreq`), Lock(NULL) and Lock(":") (`dos/locknull`, `dos/lockcolon`), WA_PubScreenName NULL (`intuition/pubnull`), serial mn_Length (`exec/serlen`), ExNext() after the end (`dos/exnextend`), pr_WindowPtr 0 (`dos/winptr`), BltClear() registers (`graphics/bltclearcc`), fh_Port as the interactive flag and the CLI's standard handles (`dos/fhport`), DF0:/DF1: handlers (`dos/dfhandler`), DoIO() D0 to BeginIO and gameport standard commands (`exec/gpstd`), trackdisk status without a disk (`exec/tdstatus`). | v0.11.88 |
| 238 | Corpus app failures: every corpus app reaches its window, none `garbage`/`untested` (`doc/sweeps/2026-10-09-sweep.md`, compat 2 platinum / 15 gold / 19 silver, was 6 garbage + 5 untested). Scout, Oberon, ADPro, Asm-One, AQB, BTII, SIGMAth(2) (v0.11.30: memory handlers, pools, 2 MB chip + fast RAM, AROS colorwheel/gradientslider/tapedeck, scenario `stack:`/`writable:`); AmiBlitz3: Disable/Enable/Forbid/Permit and the semaphore calls preserve all registers (`exec/preserveregs`; relay traces record the caller's `ra`); asl screen-mode requester identical to 3.1 (full display database, Control menu, Mode Properties, all ASLSM tags; goldens + probes `asl/smalloc`, `graphics/modedb`); volume names: boot volume "System", RAM: = "Ram Disk" with T:/ENV: (`dos/volnames`), twin-runner SYS: laid out like the 3.1 partition; harness Workbench backdrop window `LXA_WB_WINDOW` (`intuition/wbwindow`, Fish ISAM no longer crashes); ExAll no longer overruns small buffers; lxaprobe `MENU` reaches sub-items. Residue owned by 244/258/264. | v0.11.32 |
| 244 | Corpus residue (`doc/sweeps/2026-10-10-sweep.md`): compat 2 platinum / 25 gold / 9 silver (was 15 gold / 19 silver), sweep tree-diff apps 19 -> 9. OpenWindow widens borders around GACT_*BORDER gadgets, GACT_BORDERSNIFF rules, AddGadget = AddGList (`intuition/bordersniff`; SIGMAth(2), BTII); LayoutMenusA moves items/sub-menus inside the screen and continues long menus in columns (`gadtools/menufit`; ADPro, MaxonBASIC, Scout); GT_Underscore underline IntuiTexts (`gadtools/underscore`); tag windows take the screen pens (`intuition/scrpens`; ReSource); "input.device"/"ramlib" system tasks (`exec/systasks`); IntuiTextLength/PrintIText use ITextFont (`intuition/itextfont`; FinalWriter); BuildSysRequest opens the Workbench before measuring, ownerless requesters are visitors (`intuition/reqfont`; ACE); fillrectclass (`intuition/fillrect`; reqtools/FontView); GetScreenData ignores the screen for WBENCHSCREEN, negative screen sizes fail (`intuition/screenzero`; GFA-BASIC); BOOL entry points return clean 32-bit D0 (`dos/boolret`; AmiBlitz3); scenarios: BTII waits for its menus, MaxonBASIC/ProWrite use WB 3.1 fonts; tracediff maps renamed app tasks. Residue owned by 237c/243/252/255/256 (`doc/sweeps/owners.yaml`). | v0.11.45 |
| 239 | BCPL programs: AROS m68k BCPL support ported (`src/rom/bcpl/`, `doc/third-party-code.md`); every command gets a2 = global vector, a5/a6 = BCPL call/return, a1 = BCPL stack (as 3.1, verified with `dos/entryregs`); ROM console segment for 1.3 Run/NewCLI; probe `dos/bcpl`. All six BCPL programs of the Fish corpus exit like on 3.1. Remaining BCPL stubs (coroutines, longjump, requesters) are in the stub inventory. | v0.11.27 |
| 240 | Machine identity of the A4000/040 reference: Musashi 68040 with AFF_68040/FPU40, CACR/VBR as after boot, CINV/CPUSH, FPU starting in its null state (FSAVE frames as a 68040, `exec/fpu`; SIGMAth2 fine), lxa's own `68040.library` open from boot (`exec/machine` field dump); AGA GfxBase/ChipRevBits/MonitorInfo/View (`graphics/mntrdb`, `graphics/modedb` incl. the 24-bit palette); interleaved bitmaps (AllocBitMap, Workbench, SA_Interleaved/SA_LikeWorkbench, `graphics/bmattr`); 256-colour screens sharing pens as on 3.1 (`graphics/rgb32`); the memory map (2 MB chip, 8 MB fast at $07800000, 16 MB Zorro III, MemHeaders in their regions; programs and stacks above the ROM). GoldED Recover timing disproved (the reference is slower: a fixed ReadEClock-timed loop takes 4.3-6.3 s there, 0.7-0.8 s on lxa). Residue owned by 255 (Ramsey/Gary), 256 (ShowSelected, screen RastPort), 264 (DOpus status line), 275 (MMU). | v0.11.97 |
| 241 | RTG display: with `--rtg`/`LXA_RTG=1`/`lxa_config_t.rtg` the display database lists the 57 uaegfx modes of the `rtg` profile after the native ones (DisplayInfo/DimensionInfo/MonitorInfo/NameInfo, MonitorList, BestModeIDA; `rtg/modes`); chunky RTG bitmaps (Picasso96 layout, pad tag + host descriptor) for AllocBitMap with an RTG friend or BMF_SPECIALFMT, rendered by the host (`src/lxa/lxa_rtg.c`); screens of RTG modes open at their depth and `display_update_rtg()` shows them (`rtg_gtest`); layers keep backing store in the screen format, backfill pen 0 in the ColorMap colour, ClipBlit reads obscured SMART_REFRESH parts from backing store (`rtg/rtglayers`). Residue: Phase 246. | v0.12.6 |
| 242 | `Picasso96API.library` (v2) and `cybergraphics.library` (v41) as lxa's own disk libraries (`src/rom/lxa_p96.c`, `lxa_cgx.c`, shared `lxa_rtglib.c`; open only with RTG): bitmaps, locks, pixel arrays in every RGBFTYPE/RECTFMT, TrueColorData, RectFill/WritePixel/ReadPixel with the reference's CLUT/planar semantics, mode lists and BestModeID, screens (p96OpenScreenTagList), PIP (none on uaegfx), board data, CGX mode queries, GetCyberMapAttr, LockBitMapTagList, DoCDrawMethod, Fill/Invert/Move/ScalePixelArray; probes `rtg/p96lib`, `rtg/p96modes`, `rtg/p96pixels`, `rtg/p96screen`, `rtg/cgx` from the `rtg` reference. Requesters (asl-based) and undocumented colours: Phase 246. | v0.12.4 |
| 243 | RTG apps and the `rtg` Workbench: OpenWorkBench takes the screenmode prefs (an RTG Workbench is HIRES, has View offsets 0, GfxBase MaxDisplayRow/Column of the board, a DisplayClip of the prefs mode; probe `rtg/wbscreen`); SA_LikeWorkbench copies the prefs mode/size/depth; the screen bar is a layer in front of backdrop windows, ShowTitle moves it, window MouseX/Y follow the pointer (`intuition/showtitle`, `mousepos`); GetDisplayInfoData prefers the handle over the ID; RDD indexed snapshots read RTG bitmaps. FinalWriter reaches its editor on the 800x600 Workbench (`FinalWriterRtgTest.AcceptDialogOpensEditorWindow` replaces the DISABLED test; swshell.library centres dialogs in the DisplayClip); goldens ppaint-rtg, dpaintv-rtg (uaegfx modes in Screen Format), finalwriter-rtg, prowrite-rtg (Wordsworth/Amiga Writer are not in the corpus) and 19 `gallery-rtg-*`; residue owned by 246/256. | v0.12.11 |
| 246 | Picasso96 / CyberGraphX residue (M4 complete): p96BestModeIDTagList equals all reference queries (`rtg/p96best`); undocumented colours (BMF_CLEAR, CLUT arrays via the board's default table, ReadPixelArray from CLUT/R5G6B5PC, ScalePixelArray, R5G5B5 alpha bit; `rtg/p96pixels`, `rtg/cgx`; CLUT RGB reads stay out of the probes because 3.1 returns undefined memory); only the front RTG screen is shown (VP_HIDE, Flags 0x2000, DHeight 0 until first in front; `rtg/screenorder`), RTG Modes = ID low word \| SPRITES; GetColorMap's default pens 32–255 and SA_LikeWorkbench ⇒ SA_FullPalette (`rtg/colormap`); GadTools lays out menus by SCREENHIRES on RTG screens; p96RequestModeIDTagList/CModeRequestTagList open the board's own GadTools requester (goldens `RtgReq/gallery-rtg-p96req`, `-cgxreq`, `-p96reqtags`, window and pixels equal to 3.1). Residue owned by 256. | v0.12.54 |
| 245 | AROS code replaced by lxa's own (licensing: AROS is a reference only): BCPL support (`doc/bcpl.md`) and colorwheel/gradientslider/tapedeck gadget classes (`doc/gadget-classes.md`) rewritten, both APL LICENSE files and third-party rows gone; audit of every "based on AROS" site (`doc/aros-audit.md`): 10 rewritten (area vector collection, AddFont/RemFont, FontExtent, InitBitMap, DrawBorder, DoubleClick, MakeFunctions + dead `__AROS_*` macros, ReleaseSemaphore hand-over, Exception, WaitIO), 13 comments reworded to cite NDK/RKRM/3.1, 2 interface facts kept (`LA_*` tag values, SetIPrefs codes). Suite and `suite-ref --lxa-check` (338 programs) green. | v0.11.62 |
| 250 | rexxsyslib.library + ARexx: rexxsyslib as lxa's own disk library (RexxMsg and argstring functions, Lock/UnlockRexxBase, the `rl_*` base fields and lists as on 3.1; probe `rexx/syslib`); Regina REXX 3.9.6 (LGPL, `src/regina/`, `README.lxa`) vendored as the ARexx interpreter `SYS:System/ARexx` with an ARexx personality (ARexx error numbers/texts, the 1.15 built-in set, Library List and function hosts, clip list, RC/FAILAT/RESULT, PARSE SOURCE, REXX: search, HI/TS/TE); `SYS:System/RexxMast` (the REXX port, one interpreter process per program from a pool of restored seglists) and `SYS:Rexxc` (RX, RXC, RXSET, RXLIB, HI, TS, TE, TCO, TCC, WaitForPort); `REXX:` assign; dos.library `dl_TimeReq`; LoadSeg reads reloc tables in blocks; probe `rexx/rexxmast` (results, builtins, conditions, error texts, host commands, function hosts, clips, script files, `rx` to a program's port) equal to 3.1. | v0.13.0 |
| 251 | commodities.library + input.device task: input.device runs its handler chain in its own task (priority 20), woken by the level-3 interrupt only when there is work (input, IntuiTick, IECLASS_TIMER), and IND_WRITEEVENT is processed there (probe `input/handlertask`: handlers and custom objects may AllocMem, custom objects run with interrupts enabled); Intuition honours handlers that swallow mouse buttons and moves (golden `InputSwallow/interactive-input_swallow`); commodities' reserved vectors (-24, -108, five trailing slots) are one `moveq #0,d0` routine as on 3.1 (probe `commodities/reserved`); CXCMD_LIST_CHG to Exchange on CxBroker, broker ActivateCxObj and deletion, BrokerCommand(NULL) to the broker "Exchange" (probe `commodities/listchg`); GfxBase->copinit is 3.1's 192-byte table (probe `graphics/copinit`; Fish KCommodity scanned it from NULL inside Forbid and hung); a GadTools cycle gadget posts one GADGETUP per click; gadget ghosting is aligned to the screen bitmap; an interrupt that cannot reschedule (Forbid, supervisor code) sets SFF_SAR for Permit()/Enable() (probe `exec/systasks`); scenario option `wb31: true` (`WB31:` = the Workbench 3.1 partition on both sides). Gate: WB 3.1 Exchange lists, hides/shows, disables/enables and removes a broker (golden `ExchangeGate/exchange-gate`, identical to 3.1). | v0.13.1 |
| 252 | BOOPSI class completeness: itexticlass, frbuttonclass, groupgclass, pointerclass and a complete sysiclass; buttongclass/propgclass objects as 3.1's GTYP_CUSTOMGADGETs (probes `intuition/gclassnew`, `iclassnew`, `btnrender`); Intuition drives custom gadgets with GM_HITTEST/GM_GOACTIVE/GM_HANDLEINPUT incl. timer events (goldens `CustGadInput`, `GadClassInput`: colorwheel/gradientslider/tapedeck events as on 3.1); ObtainGIRPort hands out a RastPort copy (Typeface's preview window keeps its font); system requesters with frbuttonclass buttons on the caller's IntuiTexts plus 3.1's trailing gadget whose image draws the body (probe `intuition/sysreq`); old-look window images and pens, title position per resolution (`intuition/wintitle`), sysiclass images scaled to the screen font: MENUCHECK/AMIGAKEY (`sysiscaled`) and window/screen gadgets stretched to IA_Height by row maps from the reference (`sysiheight`, `tools/rdd/sysitable.py`). Gallery goldens screen-lores/menus-old/menus-topaz11/prefs-fontpal/Typeface at 0 pixels; residue (colorwheel hue precision, one old-look size-gadget column) to Phase 259, the MaxonCPP about window size to 253. | v0.14.0 |
| 280 | Workflow harness (RDD): a snapshot's `files` compares what an app saved (ignored bytes need a reason; known differences are listed per file in the golden); `restart` and `app.seed` on both backends (`tests/scenarios/workflows/restart-selftest.yaml`); run output is deleted only where the runner made it; ratings state their coverage (`startup` or `workflow`, top-level `workflow_ratings`), and a drop is a lower rating at the same coverage or lost workflow coverage. No ROM or host code changed. | v0.14.1 |
| 281 | KickPascal pilot: KickPascal's full workflow (type, compile, fix, run, save, restart, reload; a source saved on 3.1 loads) is identical to 3.1 with equal files (7 workflow goldens) and rated Gold; the user approved an evening in it. Console and scrolling fidelity, host keyboard and mouse with 3.1's codes, knob dragging, screen depth gadgets, sub-menus, windows held on their screen, SPMul()/SPDiv() and the CIA key register as on 3.1; `lxa --screen` and `rdd play`; asl, commodities, iffparse and locale are disk libraries loaded by `ramlib` with 3.1's library life cycle. | v0.15.0 |
