import json,sys,time,subprocess,urllib.request,re
name,url=sys.argv[1:3]
L=[l.strip() for l in open('tools/bench/lines.txt') if l.strip()]
SYS="You translate English video game voice lines into Korean for dubbing. Write natural spoken Korean that fits the character and mood. Keep it about as short as the original. Output only the Korean translation in Hangul."
EX=[("Halt! Who goes there?","멈춰라! 거기 누구냐?"),("I never wanted this war.","난 이 전쟁을 원한 적이 없어."),("The old king ruled for forty years, and no one dared to speak his name.","늙은 왕은 사십 년을 다스렸고, 아무도 감히 그 이름을 입에 올리지 못했다.")]
subprocess.run(['curl','-fsSL','--retry','3','-o','m.gguf',url],check=True)
p=subprocess.Popen(['./llama/llama-server','-m','m.gguf','-c','2048','-t','4','--port','8099','--jinja','--reasoning-budget','0','--no-webui'],stdout=open('srv.log','w'),stderr=subprocess.STDOUT)
for _ in range(120):
    try: urllib.request.urlopen('http://127.0.0.1:8099/health'); break
    except Exception: time.sleep(1)
print('##',name,flush=True)
t=time.time()
for l in L:
    m=[{"role":"system","content":SYS}]
    for a,b in EX: m+=[{"role":"user","content":a},{"role":"assistant","content":b}]
    m.append({"role":"user","content":l})
    r=urllib.request.Request('http://127.0.0.1:8099/v1/chat/completions',json.dumps({"messages":m,"temperature":0,"max_tokens":160,"chat_template_kwargs":{"enable_thinking":False}}).encode(),{'Content-Type':'application/json'})
    try: o=json.load(urllib.request.urlopen(r,timeout=300)); c=o['choices'][0]['message']['content']
    except Exception as e: c='ERR '+str(e)
    print('OUT',name,'|',l,'|',c.replace('\n',' / '),flush=True)
print('TIME',name,round((time.time()-t)/len(L),2),'s/line'); 
print(subprocess.run("grep VmHWM /proc/%d/status"%p.pid,shell=True,capture_output=True,text=True).stdout)
p.kill(); print(open('srv.log').read()[-1500:] if 'ERR' in c else '')
