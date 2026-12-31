import { useEffect, useState } from "react";
import { createRoot } from "react-dom/client";
import "./site.css";
import { Command, download, Footer, guessSystem, Header, REPO, SYSTEMS } from "./shared.jsx";
import first from "./img/first-launch.webp";

const K = ({ children }) => <code className="rounded bg-dusk px-1.5 py-0.5 text-[0.94em] break-words">{children}</code>;
const GUIDES = {
  windows: {
    note: "I tested this version under Wine on Linux. Nobody has tried it on a Windows PC yet, so tell me if a step does not match what you see.",
    steps: [
      ["Unpack the zip", <>Right-click <K>ExoCBF-windows.zip</K> in your Downloads folder and choose <b>Extract All</b>. The installer can't work from inside the zip.</>],
      ["Close Exoracer", <>Steam can stay open.</>],
      ["Run the installer", <>Open the new folder and double-click <K>install-windows.bat</K>. Windows may show a blue "Windows protected your PC" window, because I have not signed the file. Click <b>More info</b>, then <b>Run anyway</b>. The installer finds the game by itself and says "ExoCBF is installed".</>],
      ["Start Exoracer from Steam", <>Start it the way you always do.</>],
    ],
    remove: <><p>Open the unpacked folder, click the address bar, type <K>cmd</K> and press Enter. Then run:</p><Command>install-windows.bat uninstall</Command></>,
    files: <>The game folder. In Steam, right-click Exoracer, then Manage &gt; Browse local files.</>,
  },
  linux: {
    note: "This works for the Linux version of the game and for the Windows version under Proton. The installer finds out which one you have.",
    steps: [
      ["Close Exoracer", <>If you use Proton, start the game once before you install the mod, so that Steam creates its Proton folder.</>],
      ["Unpack the zip and run the installer", <><p>Open a terminal and paste this. Change the folder if you saved the zip somewhere else.</p><Command>cd ~/Downloads && unzip -o ExoCBF-linux.zip && ./ExoCBF-linux/install-linux.sh</Command></>],
      ["Choose your input", <>The installer asks about precise input. Answer <K>y</K> and the mod reads the time of each press from the kernel, at the full rate of your device. It needs your sudo password once. The catch: other programs you run can then read your keyboard and mouse too, even in the background. Answer <K>N</K> and the mod uses key times from the desktop, which are less exact.</>],
      ["Start Exoracer from Steam", <>If the installer told you to log out first, do that before you play.</>],
    ],
    remove: <Command>~/Downloads/ExoCBF-linux/install-linux.sh --uninstall</Command>,
    files: <>The game folder. In Steam, right-click Exoracer, then Manage &gt; Browse local files.</>,
  },
  mac: {
    note: "Nobody has started this version on a Mac yet. The installer keeps a copy of the original file, so you can go back.",
    steps: [
      ["Unpack the zip", <>Safari does this for you. If you see <K>ExoCBF-mac.zip</K> in Downloads, double-click it.</>],
      ["Close Exoracer", <>Steam can stay open.</>],
      ["Run the installer in Terminal", <><p>Open Terminal, paste this and press Enter:</p><Command>bash ~/Downloads/ExoCBF-mac/install-mac.sh</Command><p className="mt-3">On a Mac with an Apple chip it may offer to install Rosetta, which Apple provides for free. The mod needs it.</p><p className="mt-3">If it says that macOS did not allow changing the game, open System Settings &gt; Privacy &amp; Security &gt; App Management, turn on Terminal and run the command again.</p></>],
      ["Start Exoracer from Steam", <>On some keyboards you have to press fn and F8 to switch CBF.</>],
    ],
    remove: <Command>bash ~/Downloads/ExoCBF-mac/install-mac.sh --uninstall</Command>,
    files: <>The folder <K>Library/Application Support/ExoCBF</K> in your home folder. In Finder, choose Go &gt; Go to Folder and paste <K>~/Library/Application Support/ExoCBF</K>.</>,
  },
};
const HELP = (g) => [
  ["The game starts, but I see no CBF message", <>The message appears once, the first time you reach the main menu. Look in Settings &gt; Game for the switch. If it is missing, run the installer again and check that it names the right game folder.</>],
  ["The mod stopped working after a game update", <>Run the installer again, because Steam can put the original files back. If the update changed the game's physics code, you need a new version of the mod.</>],
  ["It says my run needs a newer version", <>Download the zip again and run the installer over the old one. You keep your settings.</>],
  ["It says my game version differs from the server's", <>Let Steam update Exoracer. Right after an update the server may need some time to catch up.</>],
  ["Something else is wrong", <>Open <K>cbf.log</K>. You find it here: {g.files} Then <a className="link" href={REPO + "/issues"}>report the problem on GitHub</a> and paste the log. Leave out <K>cbf.ini</K>, because it holds your secret key for the leaderboard.</>],
];
const fromHash = () => { const h = location.hash.slice(1); return SYSTEMS[h] ? h : null; };

function Install() {
  const [os, setOs] = useState(() => fromHash() || guessSystem() || "windows"), g = GUIDES[os];
  useEffect(() => { const f = () => fromHash() && setOs(fromHash()); addEventListener("hashchange", f); return () => removeEventListener("hashchange", f); }, []);
  const pick = (id) => { setOs(id); history.replaceState(null, "", "#" + id); };
  return (
    <>
      <Header />
      <main className="wrap pt-12 sm:pt-16">
        <h1 className="text-[2.6rem] sm:text-6xl">Install ExoCBF</h1>
        <p className="mt-4 max-w-2xl text-lg text-mist">You need Exoracer from Steam and a few minutes. Pick your system.</p>
        <div className="mt-8 flex max-w-xl gap-2" role="group" aria-label="Your system">
          {Object.entries(SYSTEMS).map(([id, s]) => <button key={id} type="button" aria-pressed={os === id} onClick={() => pick(id)} className={"btn flex-1 px-2 " + (os === id ? "bg-ledge" : "bg-dusk text-mist hover:text-white")}>{s.name}</button>)}
        </div>

        <div className="mt-10 grid gap-x-14 gap-y-10 lg:grid-cols-[1.5fr_1fr]">
          <div>
            <p className="max-w-2xl rounded-md bg-dusk px-5 py-4">{g.note}</p>
            <a href={download(os)} className="btn mt-6 bg-press text-night hover:bg-white">Download {SYSTEMS[os].file}</a>
            <ol className="mt-10 space-y-9">
              {g.steps.map(([t, d], i) => (
                <li key={os + i} className="grid grid-cols-[2.75rem_1fr] gap-x-4"><span className="flex h-11 w-11 items-center justify-center rounded-md bg-boost font-display text-xl font-bold text-night">{i + 1}</span><div className="min-w-0"><h2 className="pt-2 text-2xl sm:text-2xl">{t}</h2><div className="mt-2 text-mist">{d}</div></div></li>
              ))}
            </ol>
          </div>
          <aside className="lg:pt-1">
            <img src={first} width="1280" height="720" className="h-auto w-full rounded-lg" alt="The main menu with a message: Click between frames (CBF) is ON. To turn it on or off, press F8 or use the switch in Settings, Game." />
            <h2 className="mt-5 text-2xl sm:text-2xl">Check that it worked</h2>
            <p className="mt-2 text-mist">You see this message the first time you reach the main menu. Finish a level with CBF on, wait for "CBF run verified", then open the leaderboard and choose the CBF tab.</p>
          </aside>
        </div>

        <section className="mt-20"><h2>If something goes wrong</h2>
          <dl className="mt-6 divide-y-2 divide-dusk">{HELP(g).map(([q, a]) => <div key={q} className="grid gap-x-10 gap-y-1 py-5 md:grid-cols-[1fr_1.7fr]"><dt className="font-display text-lg font-semibold">{q}</dt><dd className="min-w-0 text-mist">{a}</dd></div>)}</dl>
        </section>
        <section className="mt-16 max-w-3xl"><h2>Remove the mod</h2><div className="mt-4 text-mist">{g.remove}</div><p className="mt-3 text-mist">This puts the original game back. If you only want normal input for a while, press F8 in the game.</p></section>
      </main>
      <Footer />
    </>
  );
}
createRoot(document.getElementById("root")).render(<Install />);
