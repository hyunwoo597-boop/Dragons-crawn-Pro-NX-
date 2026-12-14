import { BOARDS, scoreLimits } from "./validation.js";
const headers = {"Cache-Control":"no-store","X-Content-Type-Options":"nosniff","Referrer-Policy":"no-referrer","X-Frame-Options":"DENY"};
export function adminResponse(value,status=200){return Response.json(value,{status,headers});}
export async function adminAuthorized(request,token){
  if(typeof token!=="string"||token.length<32)return false;
  const v=request.headers.get("Authorization")||"";
  if(!v.startsWith("Bearer ")||v.length>1024)return false;
  const enc=new TextEncoder();
  const [a,b]=await Promise.all([crypto.subtle.digest("SHA-256",enc.encode(v.slice(7))),crypto.subtle.digest("SHA-256",enc.encode(token))]);
  const x=new Uint8Array(a),y=new Uint8Array(b);let diff=0;
  for(let i=0;i<x.length;i++)diff|=x[i]^y[i];return diff===0;
}
const idOk=id=>typeof id==="string"&&/^[1-9][0-9]{0,18}$/.test(id);
const invalid=()=>({error:"invalid"});
const all=(sql,q,...a)=>sql.exec(q,...a).toArray();
const num=(sql,q,...a)=>all(sql,q,...a)[0].n;
const scoreCols="account,board,name,ms,updated,klass,earned";
export function adminCommand(sql,m){
  if(!m||typeof m!=="object"||Array.isArray(m))return invalid();
  const stats=()=>({accounts:num(sql,"SELECT COUNT(*) AS n FROM accounts"),scores:num(sql,"SELECT COUNT(*) AS n FROM scores"),banned:num(sql,"SELECT COUNT(*) AS n FROM bans"),boards:BOARDS.size,maxScores:BOARDS.size*10});
  if(m.op==="status")return {stats:stats(),boards:[...BOARDS]};
  if(m.op==="scores"&&BOARDS.has(m.board)){
    const order=scoreLimits.has(m.board)?"ms DESC,updated,account":"ms,updated,account";
    return {rows:all(sql,"SELECT "+scoreCols+" FROM scores WHERE board=? ORDER BY "+order+" LIMIT 10",m.board),countBased:scoreLimits.has(m.board)};
  }
  if(m.op==="accounts"){
    const offset=Number.isInteger(m.offset)&&m.offset>=0&&m.offset<=5000?m.offset:0;
    const q=typeof m.q==="string"?m.q.trim().slice(0,32):"";
    const where=" WHERE (?='' OR instr(a.id,?)>0 OR EXISTS(SELECT 1 FROM scores s WHERE s.account=a.id AND instr(lower(s.name),lower(?))>0))";
    const rows=all(sql,"SELECT a.id,a.changed,(SELECT COUNT(*) FROM scores s WHERE s.account=a.id) AS records,(SELECT name FROM scores s WHERE s.account=a.id ORDER BY updated DESC LIMIT 1) AS name,b.reason,b.created AS banned_at FROM accounts a LEFT JOIN bans b ON b.account=a.id"+where+" ORDER BY a.changed DESC,a.id LIMIT 50 OFFSET ?",q,q,q,offset);
    return {rows,offset,total:num(sql,"SELECT COUNT(*) AS n FROM accounts a"+where,q,q,q)};
  }
  if(m.op==="backup")return {format:"dqp-nx-ranking-export-v1",created:new Date().toISOString(),stats:stats(),scores:all(sql,"SELECT "+scoreCols+" FROM scores ORDER BY board,ms,account"),bans:all(sql,"SELECT account,reason,created FROM bans ORDER BY account")};
  if(m.op==="delete_score"&&idOk(m.account)&&BOARDS.has(m.board)&&m.confirm==="DELETE"){
    sql.exec("DELETE FROM scores WHERE account=? AND board=?",m.account,m.board);return {ok:true};
  }
  if(m.op==="delete_account_scores"&&idOk(m.account)&&m.confirm==="DELETE"){
    sql.exec("DELETE FROM scores WHERE account=?",m.account);return {ok:true};
  }
  if(m.op==="ban"&&idOk(m.account)&&m.confirm==="BAN"){
    if(!num(sql,"SELECT COUNT(*) AS n FROM accounts WHERE id=?",m.account))return {error:"unknown_account"};
    const reason=typeof m.reason==="string"?m.reason.trim().slice(0,160):"";
    sql.exec("INSERT INTO bans(account,reason,created) VALUES(?,?,?) ON CONFLICT(account) DO UPDATE SET reason=excluded.reason,created=excluded.created",m.account,reason||"관리자 차단",Date.now());
    sql.exec("DELETE FROM scores WHERE account=?",m.account);return {ok:true};
  }
  if(m.op==="unban"&&idOk(m.account)&&m.confirm==="UNBAN"){
    sql.exec("DELETE FROM bans WHERE account=?",m.account);return {ok:true};
  }
  if(m.op==="reset"&&m.confirm==="RESET"){
    if(m.board==="all")sql.exec("DELETE FROM scores");
    else if(BOARDS.has(m.board))sql.exec("DELETE FROM scores WHERE board=?",m.board);
    else return invalid();
    return {ok:true};
  }
  return invalid();
}
export function adminPage(){
  const nonce=Array.from(crypto.getRandomValues(new Uint8Array(16)),n=>n.toString(16).padStart(2,"0")).join("");
  const html=PAGE.replaceAll("__NONCE__",nonce);
  return new Response(html,{headers:{...headers,"Content-Type":"text/html; charset=utf-8","Content-Security-Policy":"default-src 'none'; script-src 'nonce-"+nonce+"'; style-src 'nonce-"+nonce+"'; connect-src 'self'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'"}});
}
const PAGE=`<!doctype html><html lang="ko"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Dragons Crown Nx 순위표 관리</title><style nonce="__NONCE__">
:root{color-scheme:dark;--gold:#e8c37c;--muted:#bcb1a5;--panel:#28221f}*{box-sizing:border-box}body{margin:0;background:#171412;color:#f6eee2;font:15px system-ui,sans-serif}main{max-width:1000px;margin:auto;padding:18px}h1{font-size:24px;color:var(--gold);margin:0}h2{font-size:18px;margin:0 0 14px}p{line-height:1.5;color:var(--muted)}section{background:var(--panel);border:1px solid #594732;border-radius:12px;padding:16px;margin:16px 0}button,input,select{font:inherit;border-radius:8px;border:1px solid #806841;background:#1c1916;color:inherit;padding:11px;min-height:44px}button{cursor:pointer;color:var(--gold)}button:disabled{opacity:.5}input,select{max-width:100%}input[type=password]{width:100%}.row{display:flex;gap:8px;align-items:center;flex-wrap:wrap}.stats{display:grid;grid-template-columns:repeat(3,1fr);gap:8px}.stat{padding:12px;background:#1c1916;border-radius:8px;font-size:12px;color:var(--muted)}.stat b{display:block;font-size:24px;color:var(--gold)}.scroll{overflow-x:auto}table{width:100%;border-collapse:collapse;white-space:nowrap}td,th{text-align:left;padding:10px;border-bottom:1px solid #554638}th{color:var(--muted);font-size:12px}.danger{color:#ffb1a7;border-color:#a35b51}#status{white-space:pre-wrap;overflow-wrap:anywhere}small{color:var(--muted)}[hidden]{display:none!important}@media(max-width:450px){main{padding:12px}section{padding:12px}.stat b{font-size:20px}}
</style></head><body><main><h1>Dragons Crown Nx</h1><p>온라인 순위표 · 관리자 전용</p><section id="login"><h2>관리자 인증</h2><input id="token" type="password" autocomplete="off" placeholder="관리자 인증 키" aria-label="관리자 인증 키"><p>Cloudflare Worker의 LEADERBOARD_ADMIN_TOKEN을 입력하세요. 키는 이 페이지의 메모리에만 유지합니다.</p><button id="enter">로그인</button></section><p id="status" role="status" aria-live="polite"></p><div id="app" hidden><div class="row"><button id="refresh">새로고침</button><button id="backup">기록 백업 JSON</button><button id="logout">로그아웃</button></div><section><h2>서버 현황</h2><div class="stats" id="stats"></div><small>저장된 기록 수 · Cloudflare 과금/요청 통계는 대시보드에서 확인</small></section><section><h2>순위표 관리</h2><div class="row"><select id="board" aria-label="순위표 종류"></select><button class="danger" id="resetBoard">선택 순위 초기화</button></div><div id="scores" class="scroll"></div></section><section><h2>사용자 관리</h2><div class="row"><input id="query" placeholder="계정 ID 또는 현재 닉네임" aria-label="사용자 검색"><button id="search">검색</button></div><div id="accounts" class="scroll"></div><div class="row"><button id="prev">이전</button><span id="page"></span><button id="next">다음</button></div></section><section><h2>전체 기록 초기화</h2><p>모든 순위 기록만 삭제합니다. 계정 및 차단 목록은 유지됩니다. 차단되지 않은 이용자는 다시 등록할 수 있습니다.</p><button class="danger" id="resetAll">전체 순위 초기화</button></section></div></main>
<script nonce="__NONCE__">
"use strict";
const $=id=>document.getElementById(id);
let token="",offset=0,total=0,busy=false;
const labels={harpy:"하피",wyvern:"와이번",doom_beetle:"둠 비틀",golem:"골렘",gazer:"게이저",pirates:"해적",minotaur:"미노타우로스",vampire:"뱀파이어",warlock:"워록",medusa:"메두사",wraith:"레이스",killer_rabbit:"킬러 래빗",kraken:"크라켄",cyclops:"사이클롭스",chimera:"키메라",gargoyle_gate:"가고일 게이트",red_dragon:"레드 드래곤",arch_demon:"아크 데몬",ancient_dragon:"에인션트 드래곤",demon_king:"데몬 킹","@fight_all":"20보스 연속전","@character":"캐릭터 순위","@combat":"전투 기록 순위","@trophy":"트로피 순위"};
const el=(tag,text)=>{const n=document.createElement(tag);if(text!==undefined)n.textContent=String(text);return n;};
const say=t=>$("status").textContent=t;
function logout() {token="";$("token").value="";$("app").hidden=true;$("login").hidden=false;for(const id of ["stats","scores","accounts","board"])$(id).replaceChildren();}
async function api(op,props={}){
 const r=await fetch("/admin/api",{method:"POST",headers:{"Content-Type":"application/json","Authorization":"Bearer "+token},body:JSON.stringify({op,...props}),cache:"no-store"});
 const data=await r.json();if(!r.ok||data.error){if(r.status===401){logout();throw Error("인증 실패");}throw Error(data.error==="not_configured"?"관리자 키가 서버에 설정되지 않았습니다.":data.error||"요청 실패");}return data;
}
async function run(fn){if(busy)return;busy=true;try{say("처리 중…");await fn();say("완료");}catch(e){say(e.message);}finally{busy=false;}}
function btn(name,fn,danger=false){const b=el("button",name);if(danger)b.className="danger";b.onclick=()=>run(fn);return b;}
function table(where,heads,rows){const t=el("table"),h=el("tr");for(const x of heads)h.append(el("th",x));const thead=el("thead");thead.append(h);t.append(thead);const body=el("tbody");for(const cells of rows){const tr=el("tr");for(const x of cells){const td=el("td");if(x instanceof Node)td.append(x);else td.textContent=String(x??"—");tr.append(td);}body.append(tr);}t.append(body);$(where).replaceChildren(t);if(!rows.length)$(where).append(el("p","기록 없음"));}
function confirmWord(msg,word){return prompt(msg+"\\n확인하려면 "+word+" 입력")===word;}
async function mutate(op,props,msg,word){if(!confirmWord(msg,word))return;await api(op,{...props,confirm:word});await refresh();}
function time(ms){const s=Math.floor(ms/1000);return Math.floor(s/60)+":"+String(s%60).padStart(2,"0")+"."+String(ms%1000).padStart(3,"0");}
async function scores(){const board=$("board").value;const d=await api("scores",{board});table("scores",["순위","닉네임","기록","계정 ID","관리"],d.rows.map((r,i)=>[i+1,r.name,d.countBased?r.ms:time(r.ms),r.account,btn("삭제",()=>mutate("delete_score",{board,account:r.account},r.name+"의 이 순위 기록을 삭제합니다.","DELETE"),true)]));}
async function accounts(){const d=await api("accounts",{q:$("query").value,offset});total=d.total;table("accounts",["닉네임","계정 ID","기록","상태","관리"],d.rows.map(r=>{const a=el("div");a.className="row";a.append(btn("기록 삭제",()=>mutate("delete_account_scores",{account:r.id},"이 계정의 모든 순위 기록을 삭제합니다.","DELETE"),true));if(r.banned_at)a.append(btn("차단 해제",()=>mutate("unban",{account:r.id},"차단을 해제합니다.","UNBAN")));else a.append(btn("차단",async()=>{const reason=prompt("차단 사유");if(reason===null)return;await mutate("ban",{account:r.id,reason},"기존 순위를 삭제하고 재등록을 차단합니다.","BAN");},true));return [r.name,r.id,r.records,r.banned_at?"차단 · "+r.reason:"정상",a];}));$("page").textContent=(total?offset+1:0)+"–"+Math.min(offset+50,total)+" / "+total;$("prev").disabled=offset===0;$("next").disabled=offset+50>=total;}
async function refresh(){const d=await api("status");const selected=$("board").value;$("board").replaceChildren(...d.boards.map(id=>{const o=el("option",labels[id]||id);o.value=id;return o;}));if(d.boards.includes(selected))$("board").value=selected;$("stats").replaceChildren(...[["등록 계정",d.stats.accounts],["순위 기록",d.stats.scores+" / "+d.stats.maxScores],["차단 계정",d.stats.banned]].map(([k,v])=>{const box=el("div",k);box.className="stat";box.append(el("b",v));return box;}));await scores();await accounts();}
$("enter").onclick=()=>run(async()=>{token=$("token").value;$("token").value="";await refresh();$("login").hidden=true;$("app").hidden=false;});
$("token").onkeydown=e=>{if(e.key==="Enter")$("enter").click();};
$("logout").onclick=()=>{logout();say("로그아웃");};$("refresh").onclick=()=>run(refresh);$("board").onchange=()=>run(scores);
$("search").onclick=()=>run(async()=>{offset=0;await accounts();});$("prev").onclick=()=>run(async()=>{offset=Math.max(0,offset-50);await accounts();});$("next").onclick=()=>run(async()=>{if(offset+50<total)offset+=50;await accounts();});
$("resetBoard").onclick=()=>run(()=>mutate("reset",{board:$("board").value},"선택 순위표 기록을 모두 삭제합니다.","RESET"));
$("resetAll").onclick=()=>run(()=>mutate("reset",{board:"all"},"모든 24개 순위표 기록을 삭제합니다.","RESET"));
$("backup").onclick=()=>run(async()=>{const d=await api("backup");const url=URL.createObjectURL(new Blob([JSON.stringify(d,null,2)],{type:"application/json"}));const a=el("a");a.href=url;a.download="DQP-NX_rankings_"+new Date().toISOString().slice(0,10)+".json";a.click();setTimeout(()=>URL.revokeObjectURL(url),1000);});
</script></body></html>`;
