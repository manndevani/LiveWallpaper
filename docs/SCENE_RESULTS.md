# Wallpaper Engine scenes: how close livewall gets

livewall plays Wallpaper Engine scenes with its own scene player. This page shows how its pictures compare with Wallpaper Engine's own, scene by scene.

**How we check scenes.** A test tool opens each scene in Wallpaper Engine and in livewall at the same moment, and measures how different the two pictures are. Moving particles are random in Wallpaper Engine too, so each scene is also compared with a second Wallpaper Engine run of itself, and livewall should be no further off than that.

| Result | Scenes |
|---|---|
| ✅ The same as Wallpaper Engine | 43 |
| ✅ As close as Wallpaper Engine is to itself | 5 |
| ⚠️ Still different | 14 |

### The scenes that are still different, and why

Difference: the average difference per colour channel, 0 to 255, measured at 1296×759 (December 2026). Wallpaper Engine: how much two runs of Wallpaper Engine itself differ.

| Scene | Difference | Wallpaper Engine | Why |
|---|---|---|---|
| [麻匪 音频识别 Media Player](https://steamcommunity.com/sharedfiles/filedetails/?id=2938612768) | 60.1 | 0.2 | Its colours follow the music; Wallpaper Engine still saw a song that had stopped |
| [Angel - Lady Demon (4K)](https://steamcommunity.com/sharedfiles/filedetails/?id=3402234131) | 10.7 | 9.2 | Moves at random: Wallpaper Engine's own two runs differ nearly as much |
| [rain](https://steamcommunity.com/sharedfiles/filedetails/?id=1444077782) | 8.1 | 7.2 | Moves at random: Wallpaper Engine's own two runs differ nearly as much |
| [Winter Сomfy](https://steamcommunity.com/sharedfiles/filedetails/?id=2282120494) | 8.1 | 6.8 | Moves at random: Wallpaper Engine's own two runs differ nearly as much |
| [Persona 3 Reload [4K + Day/Night cycle]](https://steamcommunity.com/sharedfiles/filedetails/?id=3151551777) | 7.3 | 6.7 | Shows what is playing; Wallpaper Engine still showed a song that had stopped, and its birds fly at random |
| [Pixels](https://steamcommunity.com/sharedfiles/filedetails/?id=3122339805) | 5.5 | 2.3 | Shows what is playing; Wallpaper Engine still showed a song that had stopped |
| [银河大帝——安和昴（常驻眨眼动画） Galactic Emperor - An and Sub…](https://steamcommunity.com/sharedfiles/filedetails/?id=3554354268) | 3.6 | 3.2 | Its ember glow was too bright (fixed in 0.9.0); what is left is random: with another random start livewall is 3.15 off, as close as Wallpaper Engine is to itself |
| [熠烛 御剑驭龙-红鸾樱落 Red Warbler-Sakura falls](https://steamcommunity.com/sharedfiles/filedetails/?id=3233141951) | 3.4 | 2.8 | Not known yet |
| [Shin Godzilla [Audio Responsive + Puppet Warp]](https://steamcommunity.com/sharedfiles/filedetails/?id=3094637759) | 3.4 | 1.9 | Flickers with the music; Wallpaper Engine still saw a song that had stopped |
| [Momo Ayase nb](https://steamcommunity.com/sharedfiles/filedetails/?id=3358993827) | 3.3 | 1.0 | Shows what is playing; Wallpaper Engine still showed a song that had stopped |
| [Happy 10k Chips TRiGGERPHiSH](https://steamcommunity.com/sharedfiles/filedetails/?id=3491889918) | 3.2 | 2.5 | Its pixel hearts appear at random: tested on their own in edited copies, livewall stayed within Wallpaper Engine's own run-to-run difference every time |
| [Genshin Impact / Raiden Shogun [4K]](https://steamcommunity.com/sharedfiles/filedetails/?id=2975469561) | 2.8 | 2.6 | Lightning strikes at random places; the result changes from run to run |
| [麻匪 金克丝 jinx 音频识别 Media Player](https://steamcommunity.com/sharedfiles/filedetails/?id=3078285611) | 2.6 | 1.8 | Shows what is playing; Wallpaper Engine still showed a song that had stopped |
| [Gaze](https://steamcommunity.com/sharedfiles/filedetails/?id=1195626192) | 2.5 | 1.2 | Not known yet |

## Something looks different?

There are more than a million Workshop wallpapers, and we have tested a few dozen. If one looks different from Wallpaper Engine, please tell us: choose the scene in Settings, open *Scene options* and click **Report it** next to *Looks different?*. It opens a GitHub issue already filled in with what we need (the scene, your livewall and Windows versions, your graphics card, and what livewall's player noticed). You add a sentence and, ideally, a screenshot from each app. Nothing is sent until you press Submit.
