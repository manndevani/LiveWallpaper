# livewall on the Play Store

What is ready, what to answer in Play Console, and the steps. Written 2026-12-23 from Google's help pages; Google changes its forms now and then, so read each question again before sending it.

## Ready in this repository

| What | Where |
|---|---|
| Name, short and full description | `fastlane/metadata/android/en-US/` (`title.txt`, `short_description.txt`, `full_description.txt`) |
| Icon (512×512), banner (1024×500), six phone screenshots (1080×1920) | `fastlane/metadata/android/en-US/images/` |
| Privacy page | [PRIVACY.md](PRIVACY.md), also linked from the app's Settings |
| The app as the store wants it (`.aab`) | made by `tools/android-bundle.ps1` |

## Steps

1. **Push first.** The privacy page must be on GitHub, or its link leads nowhere: `https://github.com/manndevani/LiveWallpaper/blob/main/docs/PRIVACY.md`
2. **Make the signed app.** It asks for the keys' password and writes `build\livewall-<version>.aab`:

   ```powershell
   powershell -ExecutionPolicy Bypass -File tools\android-bundle.ps1
   ```
3. **Play Console → Create app.** Name from `title.txt`, English (United States), App, Free. Read and accept Google's declarations yourself. "Free" can't be changed to paid later.
4. **The signing key: nothing to do.** Google's own key is used, with a second one meant to withstand quantum computers (beta). So the app from GitHub and the one from the store can't update each other; someone who wants to switch uninstalls first. To have one key for both instead, choose **Change key** on the app signing page and give Google a copy of `livewall-android.jks`, before the first public release.
5. **Internal testing → Create new release.** Upload the `.aab` and add your own testers. This is the quick way to see it on a real phone.
6. **Fill in the forms** (answers below) and the store page.
7. **Closed testing.** A personal account made after 13 November 2023 needs [at least 12 testers, signed up for 14 days in a row](https://support.google.com/googleplay/android-developer/answer/14151465), before it can ask for a public release. The [guide for testers](ANDROID_GUIDE.md) says what to try.
8. **Apply for production** and answer Google's questions about the test.

**Now (2026-12-24):** all 12 setup forms are saved, with the answers below. Closed testing ("Alpha") has 907 (0.9.7), the testers' group `livewall-testers@googlegroups.com`, every country Google offers, and the GitHub issues page for feedback. Sent for review the same day; Google says it usually takes up to 7 days. Left: once Google approves it, copy the link under Closed testing → Testers and give it to those who signed up. The internal testing draft isn't needed any more.

Each upload needs a higher version number than the last: raise it in `src/version.h`. Once uploaded, the app's id (`io.github.manndevani.livewall`) can never change.

## Suggested answers

These follow from what the app does today. You are the one who confirms them.

| Form | Answer | Why |
|---|---|---|
| Privacy policy | the address in step 1 | |
| Ads | No | |
| App access | Everything works without signing in | |
| Data safety: collects or shares data? | No | Nothing about the user leaves the phone through the app. A report opens the browser, and the user sends it there. |
| Target audience | 13 and older | Children under 13 bring Google's extra rules for families. |
| Content rating: can people share content in the app? | No | Sharing happens on GitHub, and Google says to count only what the app itself does. |
| Content rating: content that isn't in the download? | Yes, the community wallpapers | They are checked by a person first. In the app: press and hold to report or hide. Sharing happens on GitHub, under the [gallery's rules](https://github.com/manndevani/livewall-gallery/blob/main/SHARING.md). |
| Violence, sex, language, drugs, gambling | No | The gallery's rules forbid it. |
| Chat, location, purchases | No | |
| News, health, finance, government | No | Halo, the breathing wallpaper, is left out of the Android app: the health form counts relaxation as a feature. Adding it means updating that form first. |
| Category | Personalization | |
| Trader status | Doesn't apply to livewall | It isn't part of a business. The account itself is declared as a trader. |
| Contact email | yours: it is shown publicly | |

**Ratings that came out:** Everyone (ESRB), PEGI 3.

## What a reviewer could object to

- **Reporting needs a GitHub account to send.** Google asks for reporting that is easy and inside the app. The button is inside the app and hides the wallpaper at once, but the message itself is sent on GitHub's page. An email address would let anyone report without an account.
- **"No ads" in the short description.** Play Console says such words may keep the app from being promoted. It doesn't stop publishing.
- **Few pictures of a real phone.** The screenshots come from a virtual one.

Not checked: Google's own review, and tablets (no tablet screenshots; Google asks for them only to be recommended there).
