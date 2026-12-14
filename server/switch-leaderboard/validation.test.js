import test from "node:test";
import assert from "node:assert/strict";
import {validate, BOARDS, EDITION} from "./validation.js";
const base={seq:1,edition:EDITION,board:"harpy",op:"publish",account:"123",secret:"a".repeat(64),name:"Player",entries:[{board:"harpy",ms:5000}]};
test("accept supported boards and explicit operations",()=>{assert.equal(BOARDS.size,24); assert.ok(validate(base)); assert.ok(validate({...base,op:"remove"})); assert.ok(validate({seq:2,edition:EDITION,board:"@fight_all",op:"list"}));});
test("reject wrong edition, forged shape, duplicate or invalid times",()=>{for(const change of [{edition:"pc"},{secret:"x"},{board:"fake"},{entries:[{board:"harpy",ms:0}]},{entries:[{board:"harpy",ms:1e12}]},{entries:[...base.entries,...base.entries]},{name:"<script>"},{account:"0"},{seq:0}]) assert.equal(validate({...base,...change}),false);});

test("count boards accept counts and reject times and out-of-range counts",()=>{for(const [board,max] of [["@character",20],["@combat",2147483647],["@trophy",128]]){assert.ok(validate({...base,board,entries:[{board,score:max}]}));for(const entry of [{board,score:max+1},{board,score:0},{board,ms:1000}]) assert.equal(validate({...base,board,entries:[entry]}),false);}});
