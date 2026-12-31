import { useCallback, useEffect, useRef, useState } from "react";
import player from "./img/player.png";

// One game step is 16.7 ms. Here it takes a second, so you can see where a press lands.
const STEPS = 5, STEP_MS = 1000 / 60, W = 1200, X0 = 150, STEP_W = (W - X0 - 30) / STEPS, AIR = 1.25, HEIGHT = 76;
const LANES = [{ name: "Normal", y: 142, color: "var(--color-spike)" }, { name: "With CBF", y: 296, color: "var(--color-boost)" }];
const SLOTS = 8, slot = (t) => Math.ceil(t * SLOTS - 1e-9) / SLOTS;      // CBF counts input 480 times per second: 8 slots per step
const x = (t) => X0 + t * STEP_W;
const lift = (t, jump) => (jump == null || t < jump || t > jump + AIR ? 0 : 4 * HEIGHT * ((t - jump) / AIR) * (1 - (t - jump) / AIR));

// The game's default player. Its body is a 128 px square with its centre at (139, 110); the tail and hair stick out.
const SIZE = 0.31;
function Player({ t, jump, y }) {
  const up = lift(t, jump), tilt = up ? -26 + 52 * ((t - jump) / AIR) : 0;
  return <g transform={`translate(${x(t)} ${y - up - 64 * SIZE}) rotate(${tilt}) scale(${SIZE})`}><image href={player} x="-139" y="-110" width="207" height="177" /></g>;
}
function Trail({ jump, y, now, color }) {
  if (jump == null || now <= jump) return null;
  const end = Math.min(now, jump + AIR), pts = Array.from({ length: 41 }, (_, i) => { const t = jump + ((end - jump) * i) / 40; return `${x(t).toFixed(1)},${(y - 19 - lift(t, jump)).toFixed(1)}`; });
  return <polyline points={pts.join(" ")} fill="none" stroke={color} strokeWidth="4" strokeDasharray="2 9" strokeLinecap="round" />;
}

export default function PressDemo() {
  const still = typeof matchMedia !== "undefined" && matchMedia("(prefers-reduced-motion: reduce)").matches;
  const [now, setNow] = useState(3.1), [press, setPress] = useState(1.3), [used, setUsed] = useState(false);
  const clock = useRef(0), pressed = useRef(null), box = useRef(null), usedRef = useRef(false);

  useEffect(() => {
    if (still) return;
    let raf, last = performance.now(), seen = true; const eye = new IntersectionObserver(([e]) => (seen = e.isIntersecting)); eye.observe(box.current);
    const tick = (n) => {
      const dt = Math.min(0.05, (n - last) / 1000); last = n;
      if (seen) {
        clock.current += dt;
        if (clock.current > STEPS + 0.7) { clock.current = 0; pressed.current = null; setPress(null); }
        setNow(Math.min(clock.current, STEPS));
        if (!usedRef.current && pressed.current == null && clock.current >= 1.3) { pressed.current = 1.3; setPress(1.3); }      // until you press, it shows an example
      }
      raf = requestAnimationFrame(tick);
    };
    raf = requestAnimationFrame(tick); return () => { cancelAnimationFrame(raf); eye.disconnect(); };
  }, [still]);
  const jump = useCallback(() => {
    usedRef.current = true; setUsed(true);
    if (still) { const t = 0.3 + Math.random() * 2.4; setPress(t); setNow(t + AIR); return; }
    let t = clock.current;
    if (t > STEPS - AIR - 1 || (pressed.current != null && t < pressed.current + AIR + 1)) { if (t <= STEPS - AIR - 1) return; clock.current = t = 0.02; }        // too late in the level: start again
    pressed.current = t; setPress(t);
  }, [still]);
  useEffect(() => {
    const key = (e) => { if (e.code !== "Space" || e.repeat || e.target.closest?.("a,button,input,summary,select")) return; const r = box.current.getBoundingClientRect(); if (r.bottom > 120 && r.top < innerHeight - 120) { e.preventDefault(); jump(); } };
    addEventListener("keydown", key); return () => removeEventListener("keydown", key);
  }, [jump]);

  const next = press == null ? null : Math.ceil(press + 1e-9), late = press == null ? null : (next - press) * STEP_MS;
  return (
    <figure ref={box} className="bg-dusk">
      <div className="wrap pt-5 pb-6">
        <div className="-mx-5 overflow-hidden sm:mx-0" onPointerDown={jump}>
          <svg viewBox={`0 0 ${W} 362`} className="block w-[190%] max-w-none cursor-pointer select-none sm:w-full" role="img" aria-label="Two lanes of a level. The same press makes the player in the normal lane jump at the next step, and the player in the CBF lane jump within 2.1 ms.">
            {Array.from({ length: STEPS * SLOTS + 1 }, (_, i) => <path key={'s' + i} d={`M${x(i / SLOTS)} ${LANES[1].y + 24}v7`} stroke="var(--color-boost)" strokeWidth="2" />)}
            {Array.from({ length: STEPS + 1 }, (_, i) => <g key={i}><path d={`M${x(i)} 34V322`} stroke="var(--color-ledge)" strokeWidth="2" strokeDasharray="3 8" /><text x={x(i)} y="350" fill="var(--color-mist)" fontSize="17" textAnchor="middle">{(i * STEP_MS).toFixed(1)} ms</text></g>)}
            {press != null && <g><path d={`M${x(press)} 34V322`} stroke="var(--color-press)" strokeWidth="4" /><text x={x(press)} y="24" fill="var(--color-press)" fontSize="19" fontWeight="700" textAnchor="middle">you press</text></g>}
            {LANES.map((l, i) => { const j = press == null ? null : i ? slot(press) : next; return (
              <g key={l.name}>
                <rect x={X0 - 40} y={l.y} width={W} height="22" fill="var(--color-ledge)" /><rect x={X0 - 40} y={l.y} width={W} height="4" fill="var(--color-ledge-dark)" />
                <text x="4" y={l.y - 8} fill="#fff" fontSize="22" fontWeight="700" fontFamily="var(--font-display)">{l.name}</text>
                {!i && press != null && now >= press && <path d={`M${x(press) + 4} ${l.y - 6}H${x(Math.min(now, next))}`} stroke={l.color} strokeWidth="5" />}
                <Trail jump={j} y={l.y} now={now} color="#fff" /><Player t={now} jump={j} y={l.y} />
              </g>); })}
          </svg>
        </div>
        <figcaption className="mt-4 flex flex-wrap items-center gap-x-6 gap-y-3">
          <button type="button" onPointerDown={(e) => { e.preventDefault(); jump(); }} onKeyDown={(e) => { if ((e.key === " " || e.key === "Enter") && !e.repeat) { e.preventDefault(); jump(); } }} className="btn bg-press text-night hover:bg-white">Press to jump</button>
          <span className="min-w-0 flex-1 basis-72 text-mist">{press == null ? "Press the button, tap the level or hit Space." : <><b className="text-white tabular-nums">{used ? "Your press" : "This press"}: the normal game jumps {late.toFixed(1)} ms late.</b> CBF: {((slot(press) - press) * STEP_MS).toFixed(1)} ms.</>} Slowed down 60 times.</span>
        </figcaption>
      </div>
    </figure>
  );
}
