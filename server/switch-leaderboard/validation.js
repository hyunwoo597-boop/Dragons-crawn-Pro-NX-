// Local record beta: never label client-supplied times as verified.
export const EDITION = "dqp-nx-beta-1";
export const BOARDS = new Set("harpy wyvern doom_beetle golem gazer pirates minotaur vampire warlock medusa wraith killer_rabbit kraken cyclops chimera gargoyle_gate red_dragon arch_demon ancient_dragon demon_king @fight_all @character @combat @trophy".split(" "));
export const scoreLimits = new Map([["@character",20],["@combat",2147483647],["@trophy",128]]);
export function validate(m) {
  if (!m || typeof m !== "object" || m.edition !== EDITION || !Number.isSafeInteger(m.seq) || m.seq < 1 ||
      !BOARDS.has(m.board) || !["list","publish","remove"].includes(m.op)) return false;
  if (m.op === "list") return true;
  if (typeof m.account !== "string" || !/^[1-9][0-9]{0,18}$/.test(m.account) ||
      typeof m.secret !== "string" || !/^[a-f0-9]{64}$/.test(m.secret)) return false;
  if (m.op === "remove") return true;
  if (typeof m.name !== "string" || !/^[A-Za-z0-9_-]{1,16}$/.test(m.name) ||
      !Array.isArray(m.entries) || m.entries.length < 1 || m.entries.length > BOARDS.size) return false;
  const seen = new Set();
  for (const e of m.entries) {
    if (!e || !BOARDS.has(e.board) || seen.has(e.board)) return false;
    if ("earned" in e && (e.board !== "@trophy" || !Array.isArray(e.earned) ||
        e.earned.length !== e.score || e.earned.length > 128 ||
        !e.earned.every((id,i)=>Number.isInteger(id) && id>=0 && id<128 && (!i || e.earned[i-1]<id)))) return false;
    if ("klass" in e && (!Number.isInteger(e.klass) || e.klass < 0 || e.klass > 5 || e.board==="@combat" || e.board==="@trophy")) return false;
    if (scoreLimits.has(e.board)) {
      if (!Number.isSafeInteger(e.score) || e.score < 1 || e.score > scoreLimits.get(e.board) || "ms" in e) return false;
    } else if (!Number.isSafeInteger(e.ms) || e.ms < 1000 || e.ms > 86400000 || "score" in e) return false;
    seen.add(e.board);
  }
  return true;
}
