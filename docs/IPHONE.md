# livewall on iPhone: what is possible

**Set aside by the user on 2026-12-23: Apple leaves too little room.** The notes stay in case that changes.

Written 2026-12-23, from reading. Nothing is built, and nothing here was tried on a phone.

Apple gives apps no way to draw a wallpaper or to set one. Two ways are left.

## How iOS works, compared with Android (read up 2026-12-23)

| | Android | iPhone |
|---|---|---|
| Who draws the wallpaper | our app, all the time it is seen | iOS itself, from a picture or a Live Photo |
| Who sets it | the user, once; livewall changes it afterwards | the user, in Photos or Settings, each time |
| Moving | home and lock screen | lock screen, for a moment on waking |
| Change by itself | our timer | Shortcuts has a "Set Wallpaper" action; people use it with still pictures |
| Installing without the store | a file from GitHub | with a free Apple account: at most 3 apps, and each stops after 7 days until it is installed again ([Apple](https://developer.apple.com/support/compare-memberships/)) |

No public way for an app to supply a live wallpaper was found, in iOS 27 either.

**What a livewall app for iPhone could do:** play the wallpapers inside the app, save a still, and make the Live Photo itself: Apple lets apps store a picture and its video as one (`PHAssetCreationRequest`, `.photo` and `.pairedVideo`). That replaces both the PC and the converter app. It does not get round the unpublished rules for wallpapers.

**Without a Mac:** GitHub has Macs that can build the app; others report installing the result from Windows. Not tried. The App Store needs Apple's paid membership.

**Order:** first see whether a Live Photo made from our clip moves on the lock screen. If iOS refuses it, an app would have little to offer.

## 1. A Live Photo (works for everyone)

livewall saves a wallpaper as a Live Photo and the user sets it in the Photos app. Allowed by Apple, on every iPhone that supports it, but it only moves on the lock screen.

**The first phone to try it on (2026-12-23): an iPhone 16 Pro with iOS 27.2.1**, so way 2 is out for it.

- A Live Photo is a picture and a video with the same identifier. Reports say that uploading such a pair from Windows to iCloud keeps only the picture, so making the pair on the PC may be no use. A short video that an app on the iPhone turns into a Live Photo avoids that.
- Apple says there are rules for which Live Photos may move as a wallpaper, and does not publish them ([Apple forum](https://developer.apple.com/forums/thread/798044)). Guides name 1.5 to 3 seconds and clear movement.
- Made for the test: Aurora (5 times as fast, backwards so that it ends bright) and Ripples, 3 seconds, 1206×2622, 30 frames a second, H.264, from `-snapshot` pictures of the Linux build. **Not tried on the phone yet.** If it works, livewall gets a button that saves any wallpaper like this.

## 2. A wallpaper file for PosterBoard (for people who already use Nugget)

PosterBoard is the part of iOS that shows wallpapers. [Nugget](https://github.com/leminlimez/Nugget) puts files into its folder by restoring a made-up backup from a computer. Facts read from its documentation and files; its licence is AGPL, so no code or files of it may be copied here.

- **Versions:** iOS 17 to 26, for most phones only until a test version of 26.4. **Not iOS 27: Apple closed the hole, and Nugget warns that trying it will most likely lose data.**
- **The file:** a `.tendies` is a zip with a folder `descriptors/<UUID>/versions/<n>/contents/<name>.wallpaper/`. In it are `Wallpaper.plist` (names, the screen size, which animation is behind and which is in front) and one or two `.ca` folders.
- **The animation:** a `.ca` folder holds `main.caml`, an XML description of Core Animation layers, and `assets/` with pictures. iOS runs it by itself: no program of ours runs on the phone. There are three states, Locked, Unlock and Sleep, with a transition between each.
- **A video** becomes one layer whose picture changes through a list of JPEGs, repeated for ever. Nugget stops at 400 pictures.

**What livewall could do with it:** write such a file from its own wallpapers, on Windows, Linux or Android. Two ways, to be tried in this order:

1. **As pictures.** The built-in wallpapers repeat after 120 seconds, so 400 pictures are 3.3 a second, too few for anything quick. Aurora moves slowly and has no fine detail (270×600 is enough, see FINDINGS.md), so it is the one to try first. Shorter loops need a version of the wallpaper that repeats sooner.
2. **As layers.** Dunes (hills that slide) and Night Sky (stars that fade) can be described as moving layers. That is smooth, small and costs the phone little, but each wallpaper has to be made again by hand.

Touch, and anything worked out live, is impossible this way.

**Before building it:** the phone's iOS version decides whether it can be tried at all. Making the file is harmless; putting it on the phone is the user's step, with a backup first. livewall itself will not contain the backup trick.

A second route, [Placard](https://github.com/frs0n/placard) (GPL: facts only), runs on the phone and gets at PosterBoard through a security hole. The hole's own page lists iOS 26.0 to 26.7.2 and 27.2, not 27.2.1; another guide says a 27.2 test version closed it. Apple closes such holes, so livewall is not built on one.

## Shader Lab

[Shader Lab](https://github.com/fedesanchez0/shader-lab) (MIT) shows how such effects run in an iPhone app (Metal, SwiftUI). It saves wallpapers as still pictures only. Its effects may be adapted with credit; Wave is the first candidate for livewall. Not its photos: their licence is unclear.
