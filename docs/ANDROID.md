# livewall on Android: the plan

Written 2026-12-23. **Steps 1 to 3 are built (2026-12-23) and work on a virtual phone; no real phone has run them yet.** Step 4 is prepared: GitHub's build is written but has not run yet, and it waits for the signing key and someone with a phone.

## What it is for

The same promise as on Windows and Linux: a free live wallpaper that costs almost nothing, for people who also want it on their phone. Android has live wallpapers built in, so the app draws and the system does the rest: showing it behind the icons, on the lock screen, and stopping it when nobody sees it.

**First version:** the six animated wallpapers, the user's own videos, GIFs and pictures, speed, brightness, frame limit and battery rules.

**Not in the first version:** web pages and Wallpaper Engine scenes. A wallpaper gets a bare surface to draw on, and a web page can't simply be put there. It needs a trial of its own and a measured battery cost first.

**It would have failed if** it drained a phone's battery, asked for permissions it doesn't need, or became a second copy of livewall that has to be fixed separately.

## Three ways to build it

| Way | For | Against |
|---|---|---|
| **A. A thin app in Java (planned in Kotlin; Java needs no added library) over the C code Linux already uses (recommended)** | `linux/gl.c` (shaders, custom shader translation, half resolution, fades) and `linux/config.c` are written for OpenGL ES 2.0 and POSIX, which Android has. A fix there reaches both. Small app. | A bridge between Java and C (JNI). |
| B. Everything in Kotlin | One language. | The shader loader, translation and settings are written a second time and drift apart. |
| C. A game engine or Flutter | Quick screens. | Tens of megabytes, more memory, and still Kotlin for the wallpaper itself. Against "costs almost nothing". |

## How it works (way A)

```
android/
  app/src/main/java/…   LiveWallpaper (WallpaperService): surface, visibility, touch
                        MainActivity: the app's window, a process of its own (:app)
                        SettingsActivity, ChangeActivity, GalleryActivity: the settings, change by itself, the community; same process as the window
                        Cards, Rows: the wallpaper cards and the settings rows those screens share
                        Gallery: the gallery's list, signature and downloads (the rules of linux/gallery.c)
                        Media, Video: the user's files, shown by the wallpaper; Files: reading them
                        Native: the calls into engine.c
  app/src/debug/        TestPictures: saves each wallpaper as a PNG, to compare with Linux
  app/src/main/cpp/     engine.c (drawing thread, frame timing), CMakeLists.txt: builds linux/gl.c, linux/config.c and shaders/glsl in place
```

- **Drawing:** one thread and one OpenGL context for all surfaces (home, lock, preview), EGL and OpenGL ES 2.0, the same `Frame` values as Linux. Nothing is drawn while the wallpaper isn't visible (`onVisibilityChanged`; Android's documentation asks for exactly this).
- **Videos:** the phone's own video hardware (`MediaCodec`), straight to the surface, without the graphics chip, when brightness is 100 % and the video fills or stretches. Dimmed, shown whole, or filling with a stored rotation, it goes through the engine. Only the picture is decoded, never the sound. The decoder is given back after 10 seconds out of sight and goes on at the same place.
- **Pictures and GIFs:** Android's `ImageDecoder`.
- **Files:** chosen in the system's picker, which gives access to that one file. No storage permission.
- **Shaders and gallery wallpapers:** copied into the app's own folder (`shaders/`, `gallery/`), as the engine reads them by path and ending. A shader is compiled before it is added; if it fails, the user sees why, with the line. Removing one deletes the copy.
- **Internet:** used only while the Community screen is open.
- **Fade between wallpapers:** the code Linux uses (`gl.c`). The old frame is kept on the graphics chip until the new wallpaper has drawn.
- **Settings:** the same `config.ini` and keys, in the app's own folder. It stays the single source of truth.
- **Choosing a wallpaper:** the app opens Android's own preview and the user confirms there, once. An app can't set a live wallpaper by itself. Later changes inside livewall need no new confirmation.
- **The look:** Android's own controls and colors, light and dark, large text and TalkBack. Not a copy of the Windows window.
- **Versions:** Android 9 and newer (`ImageDecoder` starts there), target API 36, which Google Play asks for since 2026-08-31. 64-bit and 32-bit ARM, and x86-64 for the emulator. 16 KB memory pages, which Google Play also asks for.

