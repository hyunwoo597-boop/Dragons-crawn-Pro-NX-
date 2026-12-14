import test from "node:test";
import assert from "node:assert/strict";
import {DatabaseSync} from "node:sqlite";
import {SwitchBoard} from "./worker.js";
import {validate, EDITION} from "./validation.js";

test("publish, rank and remove two accounts across all categories",async()=>{
  const db=new DatabaseSync(":memory:");
  const sql={exec(query,...args){const rows=db.prepare(query).all(...args);return {toArray:()=>rows,one:()=>rows[0]};}};
  const board=new SwitchBoard({storage:{sql,transactionSync:fn=>fn()}});
  const request=async(op,boardId,props={})=>{
    const msg={edition:EDITION,seq:1,op,board:boardId,...props};
    assert.ok(validate(msg));
    return board.handle(msg,props.account??"reader");
  };
  for(const n of [1,2]){
    const entries=[{board:"harpy",ms:1000*n,klass:n},{board:"@fight_all",ms:10000*n},
      ...["@character","@combat","@trophy"].map(board=>(board==="@trophy"?{board,score:n,earned:n===1?[7]:[2,9]}:{board,score:n}))];
    assert.equal((await request("publish","harpy",{account:String(n),secret:"a".repeat(64),name:"P"+n,entries})).code,"ok");
  }
  const repeated={account:"1",secret:"a".repeat(64),name:"P1",entries:[
    {board:"@trophy",score:1,earned:[7]},{board:"@combat",score:1},{board:"@character",score:1},
    {board:"@fight_all",ms:10000},{board:"harpy",ms:1000,klass:1}]};
  assert.equal((await request("publish","@trophy",repeated)).code,"ok");
  assert.equal((await request("publish","harpy",{...repeated,name:"Changed"})).code,"record_cooldown");
  assert.equal((await request("publish","harpy",{...repeated,secret:"f".repeat(64)})).code,"unauthorized");
  const shared={edition:EDITION,seq:1,op:"publish",board:"harpy",...repeated,account:"3"};
  assert.equal((await board.handle(shared,"1")).code,"ok"); // another account behind the same address
  assert.equal((await request("remove","harpy",{account:"3",secret:"a".repeat(64)})).code,"ok");
  for(const id of ["harpy","@fight_all","@character","@combat","@trophy"]){
    const rows=(await request("list",id)).rows;
    const timed=id==="harpy"||id==="@fight_all";
    assert.deepEqual(rows.map(r=>r.name),timed?["P1","P2"]:["P2","P1"]);
    if(id==="@trophy") assert.deepEqual(rows.map(row=>row.earned),[[2,9],[7]]);
    if(id==="harpy") assert.deepEqual(rows.map(row=>row.klass),[1,2]);
    if(id==="@combat") assert.ok(rows.every(row=>row.klass===-1));
    if(!timed) assert.equal(rows[0].score,2);
  }
  await request("remove","@combat",{account:"2",secret:"a".repeat(64)});
  assert.equal((await request("list","@combat")).rows.length,1);
  db.close();
});


test("legacy migration and every board retain only ten ranked rows, with stable ties", async()=>{
  const db=new DatabaseSync(":memory:");
  const sql={exec(query,...args){const rows=db.prepare(query).all(...args);return {toArray:()=>rows,one:()=>rows[0]};}};
  const storage={sql,transactionSync(fn){db.exec("BEGIN");try{const r=fn();db.exec("COMMIT");return r;}catch(e){db.exec("ROLLBACK");throw e;}}};
  let board=new SwitchBoard({storage});
  const {BOARDS,scoreLimits}=await import("./validation.js");
  const entries=n=>[...BOARDS].map(board=>scoreLimits.has(board)?{board,score:n}:{board,ms:1000*n});
  const request=(op,boardId,props={})=>{
    const m={edition:EDITION,seq:1,op,board:boardId,...props};
    assert.ok(validate(m)); return board.handle(m,props.account??"reader");
  };
  for(let n=1;n<=12;n++){
    assert.equal((await request("publish","harpy",{account:String(n),secret:"a".repeat(64),name:"P"+n,entries:entries(n)})).code,"ok");
  }
  assert.equal(db.prepare("SELECT COUNT(*) AS n FROM scores").get().n,240);
  for(const id of BOARDS){
    const rows=(await request("list",id)).rows;
    assert.equal(rows.length,10);
    assert.deepEqual(rows.map(r=>r.name),Array.from({length:10},(_,i)=>"P"+(scoreLimits.has(id)?12-i:i+1)));
    assert.equal(db.prepare("SELECT COUNT(*) AS n FROM scores WHERE board=?").get(id).n,10);
  }
  // Old databases may have extra records. Reopening prunes those, not auth data.
  db.prepare("INSERT INTO scores(account,board,name,ms,updated) VALUES(?,?,?,?,?)").run("99","harpy","LegacySlow",999999,1);
  db.prepare("INSERT INTO scores(account,board,name,ms,updated) VALUES(?,?,?,?,?)").run("99","@combat","LegacyLow",1,1);
  board=new SwitchBoard({storage});
  assert.equal(db.prepare("SELECT COUNT(*) AS n FROM scores").get().n,240);
  assert.equal(db.prepare("SELECT COUNT(*) AS n FROM scores WHERE account='99'").get().n,0);
  // Tied scores prefer the prior timestamp, then account id.
  db.prepare("UPDATE scores SET updated=1 WHERE board='harpy'").run();
  assert.equal((await request("publish","harpy",{account:"99",secret:"b".repeat(64),name:"Tie",entries:[{board:"harpy",ms:10000}]})).code,"ok");
  assert.equal(db.prepare("SELECT COUNT(*) AS n FROM scores WHERE account='99'").get().n,0);
  assert.equal((await request("publish","harpy",{account:"100",secret:"c".repeat(64),name:"Fast",entries:[{board:"harpy",ms:1000}]})).code,"ok");
  assert.equal(db.prepare("SELECT COUNT(*) AS n FROM scores WHERE board='harpy'").get().n,10);
  assert.equal(db.prepare("SELECT COUNT(*) AS n FROM scores WHERE board='harpy' AND account='10'").get().n,0);
  assert.equal(db.prepare("SELECT COUNT(*) AS n FROM accounts").get().n,14);
  db.close();
});

