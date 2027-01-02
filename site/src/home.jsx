import { useState } from "react";
import { createRoot } from "react-dom/client";
import "./site.css";
import { download, Footer, GUIDE, guessSystem, Header, Ledge, REPO, SYSTEMS, VERSION } from "./shared.jsx";
import PressDemo from "./PressDemo.jsx";
import run from "./img/cbf-run.webp";
import still from "./img/cbf-run-still.webp";
import settings from "./img/settings-cbf-switch.webp";
import board from "./img/leaderboard-cbf.webp";
import score from "./img/playerscore.webp";
import verified from "./img/run-verified.webp";
import rejected from "./img/run-rejected.webp";
import chess from "./img/advanced-chess.webp";

const CHECK = [
  ["You finish a level", "If it is your best CBF run on that level, the mod sends your key times, finish time and replay to the CBF server."],
  ["The server plays it again", "It feeds your key times into a port of the game's physics. If that does not accept the run, a real copy of Exoracer decides. It does not trust the time or the replay you sent."],
  ["The times have to match", "The copy must reach the flag within 1 ms of your time. If it fails, the server tries again, up to three times."],
  ["You get your rank", "A message in the game tells you the result a few seconds later."],
];
const TESTED = [
  ["Linux version of the game", "16 levels with version 1.5.0, 15 with 1.4.2 and 27 with 1.4.0. The server accepted all of them. Twelve real key presses arrived within 0.1 ms, before the mod rounds them to 480 per second."],
  ["Windows version", "12 levels with version 1.5.0, under Wine on Linux. The server accepted all of them. Up to 1.5.5 it often timed presses only 60 times per second on real Windows PCs. Version 1.5.6 should fix that, but I could only test it under Wine."],
  ["Android version (beta)", "15 levels with version 1.5.0 on a virtual phone. The server accepted all of them. In 84 replays the player was in the same place as on Windows in every step. Nobody has tried it on a real phone yet, or with an existing account."],
  ["Mac version", "Built, but nobody has started it on a Mac. If you try it, please report what happens."],
];
const FAQ = [
  ["Do I still get medals?", "Not for CBF runs. They give no medals and no achievements. Turn CBF off before you play for those."],
  ["Will I get banned from the normal leaderboard?", "The mod blocks CBF runs from going to the official servers, so they can't end up on the normal leaderboard. I can't speak for the makers of Exoracer."],
  ["Does it work with autoruns?", "Yes, while CBF is on. Step lengths in the autorun editor can have eighths of a frame, for example 12.375, and + and - change them by one eighth. An autorun made from one of your own CBF runs keeps its exact times, if you played the run with 1.5.8 or newer on this device. Autoruns are never uploaded."],
  ["Does it work in races and lobbies?", "Those use normal input, with CBF on or off. You get no advantage over the people you race."],
  ["Can I use a gamepad?", "Yes, with the normal timing of 60 checks per second."],
  ["Which data does the server get?", "Your user id in the game, display name, country, equipped skins and the system you play on, plus the key times and replay of each CBF run that beats your own best on that level. Slower runs stay on your device. For community levels it also gets the level file and its name. The user id ties your CBF account to you. The leaderboard does not show it. The mod never reads or sends your login."],
  ["I play on two devices. Do I get two accounts?", "No, there is one CBF account for each user of the game. The first device gets it. On a second device, or after you deleted cbf.ini, the game shows a short code. Tell it to the owner of the leaderboard server, who can then allow that device. Keep the game open until then, because runs that are still waiting are lost when you close it."],
  ["How do I get new versions?", "The mod looks for one when the game starts and asks you in the main menu. Press Update, then restart the game. This works from version 1.5.1 on. The check downloads one small file from GitHub and sends nothing about you or your runs. You can turn it off with updates=0 in cbf.ini."],
  ["Can people still cheat?", "The server proves that the key times give that finish time. It can't tell whether a person or a bot pressed the keys. Names are not checked against Steam either."],
  ["My CBF time is lower than normal. Is that right?", "Yes. The normal game shows 14 to 27 ms more for the same run, because it checks the flag 60 times per second and then adds an estimate. CBF works out the moment you touched the flag."],
];