## What each feature becomes

| Windows and Linux | Android |
|---|---|
| Pause when covered, pause for apps | Not needed: Android says when the wallpaper is visible |
| Pause on battery | Pause while Battery Saver is on (on by default) |
| Mouse in Ripples and Glow Grid | Touch |
| Lock screen | Chosen in Android's preview, where the phone offers it; Android 14 and newer can tell livewall which screen it draws |
| Change wallpaper by itself | The same list and times, checked when the wallpaper comes into view and while it is seen, so nothing wakes the phone. "Each sign-in" becomes "Start of the phone" |
| A wallpaper per screen, tray icon, start with Windows | Not needed |

## Steps, each one tested before the next

1. **It runs (done 2026-12-23):** the five animated wallpapers as a real live wallpaper, chosen in a plain list. Compared picture by picture with `livewall -snapshot` on Linux.
2. **Useful every day (done 2026-12-23):** speed, brightness, frame limit, resolution, fit, Battery Saver; videos, GIFs and pictures.
3. **Level with the desktop (done 2026-12-23):** change by itself, own shaders, the community gallery with the same signature check (this adds the internet permission).
4. **Beta (prepared 2026-12-23):** GitHub builds the app and adds it to the release; someone with a real phone tries it first ([the tester's guide](ANDROID_GUIDE.md)).

After that, decide on web pages and scenes from measurements.

## Step 1: results (2026-12-23, virtual phone, Android 16, 1080×2400; this PC's graphics)

| | |
|---|---|
| Pictures against Linux | at most 1 of 255 off in four wallpapers; Night Sky has the same mean difference, with single star pixels up to 73 of 255 off |
| Frames a second at limit 30 | 30, 29.5 and 28.7 on a quiet phone (Glow Grid, Aurora, Dunes); release build 29.2 (Glow Grid) |
| Processor while shown | 3 to 5 % of one core |
| While hidden or with the screen off | nothing drawn, the drawing thread never wakes |
| Memory of the wallpaper | about 17 MB in the release build (5 of them swapped out), 33 MB in the debug build |
| App size | 0.6 MB, all three processor types |
| Opening the app from nothing | 0.85 to 1.2 s; the phone's own Clock took 1.2 to 1.9 s, Settings 1.4 to 2.0 s |

Also checked: touch, light and dark, sideways, a restart of the phone, Android's preview, and the release build.

**Not checked:** a real phone (battery, heat, smoothness, other graphics chips), ARM, Android 9 to 14, different wallpapers' surfaces on home and lock screen at once. (TalkBack, large text, a tablet's size and Android 15: see "Checked later".)

## Step 2: results (2026-12-23, the same virtual phone)

| | |
|---|---|
| Video, 1080×1920 at 30, straight to the surface | 33.3 ms a frame, none late, also where it starts over; about 5 % of one core in our process |
| The same at brightness 50 % (through the engine) | 33.3 ms, none late; about 10 % of one core |
| Frame limit | a 60 frames a second video: 17.1 ms at limit 60, 33.9 at 30; a 30 one: 66.7 at limit 15 |
| GIF, 10 frames a second | about 3 % of one core |
| Picture, hidden, screen off, Battery Saver | the drawing thread never wakes |
| Memory of the wallpaper with a video | 17 MB in the release build, 36 to 47 MB in the debug build |
| Switching 78 times in a row | open files and threads stay the same (255, 35) |

The frame times and processor use of videos are with this PC's graphics; a real phone's video chip is another matter.

Also checked: adding six files at once, a damaged file (refused with a message), a file that is gone (Aurora is shown, and the file is tried again for about a minute and each time the wallpaper comes into view), a restart of the phone with a video, removing the wallpaper in use, a video with a stored rotation, all three fits, light and dark, sideways, screen off and on, the wallpaper's process ending, and the release build from a first start.

**Not checked:** everything listed under step 1, and also HDR video and files from cloud storage. (Other formats and very large files: see "Checked later".) The virtual phone's own faults are in [FINDINGS.md](FINDINGS.md).

## Step 3: results (2026-12-23, virtual phone, drawn by the processor, as the emulator is steadier that way)

| | |
|---|---|
| Fade, animated wallpaper to picture, to GIF and back | about half a second, no black frame |
| Change by itself | due while hidden: changes when the wallpaper appears; due while seen: after 61 s at a wait of 1 minute; "Start of the phone": once; a missing file: skipped after about a minute |
| Own shaders | `examples/plasma.hlsl` and `.glsl` work; a broken one is refused with "line 3: 'wobble' : undeclared identifier" |
| Gallery against the real site | list, pictures, download, use |
| Gallery against forgeries | 13 altered lists, a list older than the last accepted one, a file with the wrong hash: all refused, nothing kept |
| 64 changes in a row | open files the same (127), threads 21 to 22, memory 37.6 MB after 32 and after 64 (debug build) |
| Hidden for 8 s | the whole wallpaper process woke once |
| Release build | 0.7 MB; 21 MB of memory with a gallery wallpaper |

Also checked: the gallery without internet, and again after it is back; removing the gallery wallpaper in use (Aurora follows, the file is deleted); Settings and the change screen in dark mode.

**Not checked:** everything listed under steps 1 and 2; gallery videos, GIFs and pictures (it has only shaders today); random order; a full list of 32; a file app that gives shaders an unusual type, which Android's picker may then grey out.

**Gaps against the desktop:**

- A video that goes straight to the screen starts and ends with a cut, not a fade: livewall never has its frames. Dimmed videos fade.
- If the user replaces a file with a new one of the same name, Android takes back livewall's access, and it must be added again.
- No songs, web pages or scenes, and no dropping of zips or folders.

## Step 4: what is there (2026-12-23)

- `.github/workflows/build.yml`, job `android`: builds, stops if the app grows past 800 KB or asks for a new permission, signs it in a step of its own, and hands it to the release with what is needed to read crash reports.
- **Settings → Report a problem** (`Report.java`): a filled-in issue on GitHub with the phone, the versions, when livewall last crashed and where. It names no files, and the user sends it themselves.
- Tried here: the build, the checks, signing with a throwaway key, a wrong password (stops), a fresh install of the signed app, a crash of the wallpaper (livewall stays the wallpaper) and of the window (in the report), and an update signed with another key (Android refuses it).
- The job on GitHub works, signing included (2026-12-23). **Not checked:** the filled-in page in a phone's browser; reading a report of a crash in the C code; and everything only a real phone can show.
- **Gap:** the app doesn't say when there is a new version.

**For the Play Store (2026-12-23):** in the Community screen, press and hold a wallpaper to report and hide it, or to hide everything by its author (kept in `gallery/hidden.txt`; *Show hidden wallpapers again* undoes it). Settings has a link to the [privacy page](PRIVACY.md). On the virtual phone: reporting opened the browser and hid the wallpaper, hiding the author emptied the list, and showing them again brought both back. The bundle was signed with a throwaway key; a wrong password makes no file. Not checked: the filled-in report page itself, TalkBack in the new menu, a bundle signed with the real key.

Build: `android\gradlew assembleDebug` (or `assembleRelease`, unsigned) in `android/`. The version comes from `src/version.h`.

## Checked later (2026-12-23, virtual phones, debug build)

- **Text at 200 %:** the title "livewall" broke in two; it now shrinks to stay on one line. Everything else fits or wraps.
- **A tablet's size (2560×1600, sideways):** all four screens work. Rows go across the whole width.
- **Very large files:** a 108 megapixel picture (35 MB of memory), a 2000×2000 GIF (88 MB, 15 frames a second), a 4K HEVC video at 60 (33.3 ms at limit 30; 47 MB), VP9.
- **Files that can't be used:** the message only said "this file", also when eight were picked. Now it has a line for each, with its name and whether it is damaged or this phone can't play its kind.
- **HDR10 video:** refused, as the virtual phones have no decoder for it. Playing one needs a real phone.
- **Android 15:** first start, setting the wallpaper, the community, the same large files; with the screen off no processor time at all. VP9 took 38 ms a frame there instead of 33, on a phone that had just started.

**With TalkBack 16 on Android 16 (2026-12-23):** all four screens and the menu for pressing and holding were gone through by its gestures, reading what it spoke from its log. Every control is reached and named. Fixed:
- The chosen wallpaper wasn't announced; now "selected", also right after choosing.
- The drop-down lists never said their value ("Frames per second, at most, drop down list"); now they do.
- The sliders were read three times, and Speed at 100 % would have been read as 43 % (how far along the slider is). Now once, with the value shown.
- Pressing and holding was offered on the built-in wallpapers, where it does nothing; on the others it now says what it does.

Not checked: TalkBack on Android 9 and 10 (there a slider also reads how far along it is), setting livewall as the wallpaper with it (Android's own screen), the file picker (also Android's), what is said during a download.

## Testing

- **On this PC:** the emulator, with a virtual phone of its own (`livewall_test`), never the one from the user's other project.
- **The emulator can show:** that it works, looks right, stops when hidden, survives turning the screen and restarts, and doesn't grow in memory.
- **It can't show:** battery, heat, real smoothness, how phone makers' own home screens behave, and small differences in how phone graphics chips calculate. These need a real phone and stay "not checked" until then.

## What is on the PC (checked 2026-12-23)

Android Studio, SDK 36, build tools 36.1.0, NDK 27.2, CMake 3.22.1, Java 21, Gradle 8.13, the emulator with hardware acceleration, and system images for Android 15 and 16. Building may still fetch small build parts from Google.

## Publishing, for later

- **From GitHub:** Google now checks who makes apps installed outside its store. This started on 2026-09-30 in a few countries and goes worldwide in 2027. Without it, people must go through extra warning steps. A free account covers up to 50 devices; a full one costs $25 once and Google checks identity ([Google's page](https://support.google.com/android-developer-console/answer/16561738)).
- **Google Play:** a new personal account must first have 12 testers for 14 days ([Google's page](https://support.google.com/googleplay/android-developer/answer/14151465)).
- **The signing key:** see below.

The user opens any account and pays any fee themselves. Steps 1 to 3 need none of this.

## The signing key

Android installs an update only over an app signed with the same key. Whoever has the key can make updates that phones accept as livewall's, and if it is lost, nobody can update: everyone would have to uninstall first. So the maintainer makes it, keeps a copy somewhere safe besides this PC, and it never goes into the repository.

1. Make the keys, in PowerShell, from the repository's folder. It asks for a new password (keep that in a password manager) and puts two keys into `livewall-keys` in the user's own folder:

   ```powershell
   powershell -ExecutionPolicy Bypass -File tools\android-key.ps1
   ```

   - `livewall-android.jks` signs the app people install. This is the one that can't be replaced.
   - `livewall-play-upload.jks` is for the Play Store: it only proves to Google who is sending a new version, and [Google can reset it](https://support.google.com/googleplay/android-developer/answer/9842756).
2. Copy the folder to a second safe place.
3. On GitHub, in the repository: Settings → Secrets and variables → Actions → New repository secret. `ANDROID_KEYSTORE` is the first key as text (the tool copies it), `ANDROID_KEYSTORE_PASSWORD` the password. The upload key doesn't go there.

**On the Play Store (decided 2026-12-23):** Google makes and keeps the signing key there, together with a second one meant to withstand quantum computers ("Quantum-ready", beta). The app from GitHub is signed with `livewall-android.jks`, so the two can't update each other: to move from one to the other, uninstall livewall first. This can still be changed with "Change key" before the first public release. The store also wants an app bundle (`.aab`): `tools/android-bundle.ps1` makes and signs it. All the steps, texts and form answers: [PLAY_STORE.md](PLAY_STORE.md).

**Done 2026-12-23:** both keys are made and both secrets are on GitHub. The first build on GitHub could not sign: "Password is not ASCII", the error a line break saved with the password gives (tried here with a throwaway key). `android-sign.sh` now leaves spaces and line breaks out of the password. The next build (43d6b25) signed the app, and its fingerprint is the one below. The app's certificate must have this SHA-256 fingerprint (`apksigner verify --print-certs`; it isn't secret):
`0721411255599399e94602b90faa52eb0e4848966190243f9c6bb454664c10ba`

From then on every build of `main` and every version tag makes a signed app (`tools/android-sign.sh`). Without the secrets GitHub still builds and checks the app, but publishes no download. Builds of pull requests never get the key.

## Decisions made in this plan (say so if one is wrong)

- Android 9 is the oldest version supported.
- Battery Saver pauses the wallpaper by default.
- No ads, no tracking. The internet permission is there for the community gallery only.
- "Windows and Linux stay in step" does not yet include Android. Android gets its own list of gaps, until its first release.
