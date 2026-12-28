# How livewall is designed

This page is the thinking behind livewall: what kind of program it is, the rules its design follows, how we look for speed, and how a new idea becomes a feature. Each rule says where it comes from and what it means here. When a change is being planned, check it against this page first.

Written 2026-12-06 from the sources at the end.

## 1. What kind of program livewall is

Alan Cooper (*About Face*) sorts programs by their "posture", meaning how they sit with the user:

- a **sovereign** program fills the screen and holds your attention for hours (an editor, a browser);
- a **transient** program comes up for one job and goes away (a volume slider, a file picker);
- a **daemonic** program works quietly in the background and needs no attention at all (a print spooler, a sync service).

livewall is two of these:

- **The engine is daemonic.** It should be invisible except for the wallpaper itself. It should never ask for attention unless something truly needs the user, and then only once.
- **The Settings window is transient.** People open it, change one thing and close it. So it must open fast, show the state at a glance, keep every choice without a Save button, and get out of the way.

Most of the rules below follow from these two facts.

## 2. Considerate software

Cooper also lists what makes software "polite". The ones that matter most here:

| Trait | What it means in livewall |
|---|---|
| Doesn't bother you with its own problems | A wallpaper that fails falls back to a built-in one and says so quietly in the status line, not in a dialog. A device loss is recovered without telling anyone. |
| Remembers | Every choice is kept in `config.ini` the moment it is made. Nothing is asked twice. |
| Anticipates | It pauses when a window covers the desktop, on battery, while a chosen app is in use, and when the screen is off, without being told each time. |
| Deferential | Windows' own settings are borrowed, not taken: the user's wallpaper, the grace period and the lock screen picture are saved first and put back on Exit or uninstall. |
| Takes responsibility | When it can't do something (a scene wallpaper, a blocked web page), it says why in plain words. |
| Self-confident | It doesn't ask "Are you sure?" for things that can be undone. It asks only before things that can't. |

## 3. Rules for the Settings window

### Norman's principles (*The Design of Everyday Things*)

- **Signifiers:** anything that can be clicked must look clickable. A dimmed control must look dimmed. (Example: "The list is full" is drawn as a plain button, not a dimmed main button.)
- **Feedback:** every action shows its result at once: the selected card, the status badge, the frame counter.
- **Mapping:** controls sit next to what they change. The Lock screen tab changes only the lock screen.
- **Constraints:** make the wrong thing impossible rather than warning about it. (Example: Add app greys out apps already in the list.)
- **Conceptual model:** the user should be able to guess how it works. Here the model is "click a wallpaper to use it". Panels that change what a click does (Change wallpaper, where a click adds a wallpaper to the list) must say so on screen and mark the cards visibly.

### Nielsen's ten usability heuristics

1. **Show what is happening:** the status badge (Running, Paused while covered…) and the memory line at the bottom.
2. **Use the user's words, not ours:** "Pause when covered", not "occlusion detection". See also the plain-words rule for all text.
3. **Control and a way out:** Back in every panel, Escape closes the window. Removing a wallpaper can be undone (Undo in the status bar, Ctrl+Z).
4. **Consistency with Windows:** dark/light theme, accent colour, Windows' own file dialogs and menus.
5. **Prevent errors:** files that can't be shown are refused when added, with the reason, not when they fail later.
6. **Recognition over recall:** thumbnails, not file names; lists of open apps, not typing an exe name.
7. **Shortcuts for experienced users:** Ctrl+Alt+L, the tray menu, the command line, and keyboard use of Settings (Tab, arrows, Enter, Esc, Ctrl+Tab).
8. **Show only what matters:** rarely used options live one level down (Playback rules, Pause for apps, Change wallpaper, App settings behind the gear). This is *progressive disclosure*: it works only if the hidden options have good defaults.
9. **Errors in plain words, with a way forward:** say what went wrong and what to do.
10. **Help where it's needed:** a short sentence at the top of each panel, the README for the rest.

### Accessibility

Microsoft's accessibility checklist for Windows apps asks for: full keyboard use, a name for every control that a screen reader can read, text contrast of at least 4.5:1, a usable layout in high-contrast themes, information that doesn't depend on colour alone, and correct behaviour with larger text.

livewall's Settings window draws its own controls with Direct2D, so Windows can't see them as controls. That is fine for looks and size, but it means accessibility has to be built in by hand: a UI Automation provider (`WM_GETOBJECT` → `IRawElementProviderSimple` / fragment providers; Microsoft has a Direct2D sample for this) and a keyboard focus model. See section 7.

## 4. Rules for speed and lightness

### The promise

The README promises numbers, so they are the budget every change is held to:

- about 3 MB of memory while an animated wallpaper plays;
- about 0.1% of the processor;
- no graphics work at all while the desktop is covered;
- 0.3 MB once paused for a while;
- nothing at all for a still picture, which Windows shows itself.

