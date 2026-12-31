<div align="center">

# ExoCBF

**Click between frames for [Exoracer](https://store.steampowered.com/app/2845120/), with its own verified leaderboard**

Windows · Linux · Proton · Mac (experimental)

<img src="docs/cbf-run.gif" width="720" alt="A CBF run on Hard 1 that ends with the message: CBF run verified, 11.647s, rank #1">

<sub>A real CBF run on the Linux version, played by the test script. The message at the end comes from the server.</sub>

</div>

Exoracer looks at your jump button 60 times per second. Press between two of those looks and the game acts late, by up to
16.7 ms. **ExoCBF makes every press and release count at the moment it really happened.** With an 8000 Hz mouse or
keyboard that is about 133 possible moments per step instead of 1.

- **Real sub-frame physics.** The game's own movement code runs in smaller parts, so it also works for hooks, water and fans.
- **Fair.** CBF runs have their own leaderboard and are never sent to the official one.
- **Cheat-checked.** A server replays every run in the real game before it counts.
- **Easy.** One zip, one installer, no mod loader. Turn it on or off in the game with **F8**.

[Install](#install) · [Use it](#use-it) · [How it works](#how-it-works) · [Host a server](#host-your-own-server) · [FAQ](#faq) · [Build](#build-it-yourself)

## Install

Get `ExoCBF-<version>.zip` from the person who runs your CBF server. Their address is already built in. **Unpack the whole
zip and close Exoracer first.**

| | |
|---|---|
| **Windows** | Double-click `install-windows.bat` |
| **Linux** | Open a terminal in the folder and run `./install-linux.sh`. It finds out by itself whether you have the Linux version or Proton |
| **Mac** | Open Terminal, type `bash` and a space, drag `install-mac.sh` into the window, press Enter |

Then start Exoracer from Steam as usual. To remove the mod, run the same installer with `uninstall` (Windows) or `--uninstall` (Linux, Mac).

> [!WARNING]
> **The Mac version has never been started on a real Mac.** It fits the game's Mac files in every check that is possible
> without one. Macs with an Apple chip need Apple's Rosetta, which the installer offers. If it does not work, uninstalling
> puts the original game back.

<details>
<summary><b>Linux: what is "precise input"?</b></summary>
<br>

The installer asks about it. With it, the mod reads the exact time of each press from the Linux kernel, so the full polling
rate of your device counts. Without it, times come from the desktop, under Proton in steps of 1 ms.

The trade-off: every program you run could then read your keyboard and mouse, also while another window is in front. It needs
`sudo` once, and uninstalling removes it.

</details>

## Use it

The first time you reach the menu, the mod tells you how to switch it.

<img src="docs/screenshots/first-launch.png" width="720" alt="Message in the main menu: Click between frames (CBF) is ON. To turn it on or off, press F8 or use the switch in Settings, Game">

<table>
<tr>
<td width="50%"><img src="docs/screenshots/settings-cbf-switch.png" alt="Settings, Game: the first row is the Click between frames (CBF) switch"></td>
<td width="50%"><img src="docs/screenshots/leaderboard-cbf.png" alt="Leaderboard window with the tabs Season, Global, CBF and History. CBF is open"></td>
</tr>
<tr>
<td><b>Turn it on or off</b> with F8 or in Settings &gt; Game. It takes effect at your next attempt.</td>
<td><b>Compare times</b> in the new CBF tab. Season and Global stay the normal boards. <i>(Sample players)</i></td>
</tr>
<tr>
<td><img src="docs/screenshots/run-verified.png" alt="Finish screen with the message: CBF run verified, 11.647s, rank #1"></td>
<td><img src="docs/screenshots/run-rejected.png" alt="Finish screen with the message: CBF run rejected, these inputs are a copy of another player's run"></td>
</tr>
<tr>
<td><b>Finish a level</b> and the server checks your run. A few seconds later you see your rank.</td>
<td><b>Cheated runs</b> are refused, with the reason. This one copied another player's inputs.</td>
</tr>
</table>

## How it works

<img src="docs/how-cbf-works.svg" width="900" alt="Timeline. Normal: a press at 21.7 ms counts at the next step, 11.7 ms late. CBF: the step is split at the press">

When you press inside a step, the mod runs that step in two parts: up to your press, and after it. Effects the game applies
once per step, such as air friction, water and fans, are shared out by length, so extra clicks give no extra speed. Steps
without a press run the game's own code unchanged.

All inputs are shifted by the same single step (16.7 ms), so the distance between your presses stays exact.

<img src="docs/how-runs-are-checked.svg" width="900" alt="Your game sends inputs and time to your CBF server. The server feeds only the inputs into a real copy of Exoracer. Same finish and time: leaderboard. Otherwise: rejected">

The server does not trust the time or the replay your game sends. It plays your inputs itself, and has to reach the finish
at your time, to within 1 ms. If that fails it tries up to three times before it rejects the run.

### How well is it tested?

| | Result |
|---|---|
| Linux version of the game | 27 of 27 test levels accepted by the server, no difference between play and replay |
| Windows version, run through Wine | 12 of 12 accepted. Not tried on a real Windows PC yet |
| Timing of real key presses, Linux | within 0.1 ms, 12 presses |
| Forged, edited and broken uploads | every one refused, honest ones still accepted |
| Mac version | not started on a Mac yet |

All of this was on Steam build 27271426 (game version 2.9.8), without a Steam login.

## Host your own server

You need a VPS with Ubuntu or Debian (x86-64), and your own copy of the **Windows version** of Exoracer for the replays
(about 300 MB). Never publish that folder.

**1. Build the mod with your address.** HTTPS needs a name. Use a domain, or the free `cbf.<IP with dashes>.sslip.io`, which needs no setup. Players can see this address.

```bash
./package.sh https://cbf.example.com
```

**2. Copy the server and the game to the VPS.**

```bash
rsync -a --info=progress2 ~/.local/share/Steam/steamapps/common/Exoracer dist/ExoCBF-server.tar.gz USER@VPS:
```

**3. Install it there.** This also sets up HTTPS and leaves other sites on the server alone.

```bash
tar xzf ExoCBF-server.tar.gz && sudo ./ExoCBF-server/install-vps.sh --game ~/Exoracer --domain cbf.example.com
```

**4. Send `dist/ExoCBF-<version>.zip` to your players.** They do not have to set anything.

The server needs almost no memory while idle. A replay uses about 0.6 GB and the game stops again after 90 seconds without work.

<details>
<summary><b>Manage runs and players</b></summary>
<br>

| Command on the VPS | |
|---|---|
| `cbf-admin runs` | list runs |
| `cbf-admin delete-run ID` | remove a run |
| `cbf-admin players` | list players |
| `cbf-admin ban ID` / `unban ID` | block or allow a player |
| `cbf-admin levels` | list uploaded level files |
| `cbf-admin pin-level LEVEL VERSION HASH` | choose which file of a community level counts |

</details>

<details>
<summary><b>After a game update</b></summary>
<br>

1. Add a line to `server/builds.txt` with the SHA-256 of the new `GameAssembly` file for Windows, Linux and Mac. This is what lets all players share one leaderboard.
2. Run `package.sh` again, copy the new game folder and server archive to the VPS, and run the installer again. Runs are kept.
3. If the update changed the physics code, the mod switches itself off and says so in `cbf.log`. It then needs a new version.

</details>

## FAQ

<details>
<summary><b>Do I still get medals?</b></summary><br>
Not for CBF runs, and no achievements either. Turn CBF off for those.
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
Your display name, country, equipped skins, and the inputs and replay of finished CBF runs. For community levels also the level file.
</details>

<details>
<summary><b>Can someone still cheat?</b></summary><br>
The server proves that the inputs give that time. It can not prove that a human made them, so a bot or slow motion with valid inputs passes. Players are also not checked against Steam, so names can be copied.
</details>

<details>
<summary><b>Why can't I rank on some levels?</b></summary><br>
Levels that use saved variables can be played with CBF, but not ranked.
</details>

<details>
<summary><b>The mod disappeared or does nothing</b></summary><br>
After a game update on Linux or Mac, Steam may put the original files back: run the installer again. Otherwise look at <code>cbf.log</code> in the game folder. On a Mac it is in <code>Library/Application Support/ExoCBF</code> in your home folder. Settings are in <code>cbf.ini</code> next to it.
</details>

## Build it yourself

| Script | Builds | Needs |
|---|---|---|
| `mod/build.sh` | Windows and Proton | clang-cl and lld-link (LLVM), Windows SDK from `xwin splat`. Set `LLVM_BIN` and `XWIN_DIR` |
| `mod/build-posix.sh` | Linux and Mac | [Zig](https://ziglang.org) 0.17. Set `ZIG` |
| `package.sh ADDRESS` | everything, into `dist/` | both of the above |

```
mod/       the mod: physics, input, menus, uploads
server/    leaderboard and run checker, Python standard library only
install/   installers for players
tests/     sends forged runs to a test server
docs/      player guide and pictures
```

---

<sub>Unofficial fan project, not connected to the makers of Exoracer. It contains no game files; you need your own copy of the game. Uses [MinHook](https://github.com/TsudaKageyu/minhook) by Tsuda Kageyu (BSD licence).</sub>
