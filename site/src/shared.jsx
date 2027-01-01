import { useEffect, useState } from "react";

export const REPO = "https://github.com/gmi/ExoCBF";
export const VERSION = "1.5.5";
export const HOME = import.meta.env.BASE_URL;
export const GUIDE = HOME + "install/";
export const SYSTEMS = {
  windows: { name: "Windows", file: "ExoCBF-windows.zip", size: "0.2 MB" },
  linux: { name: "Linux", file: "ExoCBF-linux.zip", size: "0.5 MB" },
  mac: { name: "Mac", file: "ExoCBF-mac.zip", size: "0.3 MB" },
  android: { name: "Android", file: "ExoCBF-android.apk", size: "0.6 MB" },
};
export const download = (id) => `${REPO}/releases/latest/download/${SYSTEMS[id].file}`;

export function guessSystem() {
  const ua = navigator.userAgent;
  if (/iPhone|iPad/.test(ua)) return null;
  if (/Android/.test(ua)) return "android";
  return /Mac/.test(ua) ? "mac" : /Linux|X11/.test(ua) ? "linux" : "windows";
}

export function Header() {
  return (
    <header className="sticky top-0 z-20 border-b-2 border-ledge-dark bg-night">
      <nav className="wrap flex min-h-16 flex-wrap items-center gap-x-6 gap-y-1 py-2" aria-label="Main">
        <a href={HOME} className="mr-auto flex items-center gap-2.5 font-display text-xl font-bold"><img src={HOME + "player.png"} alt="" width="34" height="34" />ExoCBF</a>
        <a href={HOME + "#how"} className="hidden py-2 text-mist hover:text-white sm:block">How it works</a>
        <a href={GUIDE} className="py-2 text-mist hover:text-white">Install</a>
        <a href={REPO} className="py-2 text-mist hover:text-white">GitHub</a>
      </nav>
    </header>
  );
}

/* A ledge from the game with spikes on it. The page stands on these. */
export function Ledge({ spikes = [12, 13, 14, 62, 63] }) {
  return (
    <svg className="block h-10 w-full" viewBox="0 0 1200 40" preserveAspectRatio="xMidYMax slice" aria-hidden="true">
      {spikes.map((s) => <path key={s} d={`M${s * 14} 28l7-16 7 16z`} fill="var(--color-spike)" />)}
      <rect y="28" width="1200" height="12" fill="var(--color-ledge)" /><rect y="26" width="1200" height="3" fill="var(--color-ledge-dark)" />
    </svg>
  );
}

export function Footer() {
  return (
    <footer className="mt-24">
      <div className="wrap flex justify-end">
        <svg width="74" height="92" viewBox="0 0 74 92" className="-mb-px mr-6 sm:mr-24" role="img" aria-label="Finish flag"><rect x="14" y="6" width="5" height="86" fill="#fff" /><path d="M19 9h44l-11 14 11 14H19z" fill="var(--color-boost)" /></svg>
      </div>
      <div className="bg-ledge-dark">
        <div className="wrap grid gap-8 py-10 sm:grid-cols-[1.6fr_1fr_1fr]">
          <p className="max-w-md text-[15px]">A fan project with no connection to the makers of Exoracer. You need your own copy of the game from <a className="underline underline-offset-4" href="https://store.steampowered.com/app/2845120/">Steam</a> or <a className="underline underline-offset-4" href="https://play.google.com/store/apps/details?id=com.nyanstudio.exoracer">Google Play</a>. The downloads contain no game files. The player artwork on this site comes from Exoracer, used with permission.</p>
          <ul className="space-y-1">{Object.entries(SYSTEMS).map(([id, s]) => <li key={id}><a className="inline-block py-1 underline-offset-4 hover:underline" href={download(id)}>Download for {s.name}</a></li>)}</ul>
          <ul className="space-y-1">
            <li><a className="inline-block py-1 underline-offset-4 hover:underline" href={GUIDE}>Install guide</a></li>
            <li><a className="inline-block py-1 underline-offset-4 hover:underline" href={REPO + "/releases"}>All versions</a></li>
            <li><a className="inline-block py-1 underline-offset-4 hover:underline" href={REPO + "/issues"}>Report a problem</a></li>
          </ul>
        </div>
      </div>
    </footer>
  );
}

export function Command({ children }) {
  const [copied, setCopied] = useState(false);
  useEffect(() => { if (copied) { const t = setTimeout(() => setCopied(false), 1600); return () => clearTimeout(t); } }, [copied]);
  return (
    <div className="mt-3 flex items-stretch overflow-hidden rounded-md bg-black/45">
      <pre className="min-w-0 flex-1 overflow-x-auto px-4 py-3 text-[15px]"><code>{children}</code></pre>
      <button type="button" className="min-w-20 bg-dusk px-4 font-display font-semibold hover:bg-ledge-dark" onClick={() => navigator.clipboard?.writeText(children).then(() => setCopied(true))}>{copied ? "Copied" : "Copy"}</button>
    </div>
  );
}
