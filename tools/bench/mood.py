# 앱에 든 지시문(Mood.java) 그대로, 감정마다 약하게·보통·강하게를 만들어 재고 들려준다. 인자: 묶음 번호(0~2)
import sys
s=open('tools/bench/cosy.py',encoding='utf-8').read();g=int(sys.argv[1]);sys.argv=['x','ko'];exec(s[:s.index("ZH={")])
src=open('app/src/main/java/kr/voicecloneai/core/Mood.java',encoding='utf-8').read()
NAMES=re.findall(r'"([^"]+)"',re.search(r'NAMES = \{(.*?)\};',src).group(1));ORD=re.findall(r'"([^"]+)"',re.search(r'ORDERS = \{(.*?)\}\};',src,re.S).group(1));assert len(ORD)==3*len(NAMES)
w,_=sf.read('ref.wav');sf.write('r.wav',w[:int(4.5*24000)],24000)
assert run([CLI,'--frontend-only','--speech-tokenizer','st.onnx','--campplus','cp.onnx','--prompt-audio','r.wav','--prompt-text',c[3],'--prompt-speech-output','ref.gguf'])
base=base+['--diffusion-steps','5'];T=['어둠이 내리면 성문이 닫힌다. 그 전에 반드시 돌아와야 한다.','그대는 낡은 여관의 문을 열고 들어섰다. 이런, 열쇠를 잃어버렸군. 이제 어쩌면 좋지?']
for n in range(g,len(NAMES),3):
    J=[]
    for k in range(3):
        Z=[]
        for t in T:
            for seed in (1,2):
                y,_=say(ORD[3*n+k],t,seed)
                if y is None: continue
                x=trim(rs(y,24000,16000).astype(np.float32),16000).astype(np.float32);f0,_=pyworld.harvest(x.astype(np.float64),16000,70,600);v=f0[f0>0];a=feel(x)
                Z.append((pron(x,t),np.median(v),np.std(12*np.log2(v/np.median(v))),a[0],len(x)/16000,20*np.log10(np.sqrt(np.mean(y**2))),float(emb(x)@me)))
                if t==T[0] and seed==1: J+=[y/max(.3,np.abs(y).max())*.8,np.zeros(16800)]
        q=np.mean(Z,0);print('SUM\t%s %s\t발음 %.2f 높이 %d 억양 %.1f 흥분 %.2f 길이 %.1f 크기 %.0fdB 닮음 %.2f'%((NAMES[n],('약하게','보통','강하게')[k])+tuple(q)),flush=True)
    sf.write('j.wav',np.concatenate(J),24000);subprocess.run('ffmpeg -v error -y -i j.wav -b:a 64k j.mp3',shell=True,check=True);print('MP3_BEGIN %d'%n);print(base64.b64encode(open('j.mp3','rb').read()).decode(),flush=True)
