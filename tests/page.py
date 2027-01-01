# 제작기 화면 시험
import asyncio,sys
from playwright.async_api import async_playwright
K='/home/claude/nx/nsptool/v/keys.txt'; T='/tmp/k15/'; X='/mnt/user-data/uploads/d3b5b72f-OgreBattle64_KOR_fin.xdelta'; PG='/home/claude/nx/dist/N64_NSP_Maker.html'; O='/tmp/nt/nsp/'
import os; os.makedirs(O,exist_ok=True)
async def main():
    async with async_playwright() as p:
        b=await p.chromium.launch(args=['--use-gl=angle','--use-angle=swiftshader','--enable-unsafe-swiftshader']); c=await b.new_context(viewport={'width':390,'height':844},device_scale_factor=2,is_mobile=True,has_touch=True,accept_downloads=True); await c.set_offline(True); g=await c.new_page(); logs=[]; g.on('pageerror',lambda e:logs.append(str(e))); g.on('console',lambda m:logs.append(m.text) if m.type=='error' else None)
        await g.goto('file://'+PG); await g.wait_for_timeout(300)
        async def st(): return ' / '.join((await g.inner_text('#list')).split('\n'))+' ['+('막힘' if await g.is_disabled('#make') else '가능')+'] '+await g.inner_text('#state')+' | '+await g.input_value('#title')+' '+await g.input_value('#tid')+' '+await g.inner_text('#pickErr')+await g.inner_text('#tip')
        async def pick(*f):
            await g.set_input_files('#file',list(f)); await g.wait_for_timeout(200); await g.wait_for_selector('#pick:not([disabled])',timeout=90000); return await st()
        async def make(n):
            await g.click('#make'); await g.wait_for_selector('#done:not([hidden])',timeout=90000)
            async with g.expect_download() as d: await g.click('#saveBtn')
            v=await d.value; await v.save_as(O+n); print('저장',v.suggested_filename, await g.inner_text('#state'))
        print('처음',await st()); await g.screenshot(path=O+'p0.png',full_page=True)
        print('키',await pick(K)); print('작은 롬',await pick('/tmp/pl/CPUTest/CPU/ADD/CPUADD.N64')); await g.screenshot(path=O+'p1.png',full_page=True); await make('cpu.nsp')
        print('패치 먼저',await pick(X)); print('원본',await pick(T+'jp_like.z64')); await g.screenshot(path=O+'p2.png',full_page=True); await g.fill('#title','오우거배틀 64 한글판'); await g.wait_for_timeout(200); print('필터',await pick('/home/claude/nx/dist/crt-mattias.glsl'), await g.inner_text('#fxState'))
        await g.click('#set summary'); await g.select_option('#res','480'); await g.select_option('#pak','memory'); await g.screenshot(path=O+'p3.png',full_page=True); await make('ob.nsp')
        await g.click('label:has(#kindUp)'); print('업데이트',await st()); await make('ob_up.nsp'); await g.screenshot(path=O+'p4.png',full_page=True)
        print('안 맞는 롬',await pick('/tmp/pl/CPUTest/CPU/ADD/CPUADD.N64')); print('엉뚱한 파일',await pick('/home/claude/nx/n64/w1.py')); print('오류',logs); await b.close()
asyncio.run(main())