Our own wallpapers have a memory limit (2026-12-25): **3 MB** for a shader and **60 MB** for a web page in `examples/`, browser included, once settled. `tools\memcheck.ps1` measures them all in about two minutes and ends with an error when one is over. Run it for a wallpaper that is new or changed (`-Only <name>`), and for all of them when the engine's or the web helper's memory use may have changed. A wallpaper that is over is made lighter; the limit isn't raised to fit it.

A change that breaks one of these needs a very good reason and a README update.

### Measure first, and measure the right thing

- Knuth's famous line about premature optimization comes with the other half: don't pass up the critical few percent. He also warned that programmers' guesses about where the time goes are usually wrong, so measure.
- Brendan Gregg warns against the "streetlight" habit: running whatever tool is at hand and looking only where it shines. Start from a question ("why does a paused engine still use 2 MB?"), then pick the tool that answers it.
- `tools\measure.ps1` exists for this. A speed change goes in with before-and-after numbers in FINDINGS.md, or it doesn't go in.

### Waste first

Casey Muratori calls *waste* (work the program didn't need to do at all) the biggest cause of slowness. Cutting waste usually beats making the remaining work faster. In order of preference:

1. **Don't do it at all.** A still picture is handed to Windows, so livewall draws nothing.
2. **Do it only when it can be seen.** All the pausing rules.
3. **Do it less often.** Frame cap, 500 ms checks with coalescing, the version check every few hours.
4. **Do it once and keep the result.** Thumbnails, the exe name of the front window looked up only when the window changes.
5. **Do it cheaper.** Hardware video decoding, a wallpaper that works out less for the same picture. Never a lower resolution or fewer frames than the user set.
6. **Do it somewhere else.** Web pages, videos and picture decoding run in separate helper processes, and everything with a window (Settings, the add dialog) is its own short-lived process, so none of it weighs on the engine.

### How new optimizations are found

Old measurements tell you where the program is now. They don't tell you what is possible. New ideas come from asking questions in this order:

1. **What is the least work this job could ever need?** This is the "speed of light" of the job. A still wallpaper needs zero frames. A paused one needs zero memory beyond what Windows keeps for any window. Compare that floor with what is measured: the gap is where the next idea is.
2. **Must this be done at all?** Question the requirement, not just the code. "Show a picture" turned into "let Windows show it".
3. **Who else has already solved this?** Games (frame pacing, resolution scaling), video players (hardware decoding, dropping frames), phone wallpapers (they stop when the screen is off). Borrow, then measure.
4. **What does the hardware or the operating system offer?** Windows asks background programs to be event-driven instead of polling, to let timers be grouped (timer coalescing), and to mark background work as low priority (EcoQoS). livewall already does all three. A new Windows feature is a new chance.
5. **What surprised us in a measurement?** A number that doesn't match the estimate is the best lead there is.
6. **What does it cost the user?** Quality is part of the budget. Half-resolution web pages were tried, found blurry and removed: speed never buys a worse picture.

An idea from these questions is only a guess until it is measured on this kind of hardware. It goes into FINDINGS.md as a guess with a plan to measure it. It is suggested as a change only once the numbers back it.

## 5. What a complete program should have

ISO/IEC 25010 lists what "quality" means for software. Using its headings as a checklist:

| Quality | Where livewall stands |
|---|---|
| Does the job (functional suitability) | Shaders, videos, GIFs, pictures, web pages, imports, a wallpaper per screen, lock screen, rotation. |
| Speed and lightness (performance efficiency) | The core promise; measured and recorded. |
| Plays well with others (compatibility) | Lives inside Explorer's desktop; restores Windows' settings; pauses for games and chosen apps. |
| Easy to use (usability) | Good for mouse, keyboard and screen-reader users (heard with Narrator on 2026-12-22). Follows high contrast themes and Windows' text size (section 7). |
| Keeps working (reliability) | Recovers from Explorer restarts, GPU loss and failed files. If a part of livewall itself stops, it saves a report, starts the wallpaper again and tells the user once, who can send the report (section 7). |
| Safe (security) | Never runs a wallpaper's programs; videos and web pages are sandboxed; signed gallery. Not code-signed yet (refused for now). |
| Easy to change (maintainability) | Small C files, one config file, docs kept current. |
| Runs elsewhere (portability) | Windows 10/11; Linux with the same Settings window (2026-12-22); macOS and Android planned. |

## 6. How a new feature is decided

1. **Start from a real need:** an issue, the user's own use, or a gap in this page.
2. **Look at how others did it first** (Wallpaper Engine, Lively, Windows itself) and note what users complain about there.
3. **Check the posture:** does it make the engine need attention? Does it make Settings slower to use for the common job? If so, rethink it.
4. **Check the budget:** what does it cost the engine while the wallpaper plays, and while it's paused? Work that costs anything goes in Settings or a short-lived helper process, not the engine.
5. **Design with sections 2 and 3:** status shown, plain words, a way back, good defaults, advanced parts one level down.
6. **Test it on a test copy**, never on the user's own setup, and look at the pictures.
7. **Write it down:** STATUS.md (what was checked and what wasn't), README for users, FINDINGS for anything learned.
8. **Release it**, then close the issue as completed with a short note. A commit message with `Fixes #N` closes it by itself when it reaches GitHub.

## 7. Gaps found while writing this (2026-12-06)

Checked against the code, not guessed:

- ~~**Keyboard:** Settings handles only Escape. There is no Tab focus, so nothing can be reached or changed without a mouse.~~ Done 2026-12-06: Tab focus, arrow keys, a focus ring (see STATUS.md).
- ~~**Screen readers:** there is no UI Automation provider (no `WM_GETOBJECT` handling), so Narrator can't see any control in Settings.~~ Done 2026-12-06: every control has a name, a role and its state (see STATUS.md).
- ~~**High contrast and larger text:** Settings doesn't read the high-contrast setting or Windows' text size.~~ Done 2026-12-06: Windows' own colors in high contrast; the window grows with the text size, as far as it fits the screen (see STATUS.md).
- ~~**Undo:** the ✕ on a wallpaper removes it from the library at once, with no undo.~~ Done 2026-12-06: Undo in the status bar and Ctrl+Z, until the next change.
- ~~**Version:** Settings doesn't show which version is running; only Windows' Installed apps list and the file's properties do.~~ Done 2026-12-06: the status bar shows it, as a link to that version's release notes.
- ~~**Crashes:** a crash of the engine leaves only the log behind; nothing tells the user or records where it happened.~~ Done 2026-12-06: a report and a dump in `crashes\`, the wallpaper started again, one notification, and **Report it** in Settings (see STATUS.md).
- **Language:** all text is in English, written in the code rather than in a separate table.

These are candidates, not plans. Each one still goes through section 6.

## Sources

- Alan Cooper, Robert Reimann, David Cronin, *About Face* (application posture): [Application posture](https://en.wikipedia.org/wiki/Application_posture), [Sovereign vs. Transient vs. Daemonic](https://uxdesign.cc/product-posture-sovereign-vs-transient-vs-daemonic-8ecc1f7e6a18)
- Alan Cooper, *The Inmates Are Running the Asylum* (polite software): [The 14 characteristics of polite software](https://www.uxmatters.com/mt/archives/2017/06/the-14-characteristics-of-polite-software-part-1.php), [Making Considerate Software](https://blog.codinghorror.com/making-considerate-software/)
- Don Norman, *The Design of Everyday Things*: [summary](https://en.wikipedia.org/wiki/The_Design_of_Everyday_Things), [Design principles (course slides)](https://www.lri.fr/~mbl/FundHCI/slides/FundHCI1-7-DesignPrinciples.pdf)
- Jakob Nielsen: [10 Usability Heuristics](https://www.nngroup.com/articles/ten-usability-heuristics/), [Progressive Disclosure](https://www.nngroup.com/articles/progressive-disclosure/)
- Microsoft: [Accessibility checklist](https://learn.microsoft.com/en-us/windows/apps/design/accessibility/accessibility-checklist), [UI Automation providers](https://learn.microsoft.com/en-us/windows/win32/winauto/uiauto-providersoverview), [UI Automation samples](https://learn.microsoft.com/en-us/windows/win32/winauto/samples-entry), [Notification area guidelines](https://learn.microsoft.com/en-us/windows/win32/uxguide/winenv-notification), [Introducing EcoQoS](https://devblogs.microsoft.com/performance-diagnostics/introducing-ecoqos/), [About power management](https://learn.microsoft.com/en-us/windows/win32/power/about-power-management)
- Donald Knuth, "Structured Programming with go to Statements" (1974): [PDF](https://www.gwern.net/doc/cs/algorithm/1974-knuth.pdf), [a re-reading](https://probablydance.com/2025/06/19/revisiting-knuths-premature-optimization-paper/)
- Brendan Gregg: [Performance Analysis Methodology](https://www.brendangregg.com/methodology.html), [Thinking Methodically about Performance](https://queue.acm.org/detail.cfm?id=2413037)
- Casey Muratori: [Waste](https://www.computerenhance.com/p/waste)
- ISO/IEC 25010:2023: [ISO catalogue](https://www.iso.org/standard/78176.html)
- Other wallpaper apps: [Wallpaper Engine application rules](https://help.wallpaperengine.io/en/functionality/applicationrules.html), [Lively](https://github.com/rocksdanister/lively), [Lively performance wiki](https://github.com/rocksdanister/lively/wiki/Performance)