test("administrator authentication, deletion, ban, unban and reset preserve accounts and keep credentials private",async()=>{
  const {adminAuthorized,adminCommand}=await import("./admin.js");
  const token="a".repeat(40);
  const req=v=>new Request("https://example.com/admin/api",{headers:{Authorization:"Bearer "+v}});
  assert.equal(await adminAuthorized(req(token),undefined),false);
  assert.equal(await adminAuthorized(req("bad"),token),false);
  assert.equal(await adminAuthorized(req(token),token),true);
  const db=new DatabaseSync(":memory:");
  const sql={exec(q,...a){const rows=db.prepare(q).all(...a);return {toArray:()=>rows,one:()=>rows[0]};}};
  const board=new SwitchBoard({storage:{sql,transactionSync:fn=>fn()}});
  const msg={edition:EDITION,seq:1,op:"publish",board:"harpy",account:"1",secret:"a".repeat(64),name:"Test",entries:[{board:"harpy",ms:2000},{board:"@combat",score:3}]};
  assert.equal((await board.handle(msg,"ip")).code,"ok");
  const cmd=m=>adminCommand(sql,m);
  assert.equal(cmd({op:"status"}).stats.scores,2);
  assert.equal(cmd({op:"accounts",q:"Test"}).total,1);
  assert.equal(cmd({op:"scores",board:"harpy"}).rows[0].account,"1");
  assert.ok(!JSON.stringify(cmd({op:"backup"})).includes("secret_hash"));
  assert.equal(cmd({op:"reset",board:"all"}).error,"invalid");
  assert.equal(cmd({op:"delete_score",account:"1",board:"harpy",confirm:"DELETE"}).ok,true);
  assert.equal(cmd({op:"status"}).stats.scores,1);
  assert.equal(cmd({op:"ban",account:"1",confirm:"BAN",reason:"test"}).ok,true);
  assert.equal(cmd({op:"status"}).stats.scores,0);
  assert.equal((await board.handle(msg,"new-ip")).code,"unauthorized");
  assert.equal(cmd({op:"unban",account:"1",confirm:"UNBAN"}).ok,true);
  sql.exec("UPDATE accounts SET changed=0");
  assert.equal((await board.handle(msg,"new-ip")).code,"ok");
  assert.equal(cmd({op:"reset",board:"all",confirm:"RESET"}).ok,true);
  assert.equal(cmd({op:"status"}).stats.accounts,1);
  assert.equal(cmd({op:"status"}).stats.scores,0);
  db.close();
});

test("publish rate limit is per address and account, with a per-address cap",async()=>{
  const db=new DatabaseSync(":memory:");
  const sql={exec(q,...a){const rows=db.prepare(q).all(...a);return {toArray:()=>rows,one:()=>rows[0]};}};
  const board=new SwitchBoard({storage:{sql,transactionSync:fn=>fn()}});
  const msg=account=>({edition:EDITION,seq:1,op:"publish",board:"harpy",account,secret:"a".repeat(64),name:"N",entries:[{board:"harpy",ms:2000}]});
  assert.equal((await board.handle(msg("a"),"ip")).code,"ok");
  sql.exec("UPDATE accounts SET changed=0");
  assert.equal((await board.handle(msg("a"),"ip")).code,"network_cooldown");
  assert.equal((await board.handle(msg("a"),"other-ip")).code,"ok");
  for(let i=0;i<15;++i) assert.equal((await board.handle(msg("n"+i),"ip")).code,"ok");
  assert.equal((await board.handle(msg("n15"),"ip")).code,"network_cooldown");
  db.close();
});