function Downloads() {
  const mine = guessSystem();
  return (
    <section id="download" className="bg-ledge-dark py-16 sm:py-20">
      <div className="wrap">
        <h2>Download version {VERSION}</h2>
        <p className="mt-3 max-w-2xl">On a computer, unpack the zip, close Exoracer and run the installer inside. On a phone, open the file and follow its three steps. The leaderboard server is set up already.</p>
        <ul className="mt-8 grid gap-4 sm:grid-cols-2 lg:grid-cols-4">
          {Object.entries(SYSTEMS).map(([id, s]) => (
            <li key={id} className="flex flex-col rounded-lg bg-night p-6">
              <h3 className="text-2xl">{s.name}</h3>
              <p className="mt-1 mb-6 text-mist">{id === "linux" ? "For the Linux version and Proton. " : id === "mac" ? "Untested on a real Mac. " : id === "android" ? "Beta, untested on a real phone. " : ""}{s.size}</p>
              <a href={download(id)} className={"btn mt-auto " + (id === mine ? "bg-press text-night hover:bg-white" : "bg-dusk hover:bg-ledge")}>Download</a>
              <a href={`${GUIDE}#${id}`} className="link mt-3 self-center py-2">How to install it</a>
            </li>
          ))}
        </ul>
        <p className="mt-6 text-[15px]">The server's address is in the download, so anyone who has the mod can see it. <a className="underline underline-offset-4" href={REPO + "/releases/latest"}>Checksums and the server package</a> are on GitHub.</p>
      </div>
    </section>
  );
}

function Run() {
  const [play, setPlay] = useState(() => !matchMedia("(prefers-reduced-motion: reduce)").matches);
  return (
    <figure>
      <img src={play ? run : still} width="960" height="540" loading="lazy" className="h-auto w-full rounded-lg" alt="A run on the level Hard 1. At the end the game shows: CBF run verified, 11.626s, rank number 1." />
      <figcaption className="mt-3 flex flex-wrap items-center justify-between gap-3 text-[15px] text-mist"><span className="max-w-2xl">Hard 1 with CBF, played by the test script. I cut the wait for the server's answer.</span><button type="button" className="link min-h-11 px-1" onClick={() => setPlay(!play)}>{play ? "Stop" : "Play"}</button></figcaption>
    </figure>
  );
}

