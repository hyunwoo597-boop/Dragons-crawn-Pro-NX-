import { validate, EDITION, scoreLimits, BOARDS } from "./validation.js";
import { adminPage, adminAuthorized, adminResponse, adminCommand } from "./admin.js";
const RANK_LIMIT = 10;
export default {
  async fetch(request, env) {
    const path = new URL(request.url).pathname;
    if (path === "/health") return Response.json({ edition: EDITION, verified: false });
    if (path === "/admin" && request.method === "GET") return adminPage();
    if (path === "/admin/api") {
      if (request.method !== "POST") return adminResponse({error:"method"},405);
      if (!env.LEADERBOARD_ADMIN_TOKEN || env.LEADERBOARD_ADMIN_TOKEN.length < 32)
        return adminResponse({error:"not_configured"},503);
      if (!await adminAuthorized(request,env.LEADERBOARD_ADMIN_TOKEN))
        return adminResponse({error:"unauthorized"},401);
      return env.SWITCH_BOARD.get(env.SWITCH_BOARD.idFromName("switch-beta-v1")).fetch(request);
    }
    if (path !== "/leaderboard" || request.headers.get("Upgrade")?.toLowerCase() !== "websocket") return new Response("Not found", {status:404});
    return env.SWITCH_BOARD.get(env.SWITCH_BOARD.idFromName("switch-beta-v1")).fetch(request);
  }
};
export class SwitchBoard {
  constructor(ctx, env = {}) {
    this.ctx = ctx; this.sql = ctx.storage.sql; this.env = env;
    this.sql.exec("CREATE TABLE IF NOT EXISTS accounts(id TEXT PRIMARY KEY, secret_hash TEXT NOT NULL, changed INTEGER NOT NULL)");
    this.sql.exec("CREATE TABLE IF NOT EXISTS scores(account TEXT NOT NULL, board TEXT NOT NULL, name TEXT NOT NULL, ms INTEGER NOT NULL, updated INTEGER NOT NULL, PRIMARY KEY(account, board))");
    if (!this.sql.exec("PRAGMA table_info(scores)").toArray().some(column=>column.name==="klass"))
      this.sql.exec("ALTER TABLE scores ADD COLUMN klass INTEGER");
    if (!this.sql.exec("PRAGMA table_info(scores)").toArray().some(column=>column.name==="earned"))
      this.sql.exec("ALTER TABLE scores ADD COLUMN earned TEXT");
    this.sql.exec("CREATE INDEX IF NOT EXISTS score_rank ON scores(board,ms,updated,account)");
    this.sql.exec("CREATE TABLE IF NOT EXISTS rates(ip TEXT PRIMARY KEY, stamp INTEGER NOT NULL)");
    this.sql.exec("CREATE TABLE IF NOT EXISTS bans(account TEXT PRIMARY KEY, reason TEXT NOT NULL, created INTEGER NOT NULL)");
    // Clean up legacy lower-ranked records on the first request after deployment.
    this.ctx.storage.transactionSync(() => this.pruneScores());
  }
  pruneScores() {
    // Both ranking directions use the existing deterministic tie break.
    // Only scores are removed; authentication and abuse controls are independent.
    for (const board of BOARDS) {
      const order = scoreLimits.has(board) ? "ms DESC,updated,account" : "ms,updated,account";
      this.sql.exec(`DELETE FROM scores WHERE board=? AND account NOT IN (SELECT account FROM scores WHERE board=? ORDER BY ${order} LIMIT ?)`,board,board,RANK_LIMIT);
    }
  }
  async fetch(request) {
    if (new URL(request.url).pathname === "/admin/api") {
      if (request.method !== "POST" || !await adminAuthorized(request,this.env.LEADERBOARD_ADMIN_TOKEN))
        return adminResponse({error:"unauthorized"},401);
      try {
        if (!request.headers.get("Content-Type")?.startsWith("application/json")) return adminResponse({error:"invalid"},400);
        const reader=request.body?.getReader(); if(!reader) return adminResponse({error:"invalid"},400);
        const decoder=new TextDecoder(); let body="",size=0;
        while(true){const {value,done}=await reader.read();if(done)break;size+=value.byteLength;if(size>8192){await reader.cancel();return adminResponse({error:"too_large"},413);}body+=decoder.decode(value,{stream:true});}
        body+=decoder.decode();
        const result=this.ctx.storage.transactionSync(()=>adminCommand(this.sql,JSON.parse(body)));
        return adminResponse(result,result.error?400:200);
      } catch {return adminResponse({error:"request_failed"},400);}
    }
    const pair = new WebSocketPair(), client = pair[0], server = pair[1];
    const ip = request.headers.get("CF-Connecting-IP") || "unknown";
    server.accept();
    let used = false;
    server.addEventListener("message", async event => {
      if (used) { server.close(1008,"one request"); return; }
      used = true;
      let m;
      try {
        if (typeof event.data !== "string" || event.data.length > 8192) throw Error("size");
        m = JSON.parse(event.data);
        if (!validate(m)) { server.send(JSON.stringify({re:Number.isSafeInteger(m?.seq)?m.seq:0,code:"invalid"})); server.close(); return; }
        const result = await this.handle(m, ip);
        server.send(JSON.stringify({re:m.seq,...result}));
        server.close(1000,"done");
      } catch { try { server.send(JSON.stringify({re:Number.isSafeInteger(m?.seq)?m.seq:0,code:"unavailable"})); server.close(); } catch {} }
    });
    return new Response(null,{status:101,webSocket:client});
  }
  async handle(m, ip) {
    const now = Date.now();
    const list = () => this.sql.exec(scoreLimits.has(m.board) ? "SELECT name,COALESCE(klass,-1) AS klass,ms AS score,earned FROM scores WHERE board=? ORDER BY ms DESC,updated,account LIMIT 10" : "SELECT name,COALESCE(klass,-1) AS klass,ms FROM scores WHERE board=? ORDER BY ms,updated,account LIMIT 10",m.board).toArray().map(row=>row.earned ? {...row,earned:JSON.parse(row.earned)} : row);
    if (m.op === "list") return {code:"ok",rows:list()};
    const bytes = await crypto.subtle.digest("SHA-256",new TextEncoder().encode(m.secret));
    const hash = Array.from(new Uint8Array(bytes),x=>x.toString(16).padStart(2,"0")).join("");
    return this.ctx.storage.transactionSync(() => {
      const account = this.sql.exec("SELECT secret_hash,changed FROM accounts WHERE id=?",m.account).toArray()[0];
      if (account && account.secret_hash !== hash) return {code:"unauthorized"};
      if (m.op === "publish" && this.sql.exec("SELECT account FROM bans WHERE account=?",m.account).toArray().length)
        return {code:"unauthorized"};
      if (!account && m.op === "remove") return {code:"ok",rows:list()};
      if (account && m.op === "publish" && now-account.changed < 30000) {
        const saved = this.sql.exec("SELECT board,name,klass,ms,earned FROM scores WHERE account=?",m.account).toArray();
        const values = new Map(m.entries.map(e=>[e.board,e]));
        if (saved.length === values.size && saved.every(row=>row.name === m.name && values.has(row.board) && (values.get(row.board).score ?? values.get(row.board).ms) === row.ms && (values.get(row.board).klass ?? null) === row.klass && (values.get(row.board).earned ? JSON.stringify(values.get(row.board).earned) : null) === row.earned))
          return {code:"ok",rows:list()};
        return {code:"record_cooldown"};
      }
      this.sql.exec("DELETE FROM rates WHERE stamp<?",now-60000);
      if (m.op === "publish") {
        // Keyed by network and account: players behind one address (a home router, a carrier NAT) no longer share
        // one 2-second slot. One address may still publish for at most 16 accounts a minute.
        const key = ip + "|" + m.account, prefix = ip + "|";
        const rate = this.sql.exec("SELECT stamp FROM rates WHERE ip=?",key).toArray()[0];
        if (rate && now-rate.stamp<2000) return {code:"network_cooldown"};
        if (!rate && this.sql.exec("SELECT COUNT(*) AS n FROM rates WHERE substr(ip,1,?)=?",prefix.length,prefix).one().n>=16)
          return {code:"network_cooldown"};
        if (!account && this.sql.exec("SELECT COUNT(*) AS n FROM accounts").one().n>=5000) return {code:"board_full"};
        this.sql.exec("INSERT INTO rates(ip,stamp) VALUES(?,?) ON CONFLICT(ip) DO UPDATE SET stamp=excluded.stamp",key,now);
      }
      if (!account) this.sql.exec("INSERT INTO accounts VALUES(?,?,?)",m.account,hash,now);
      else this.sql.exec("UPDATE accounts SET changed=? WHERE id=?",now,m.account);
      this.sql.exec("DELETE FROM scores WHERE account=?",m.account);
      if (m.op === "publish") for (const e of m.entries)
        this.sql.exec("INSERT INTO scores(account,board,name,ms,updated,klass,earned) VALUES(?,?,?,?,?,?,?)",m.account,e.board,m.name,scoreLimits.has(e.board) ? e.score : e.ms,now,e.klass ?? null,e.earned ? JSON.stringify(e.earned) : null);
      // The insert and eviction commit together: no committed lower-ranked score survives.
      if (m.op === "publish") this.pruneScores();
      return {code:"ok",rows:list()};
    });
  }
}
