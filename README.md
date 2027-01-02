<div align="center">

# ExoCBF

**Click between frames for [Exoracer](https://store.steampowered.com/app/2845120/), with its own verified leaderboard**

[**Download**](https://github.com/gmi/ExoCBF/releases/latest) · [**Website**](https://gmi.github.io/ExoCBF/) · [**Install guide**](https://gmi.github.io/ExoCBF/install/)

<img src="docs/cbf-run.gif" width="720" alt="A CBF run on Hard 1 that ends with the message: CBF run verified, 11.626s, rank #1">

<sub>A real CBF run on the Linux version, played by the test script. The message at the end comes from the server.</sub>

</div>

Exoracer checks your jump button 60 times per second. Press between two checks and the game acts up to 16.7 ms late.
ExoCBF counts your presses and releases on a grid of **480 per second**. That gives you 8 moments per step instead of 1,
about 2.1 ms apart.

- Hooks, water and fans work too, because the game's own physics code runs in smaller parts.
- CBF runs have their own leaderboard. The mod never sends them to the official servers.
- A CBF playerscore for each generation of official levels: main menu, Leaderboard, then choose "CBF playerscore" in the list.
- A server plays each run again in a real copy of the game before you get a rank.
- You switch it on and off in the game: with **F8**, or in the settings on a phone.

[Install](#install) · [Use it](#use-it) · [How it works](#how-it-works) · [Host a server](#host-your-own-server) · [FAQ](#faq) · [Build](#build-it-yourself)

## Install

Windows, Linux and Mac: download the zip for your system, unpack it, close Exoracer and run the installer inside. The leaderboard server is set up already.

| System | Download | Run |
|---|---|---|
| **Windows** | [ExoCBF-windows.zip](https://github.com/gmi/ExoCBF/releases/latest/download/ExoCBF-windows.zip) | Double-click `install-windows.bat` |
| **Linux** (also Proton) | [ExoCBF-linux.zip](https://github.com/gmi/ExoCBF/releases/latest/download/ExoCBF-linux.zip) | `./install-linux.sh` |
| **Mac** (untested) | [ExoCBF-mac.zip](https://github.com/gmi/ExoCBF/releases/latest/download/ExoCBF-mac.zip) | `bash install-mac.sh` |
| **Android** (beta) | [ExoCBF-android.apk](https://github.com/gmi/ExoCBF/releases/latest/download/ExoCBF-android.apk) | Open it on your phone, see [below](#android) |

The [install guide](https://gmi.github.io/ExoCBF/install/) shows each step and what to do when something goes wrong.

Then start Exoracer from Steam as usual. To remove the mod, run the same installer with `uninstall` (Windows) or `--uninstall` (Linux, Mac).

**New versions.** From 1.5.1 on, the mod looks for a new version when the game starts and asks you in the main menu. **Update**
downloads and installs it, and you use it from the next start on. On a phone the button opens the ExoCBF app, which does the
same. If you have 1.5.0 or older, install 1.5.1 by hand once.

> [!WARNING]
> **Nobody has started the Mac version on a real Mac yet.** Its parts fit the game's Mac files, and that is all I could
> check without one. Macs with an Apple chip need Apple's Rosetta, which the installer offers. If it does not work, uninstalling
> puts the original game back.

### Android

You need Android 9 or newer, a 64-bit phone, and Exoracer 2.9.8 from Google Play. Android does not let other apps change an
installed game. So the ExoCBF app makes a copy of your Exoracer with the mod in it, and you install that copy in place of the normal game.

1. **Link your account to an email address** in the game's settings. The copy has a different signature, so the login with
   Google Play may not work in it. A guest account that is not linked is lost when you uninstall the game.
2. Download `ExoCBF-android.apk` on your phone and open it. Android asks you to allow installs from your browser.
3. Follow the three steps in the app: make the copy, uninstall the normal game, install the copy. Google Play Protect may say
   it has not seen this app before, because the copy was made on your phone. You can let it scan the copy, or choose
   **More details > Install without scanning**.
4. Start Exoracer and log in.

Google Play can not update the copy. After a game update, uninstall Exoracer, install it from Google Play again and run the
ExoCBF app once more. To remove the mod, uninstall Exoracer and install it from Google Play.

> [!WARNING]
> **Android is a beta.** I tested it on a virtual phone, and nobody has tried it on a real one yet. The game's servers let the
> copy play as a guest. Nobody has tried a login with an existing account.

<img src="docs/screenshots/android-first-launch.png" width="270" alt="The main menu on a phone with the message: Click between frames (CBF) is ON. To turn it on or off, use the switch in Settings, Advanced settings">

<details>
<summary><b>Linux: what is "precise input"?</b></summary>
<br>

You can leave it off. With it, the mod reads the time of each press from the Linux kernel. Without it, times come from the
desktop, under Proton in steps of 1 ms. CBF rounds to 2.1 ms in both cases, so the difference is small.

The trade-off: every program you run could then read your keyboard and mouse, also while another window is in front. It needs
`sudo` once, and uninstalling removes it.

</details>

## Use it

You see this message the first time you reach the main menu.

<img src="docs/screenshots/first-launch.png" width="720" alt="Message in the main menu: Click between frames (CBF) is ON. To turn it on or off, press F8 or use the switch in Settings, Game">

<table>
<tr>
<td width="50%"><img src="docs/screenshots/settings-cbf-switch.png" alt="Settings, Game: the first row is the Click between frames (CBF) switch"></td>
<td width="50%"><img src="docs/screenshots/leaderboard-cbf.png" alt="Leaderboard window with the tabs Season, Global, CBF and History. CBF is open"></td>
</tr>
<tr>
<td><b>Turn it on or off</b> with F8 or in Settings &gt; Game. On a phone: Settings &gt; Advanced settings. It takes effect at your next attempt.</td>
<td><b>Compare times</b> in the new CBF tab. Season and Global stay the normal boards. <i>(Sample players)</i></td>
</tr>
<tr>
<td><img src="docs/screenshots/run-verified.png" alt="Finish screen with the message: CBF run verified, 11.626s, rank #1"></td>
<td><img src="docs/screenshots/run-rejected.png" alt="Finish screen with the message: CBF run rejected, these inputs are a copy of another player's run"></td>
</tr>
<tr>
<td><b>Beat your best</b> and your run is in the CBF leaderboard at once, marked "checking". Moments later the server has checked it and you see your rank. Slower runs are not sent.</td>
<td><b>Cheated runs</b> are refused, with the reason. This one copied another player's inputs.</td>
</tr>
<tr>
<td><img src="docs/screenshots/playerscore.png" alt="Leaderboard window of the main menu. CBF playerscore is chosen in the list, below it a list of players with their scores for generation 1"></td>
<td><b>CBF playerscore</b> in the main menu: open Leaderboard and choose it in the list. The arrows change the generation. Press a player to see the points, time and record of each level. <i>(Sample players)</i></td>
</tr>
</table>

**Make levels for several players.** Turn on Settings &gt; Game &gt; Advanced editor. Your uploads then go to the CBF server, and scripts can connect players, share and save variables, and run on the server. Play such levels under Advanced in the level browser. [Guide for level makers](docs/ADVANCED-EDITOR.md)

<table>
<tr>
<td width="50%"><img src="docs/screenshots/advanced-chess.png" alt="A chess level. The board is in the middle, above it the name of the other player, below it three buttons"></td>
<td width="50%"><img src="docs/screenshots/advanced-script.png" alt="The script window of the editor. Runs on server is switched on, and Starts on is set to Network: Message received"></td>
</tr>
<tr>
<td><b>Chess</b> online or against the computer. The server knows the rules and refuses moves that are not legal.</td>
<td><b>A script</b> that runs on the server each time a player sends it a message.</td>
</tr>
</table>

## How it works

<img src="docs/how-cbf-works.svg" width="900" alt="Timeline. Normal: a press at 21.7 ms counts at the next step, 11.7 ms late. CBF: the step is split at the press">

Each step has 8 slots of 2.1 ms. When you press inside a step, the mod runs that step in two parts, split at the slot of
your press. Effects the game applies
once per step, such as air friction, water and fans, are shared out by length, so extra clicks give no extra speed. Steps
without a press run the game's own code unchanged.

All inputs are shifted by the same single step (16.7 ms). Press and release within one slot and the release moves to the
next one, so quick taps are not lost. The server refuses input that is finer than the grid.

**Finish time.** The normal game checks the flag at the end of a step and then adds an estimate. After a CBF run, the mod
calculates the moment you first touched the flag. CBF times are therefore
about 14 to 27 ms lower than the normal game shows for the same run, and clicking at the flag does not help.

<img src="docs/how-runs-are-checked.svg" width="900" alt="Your game sends inputs and time to your CBF server. The server feeds only the inputs into a real copy of Exoracer. Same finish and time: leaderboard. Otherwise: rejected">

The server does not trust the time or the replay your game sends. It plays your inputs itself, and has to reach the finish
at your time, to within 1 ms. If that fails it tries up to three times before it rejects the run.

The server that the downloads use first tries a C++ port of the game's physics, which is not part of this repository. Runs the
port does not accept are played in the real game, and only the real game can refuse a run. A server you host yourself always uses the real game.

### How well is it tested?

| | Result |
|---|---|
| Linux version of the game | 16 levels with 1.5.0, 15 with 1.4.2 and 27 with 1.4.0. The server accepted all of them, with no difference between play and replay |
| Windows version | 12 levels with 1.5.0 under Wine, all accepted. Up to 1.5.5 it often timed presses only 60 times per second on real Windows PCs. 1.5.6 reads the keys in another way, which is tested under Wine but not on a real Windows PC yet |
| Android version, on a virtual phone | 15 levels with 1.5.0, all accepted. In 84 replays the player was in the same place as on Windows in all 51,829 steps. Not tried on a real phone yet |
| Community levels | a run with its level file is accepted. Wrong, broken and missing level files are refused |
| Android at 120 Hz | 5 levels at about 120 frames per second, all accepted. Measured on a virtual phone |
| Updating from inside the game | works on Linux, on Windows under Wine and on a virtual phone. Damaged files and files signed by someone else are refused. Not tried on a Mac |
| Timing of touches, Android | 28 touches, each counted in the right one of the 480 slots per second |
| Timing of real key presses, Linux | captured within 0.1 ms, 12 presses, before rounding to 480 per second |
| Finish time | within 1 ms of the game's own flag check at 1 ms steps, on all 42 test replays |
| Forged, edited and broken uploads | every one refused, honest ones still accepted |
| Mac version | not started on a Mac yet |

All of this was on game version 2.9.8 (Steam build 27271426), without a login.

## Host your own server

You need a VPS with Ubuntu or Debian (x86-64), and your own copy of the **Windows version** of Exoracer for the replays
(about 300 MB). Never publish that folder.

**1. Build the mod with your address.** HTTPS needs a name. Use a domain, or the free `cbf.<IP with dashes>.sslip.io`, which needs no setup. Players can see this address.

```bash
./package.sh https://cbf.example.com
```

A mod that you build like this never looks for updates, so it can not replace your address with the one from here.

If you don't want to build, take `ExoCBF-server.tar.gz` from the [latest release](https://github.com/gmi/ExoCBF/releases/latest) and use it in step 2. Your players then have to set your address themselves: `--server https://cbf.example.com` after the installer on Linux and Mac, or the `server=` line in `cbf.ini` on Windows.

**2. Copy the server and the game to the VPS.**

```bash
rsync -a --info=progress2 ~/.local/share/Steam/steamapps/common/Exoracer dist/ExoCBF-server.tar.gz USER@VPS:
```

**3. Install it there.** This also sets up HTTPS and leaves other sites on the server alone.

```bash
tar xzf ExoCBF-server.tar.gz && sudo ./ExoCBF-server/install-vps.sh --game ~/Exoracer --domain cbf.example.com
```

**4. Send your players the file for their system from `dist/`.** The Android app is only built if you set a signing key, see `android/build.sh`.

Advanced levels need one more program, `room/exoroom`, next to `install-vps.sh`. It reads the level files and runs their server scripts. It is not part of this
repository or the download, so a server of your own refuses advanced levels and does everything else.

The server needs almost no memory while idle. A replay uses about 0.6 GB and the game stops again after 90 seconds without work.

<details>
<summary><b>Manage runs and players</b></summary>
<br>

| Command on the VPS | |
|---|---|
| `cbf-admin runs` | list runs |
| `cbf-admin delete-run ID` | remove a run |
| `cbf-admin players` | list players with their user ids |
| `cbf-admin scores` / `scores GENERATION PLAYER` | playerscores, or what one of them is made of |
| `cbf-admin ban ID` / `unban ID` | block or allow a player |
| `cbf-admin requests` | list devices that want to use an account another device made |
| `cbf-admin allow CODE` / `deny CODE` | answer such a request |
| `cbf-admin logout ID` | log all devices out of an account |
| `cbf-admin levels` | list uploaded level files |
| `cbf-admin pin-level LEVEL VERSION HASH` | choose which file of a community level counts |

Each user of the game has one account, and the first device that names the user gets it. Any other device shows its player a code and waits. User ids are
public, so ask the player for the code before you allow it. If a stranger made the account first, use `logout`, then `allow` the real player's code. The
stranger's runs stay, remove them with `delete-run`. Requests end after 7 days.

</details>

<details>
<summary><b>A web page to watch the server</b></summary>
<br>

Add `--panel panel.example.com` when you run `install-vps.sh`, then set a password with `sudo cbf-panel-password`. The page shows
players, runs, refused uploads, errors, memory and storage, and what needs your attention. For advanced levels it also lets you
set how much they may save, delete them or their pictures, block players, and read reports. Runs are deleted with the commands above. After 5 wrong passwords an address has to wait 15 minutes.

To post runs on Discord, create `/etc/exo-cbf/discord.json` with two webhooks and run `install-vps.sh` again:

```json
{"official": "https://discord.com/api/webhooks/...", "other": "https://discord.com/api/webhooks/..."}
```

Every run that reaches the top 10 of its level is posted: levels of generation 1 to 3 to the first webhook, all others to the second.
The tracker is a service of its own (`exo-cbf-discord`), because the server has no internet access.

The playerscore needs the records and the times of place 150 of the normal leaderboard. They come with the server, and once a day
`exo-cbf-marks` reads some of them again from [ExoStats](https://exostats.nl), 16 pages a day. Without it the old times stay in use:
`sudo systemctl disable --now exo-cbf-marks.timer`

First places come with a video of up to 15 seconds. Another service (`exo-cbf-video`) films the run in the game's own replay viewer,
without a graphics card. The video is deleted as soon as it was sent. This needs about 2 GB of disk space, and 1.5 to 2.5 GB of memory for up to a
minute per video. `--no-video` switches it off.

</details>

<details>
<summary><b>After a game update</b></summary>
<br>

1. Add a line to `server/builds.txt` with the SHA-256 of the new `GameAssembly` file for Windows, Linux and Mac, and of `libil2cpp.so` for Android. This is what lets all players share one leaderboard.
2. Run `package.sh` again, copy the new game folder and server archive to the VPS, and run the installer again. Runs are kept.
3. If the update changed the physics code, the mod switches itself off and says so in `cbf.log`. It then needs a new version. The message about a new version still appears in the menu.

</details>

## FAQ

<details>
<summary><b>Do I still get medals?</b></summary><br>
Not for CBF runs, and no achievements either. Turn CBF off for those.
</details>

<details>
<summary><b>Why is my CBF time lower than my normal time?</b></summary><br>
CBF counts the exact moment you touch the flag. The normal game shows about 14 to 27 ms more for the same run. The two leaderboards are separate, so this is the same for everyone on the CBF one.
</details>

<details>
<summary><b>How is the CBF playerscore calculated?</b></summary><br>

With the formula of [ExoStats](https://exostats.nl/rank/playerscore), for each generation on its own. Every official level gives

`1000 - 62.5 * (your time - record) / (time of place 150 - record)`

points, but never less than 0. The record is the fastest time on the CBF or the normal leaderboard. Place 150 is the one of the normal leaderboard, because CBF does not have that many players yet. Two things differ from ExoStats: times of the normal leaderboard count as 20 ms faster, because the normal game shows about that much more for the same run, and place 150 counts as at least 17 ms (one game step) behind the record. On some old levels 150 players share the record, and without that a single millisecond would cost all points.

Your score can go down without you playing, when somebody sets a new record.
</details>

<details>
<summary><b>It says I need a newer version</b></summary><br>
The server only takes runs from versions that time input and the finish in the same way. Download the newest version and run the installer again. You keep your settings.
</details>

<details>
<summary><b>Does it work with autoruns?</b></summary><br>

Yes, while CBF is on. Step lengths in the autorun editor can have eighths of a frame, for example `12.375`, and + and - change them by one eighth. An autorun made from one of your own CBF runs
keeps its exact times, if you played the run with 1.5.8 or newer on this device. Other runs only have 60 inputs per second in their replay. With CBF off,
an autorun plays at 60 per second like in the normal game. Autoruns are never uploaded.
</details>

<details>
<summary><b>Does it work in races and lobbies?</b></summary><br>
Online modes always use normal input, so nobody gets an advantage there.
</details>

<details>
<summary><b>Can I use a gamepad?</b></summary><br>
Yes, but it keeps the normal timing of 60 times per second.
</details>

<details>
<summary><b>What does the server get from me?</b></summary><br>
Your user id in the game, display name, country, equipped skins, the system you play on (shown as a phone or a computer in the leaderboard), and the inputs and replay of CBF runs that beat your own best on that level. Slower runs stay on your device. For community levels also the level file and its name.

The user id ties your CBF account to you. The leaderboard does not show it. The mod never reads or sends your login.
</details>

<details>
<summary><b>What does the update check send?</b></summary><br>
The mod downloads one small file from this GitHub page at the start of the game, so GitHub sees your IP address as with any download. Nothing about you or your runs goes there. To turn it off, set <code>updates=0</code> in <code>cbf.ini</code>.<br><br>
The mod only installs files that are signed with the key of this project. Somebody who gets into the GitHub account alone can not send you an update.
</details>

<details>
<summary><b>Can someone still cheat?</b></summary><br>
The server proves that the inputs give that time. It can not prove that a human made them, so a bot or slow motion with valid inputs passes. Players are also not checked against Steam, so names can be copied. User ids are public in the game, so somebody could make a CBF account with your id before you do. The owner of the server can take it back.
</details>

<details>
<summary><b>Why can't I rank on some levels?</b></summary><br>
Levels that use saved variables can be played with CBF, but not ranked.
</details>

<details>
<summary><b>The mod disappeared or does nothing</b></summary><br>
After a game update on Linux or Mac, Steam may put the original files back: run the installer again. On Android, see <a href="#android">above</a>. Otherwise look at <code>cbf.log</code> in the game folder. On a Mac it is in <code>Library/Application Support/ExoCBF</code> in your home folder. Settings are in <code>cbf.ini</code> next to it.
</details>

## Build it yourself

You only need this to change the mod or to put your own server address in it.

| Script | Builds | Needs |
|---|---|---|
| `mod/build.sh` | Windows and Proton | clang-cl and lld-link (LLVM), Windows SDK from `xwin splat`. Set `LLVM_BIN` and `XWIN_DIR` |
| `mod/build-posix.sh` | Linux and Mac | [Zig](https://ziglang.org) 0.17. Set `ZIG` |
| `mod/build-android.sh`, `android/build.sh` | Android: the mod, and the app that installs it | Android SDK with NDK 27 and build tools 36, JDK 21, a signing key |
| `package.sh ADDRESS` | all downloads, into `dist/` | all of the above |
| `npm run build` in `site/` | the website | Node 22 |

```
mod/       the mod: physics, input, menus, uploads
server/    leaderboard and run checker, Python standard library only
install/   installers for players
android/   the app that adds the mod on phones
tests/     sends forged runs to a test server and tries to overload it
docs/      player guide and pictures
site/      the website (React, Tailwind)
```

---

<sub>Unofficial fan project, not connected to the makers of Exoracer. You need your own copy of the game, and the downloads contain no game files. The copy made by the Android app skips the game's Google Play licence check. The player artwork on the website comes from Exoracer, used with permission. Uses [MinHook](https://github.com/TsudaKageyu/minhook) by Tsuda Kageyu (BSD licence).</sub>