function Home() {
  const mine = guessSystem();
  return (
    <>
      <Header />
      <main>
        <section className="wrap grid items-end gap-x-12 gap-y-6 pt-10 pb-8 lg:grid-cols-[1.15fr_1fr] lg:pt-12">
          <h1 className="text-[2.6rem] sm:text-6xl">Click between frames for Exoracer</h1>
          <div><p className="max-w-2xl text-lg text-mist">Exoracer checks your jump button 60 times per second. This mod checks it 480 times per second, and gives those runs their own leaderboard.</p>
          <div className="mt-5 flex flex-wrap gap-3">
            <a href={mine ? download(mine) : "#download"} className="btn bg-press text-night hover:bg-white">{mine ? `Download for ${SYSTEMS[mine].name}` : "Download"}</a>
            <a href={GUIDE + (mine ? "#" + mine : "")} className="btn bg-dusk hover:bg-ledge-dark">Install guide</a>
          </div></div>
        </section>
        <PressDemo />
        <Ledge />

        <section id="how" className="wrap grid gap-x-14 gap-y-6 py-20 md:grid-cols-[1fr_1.25fr]">
          <h2>How it works</h2>
          <div className="space-y-5">
            <p>The game moves everything in steps of 16.7 ms. Press between two steps and it waits for the next one, so the same jump can come out 1 ms late or 16 ms late.</p>
            <p>When you press inside a step, the mod splits that step close to your press. The game's own physics code runs the first part, then your jump, then the second part. Friction, water and fans get their share in each part, so clicking faster gives you no speed.</p>
            <p>CBF counts input 480 times per second. That gives you 8 moments in each step, about 2.1 ms apart, where the normal game has one. The server refuses runs with finer timing, so a mouse faster than 1000 Hz gives you no edge.</p>
          </div>
        </section>

        <section className="wrap pb-20"><Run /></section>

        <section className="bg-dusk py-20">
          <div className="wrap">
            <h2 className="max-w-2xl">What you see in the game</h2>
            <div className="mt-10 grid items-start gap-x-8 gap-y-12 md:grid-cols-2">
              <figure><img src={settings} width="1280" height="720" loading="lazy" className="h-auto w-full rounded-lg" alt="Settings, Game. The first row is a switch called Click between frames (CBF)." /><figcaption className="mt-4"><h3>A switch</h3><p className="mt-1 text-mist">Press F8 or use Settings &gt; Game. On a phone it is in Settings &gt; Advanced settings. It changes at your next attempt.</p></figcaption></figure>
              <figure><img src={board} width="1102" height="620" loading="lazy" className="h-auto w-full rounded-lg" alt="The leaderboard window with the tabs Season, Global, CBF and History." /><figcaption className="mt-4"><h3>A CBF tab</h3><p className="mt-1 text-mist">Season and Global stay the normal boards. The other players in this picture are made up.</p></figcaption></figure>
              <figure><img src={score} width="1280" height="720" loading="lazy" className="h-auto w-full rounded-lg" alt="The leaderboard window of the main menu. CBF playerscore is chosen in the list, with the scores for generation 1 below." /><figcaption className="mt-4"><h3>A playerscore</h3><p className="mt-1 text-mist">In the main menu, open Leaderboard and choose CBF playerscore. Every official level gives up to 1000 points. Press a player to see them level by level. These players are made up too.</p></figcaption></figure>
              <figure><img src={verified} width="960" height="540" loading="lazy" className="h-auto w-full rounded-lg" alt="Finish screen with the message: CBF run verified, 11.626s, rank number 1." /><figcaption className="mt-4"><h3>Your rank after a run</h3><p className="mt-1 text-mist">The server answers while you are still on the finish screen.</p></figcaption></figure>
              <figure><img src={rejected} width="960" height="540" loading="lazy" className="h-auto w-full rounded-lg" alt="Finish screen with the message: CBF run rejected, these inputs are a copy of another player's run." /><figcaption className="mt-4"><h3>A reason when it says no</h3><p className="mt-1 text-mist">This run used a copy of another player's key times.</p></figcaption></figure>
              <figure><img src={chess} width="1280" height="720" loading="lazy" className="h-auto w-full rounded-lg" alt="A chess level. The board is in the middle, with the other side above it and three buttons below." /><figcaption className="mt-4"><h3>Levels for several players</h3><p className="mt-1 text-mist">Turn on Settings, Game, Advanced editor, and your scripts can connect players, save data and run on the server. This chess level does all of that. Play such levels under Advanced in the level browser. <a href={`${REPO}/blob/main/docs/ADVANCED-EDITOR.md`} className="underline underline-offset-4 hover:text-white">Guide for level makers</a></p></figcaption></figure>
            </div>
          </div>
        </section>
        <Ledge spikes={[20, 21, 70, 71, 72]} />

        <section className="wrap py-20">
          <h2>How the server checks a run</h2>
          <ol className="mt-10 grid gap-x-8 gap-y-8 sm:grid-cols-2 lg:grid-cols-4">
            {CHECK.map(([t, d], i) => <li key={t} className="border-t-4 border-boost pt-4"><span className="font-display text-boost">Step {i + 1}</span><h3 className="mt-1">{t}</h3><p className="mt-2 text-mist">{d}</p></li>)}
          </ol>
        </section>

        <Downloads />

        <section className="wrap py-20">
          <h2>What I tested</h2>
          <dl className="mt-8 divide-y-2 divide-dusk">{TESTED.map(([t, d]) => <div key={t} className="grid gap-x-10 gap-y-1 py-5 md:grid-cols-[1fr_2fr]"><dt className="font-display text-xl font-bold">{t}</dt><dd className="text-mist">{d}</dd></div>)}</dl>
          <p className="mt-6 max-w-3xl text-mist">All of it on game version 2.9.8 (Steam build 27271426), without a login. If a game update changes the physics code, the mod switches itself off and you play the normal game until I release a new version. The mod tells you in the menu when it is there.</p>
        </section>

        <section className="wrap">
          <h2>Questions</h2>
          <div className="mt-8 divide-y-2 divide-dusk border-y-2 border-dusk">
            {FAQ.map(([q, a]) => <details key={q} className="group"><summary className="flex min-h-14 cursor-pointer list-none items-center justify-between gap-4 py-3 font-display text-lg font-semibold hover:text-boost">{q}<svg width="18" height="18" viewBox="0 0 18 18" className="shrink-0 transition-transform group-open:rotate-90" aria-hidden="true"><path d="M5 2l9 7-9 7z" fill="var(--color-boost)" /></svg></summary><p className="max-w-3xl pb-5 text-mist">{a}</p></details>)}
          </div>
          <p className="mt-6 text-mist">Want your own leaderboard? <a className="link" href={REPO + "#host-your-own-server"}>The README explains how to host the server.</a></p>
        </section>
      </main>
      <Footer />
    </>
  );
}
createRoot(document.getElementById("root")).render(<Home />);
