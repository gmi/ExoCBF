import { useEffect, useState } from "react";
import { createRoot } from "react-dom/client";
import "./site.css";
import { Command, download, Footer, guessSystem, Header, REPO, SYSTEMS } from "./shared.jsx";
import first from "./img/first-launch.webp";
import firstPhone from "./img/android-first-launch.webp";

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
      ["Answer the question about precise input", <>You can answer <K>N</K>. With <K>y</K> the mod reads the time of each press from the kernel, and it needs your sudo password once. CBF rounds to 2.1 ms either way, so the difference is small. The catch: other programs you run can then read your keyboard and mouse too, even in the background.</>],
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
  android: {
    note: "This is a beta. I tested it on a virtual phone, and nobody has tried it on a real one yet. You need Android 9 or newer, a 64-bit phone and Exoracer 2.9.8 from Google Play.",
    steps: [
      ["Link your account to an email address", <>You do this in the settings of the normal game. The copy you make in step 3 has a different signature, so the login with Google Play may not work in it. If you play as a guest and don't link the account, you lose it in step 4.</>],
      ["Open the file on your phone", <>Download <K>ExoCBF-android.apk</K> on the phone itself and open it. Android asks you to allow installs from your browser.</>],
      ["Make the copy", <>Open the ExoCBF app and tap <b>Make the copy</b>. It reads the Exoracer on your phone and puts the mod in a copy of it. The normal game stays as it is for now.</>],
      ["Uninstall the normal game", <>Android does not let the copy replace the Google Play version, so the app asks you to uninstall it.</>],
      ["Install the copy", <><p>Allow ExoCBF to install apps, go back and tap <b>Install Exoracer with ExoCBF</b>.</p><p className="mt-3">Google Play Protect may say that it has not seen this app before, because the copy was made on your phone. You can let it scan the copy, or choose <b>More details</b>, then <b>Install without scanning</b>.</p></>],
      ["Start Exoracer and log in", <>Use the email address from step 1.</>],
    ],
    remove: <p>Uninstall Exoracer and install it from Google Play again. Then you can uninstall the ExoCBF app too.</p>,
  },
};
const HELP_PHONE = [
  ["The game starts, but I see no CBF message", <>The message appears once, the first time you reach the main menu. Look in Settings &gt; Advanced settings for the switch.</>],
  ["There is a game update", <>Google Play can't update the copy. Uninstall Exoracer, install it from Google Play, then open the ExoCBF app and make a new copy. If the app says that it does not support this version, you need a new version of the mod.</>],
  ["There is a new version of the mod", <>The game tells you in the main menu. Tap <b>Update</b> there, then <b>Update</b> in the ExoCBF app. Open the app again afterwards and tap <b>Update</b> once more, so that the new version gets into the game. You keep your login and your settings. If you have version 1.5.0, download the new file by hand once.</>],
  ["Android says the app was not installed", <>Android may still keep a part of the normal Exoracer, for example when the app was archived. ExoCBF 1.5.4 shows a button that removes it. If Android refuses the copy again after that, another Exoracer is in Secure Folder, Dual apps, a private space, a work profile or another user of the phone. Uninstall it there too.</>],
  ["The login does not work", <>Log in with an email address. If you only used Google Play before, go back to the normal game, link an email address there and make the copy again.</>],
  ["Something else is wrong", <><a className="link" href={REPO + "/issues"}>Report the problem on GitHub.</a> Write down your phone model, your Android version and what you saw.</>],
];
const HELP = (g) => [
  ["The game starts, but I see no CBF message", <>The message appears once, the first time you reach the main menu. Look in Settings &gt; Game for the switch. If it is missing, run the installer again and check that it names the right game folder.</>],
  ["The mod stopped working after a game update", <>Run the installer again, because Steam can put the original files back. If the update changed the game's physics code, you need a new version of the mod. A message in the main menu tells you when there is one.</>],
  ["It says my run needs a newer version", <>Restart the game and press <b>Update</b> in the message. If you have version 1.5.0 or older, download the zip again and run the installer over the old one. You keep your settings.</>],
  ["It says my game version differs from the server's", <>Let Steam update Exoracer. Right after an update the server may need some time to catch up.</>],
  ["Something else is wrong", <>Open <K>cbf.log</K>. You find it here: {g.files} Then <a className="link" href={REPO + "/issues"}>report the problem on GitHub</a> and paste the log. Leave out <K>cbf.ini</K>, because it holds your secret key for the leaderboard.</>],
];
const fromHash = () => { const h = location.hash.slice(1); return SYSTEMS[h] ? h : null; };

function Install() {
  const [os, setOs] = useState(() => fromHash() || guessSystem() || "windows"), g = GUIDES[os], phone = os === "android";
  useEffect(() => { const f = () => fromHash() && setOs(fromHash()); addEventListener("hashchange", f); return () => removeEventListener("hashchange", f); }, []);
  const pick = (id) => { setOs(id); history.replaceState(null, "", "#" + id); };
  return (
    <>
      <Header />
      <main className="wrap pt-12 sm:pt-16">
        <h1 className="text-[2.6rem] sm:text-6xl">Install ExoCBF</h1>
        <p className="mt-4 max-w-2xl text-lg text-mist">You need your own copy of Exoracer and a few minutes. Pick your system.</p>
        <div className="mt-8 grid max-w-2xl grid-cols-2 gap-2 sm:grid-cols-4" role="group" aria-label="Your system">
          {Object.entries(SYSTEMS).map(([id, s]) => <button key={id} type="button" aria-pressed={os === id} onClick={() => pick(id)} className={"btn px-2 " + (os === id ? "bg-ledge" : "bg-dusk text-mist hover:text-white")}>{s.name}</button>)}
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
            {phone ? <img src={firstPhone} width="540" height="1200" className="h-auto w-full max-w-64 rounded-lg" alt="The main menu on a phone with a message: Click between frames (CBF) is ON. To turn it on or off, use the switch in Settings, Advanced settings." />
              : <img src={first} width="1280" height="720" className="h-auto w-full rounded-lg" alt="The main menu with a message: Click between frames (CBF) is ON. To turn it on or off, press F8 or use the switch in Settings, Game." />}
            <h2 className="mt-5 text-2xl sm:text-2xl">Check that it worked</h2>
            <p className="mt-2 text-mist">You see this message the first time you reach the main menu. Finish a level with CBF on, wait for "CBF run verified", then open the leaderboard and choose the CBF tab.</p>
          </aside>
        </div>

        <section className="mt-20"><h2>If something goes wrong</h2>
          <dl className="mt-6 divide-y-2 divide-dusk">{(phone ? HELP_PHONE : HELP(g)).map(([q, a]) => <div key={q} className="grid gap-x-10 gap-y-1 py-5 md:grid-cols-[1fr_1.7fr]"><dt className="font-display text-lg font-semibold">{q}</dt><dd className="min-w-0 text-mist">{a}</dd></div>)}</dl>
        </section>
        <section className="mt-16 max-w-3xl"><h2>Remove the mod</h2><div className="mt-4 text-mist">{g.remove}</div><p className="mt-3 text-mist">This puts the original game back. If you only want normal input for a while, {phone ? "turn off the switch in Settings > Advanced settings" : "press F8 in the game"}.</p></section>
      </main>
      <Footer />
    </>
  );
}
createRoot(document.getElementById("root")).render(<Install />);
