# 지시문 후보를 견준다(5번 다듬기, 글 2개 x 씨앗 2개). 3번 묶음은 일본어 녹음의 길이를 줄여도 닮는지 본다
import sys
s=open('tools/bench/cosy.py',encoding='utf-8').read();g=int(sys.argv[1]);sys.argv=['x','ja' if g==3 else 'ko'];exec(s[:s.index("ZH={")])
base=base+['--diffusion-steps','5']
T=['어둠이 내리면 성문이 닫힌다. 그 전에 반드시 돌아와야 한다.','그대는 낡은 여관의 문을 열고 들어섰다. 이런, 열쇠를 잃어버렸군. 이제 어쩌면 좋지?']
def one(name,ins,save=False):
    Z=[];J=[]
    for t in T:
        for seed in (1,2):
            y,sec=say(ins,t,seed)
            if y is None: continue
            x=trim(rs(y,24000,16000).astype(np.float32),16000).astype(np.float32);f0,_=pyworld.harvest(x.astype(np.float64),16000,70,600);v=f0[f0>0];a=feel(x)
            Z.append((pron(x,t),np.median(v),np.std(12*np.log2(v/np.median(v))),a[0],a[2],len(x)/16000,20*np.log10(np.sqrt(np.mean(y**2))),len(v)/len(f0),float(emb(x)@me),sec));J+=[y,np.zeros(14400)] if seed==1 else []
    q=np.mean(Z,0);print('SUM\t%s\t발음 %.2f 높이 %d 억양 %.1f 흥분 %.2f 긍정 %.2f 길이 %.1f 크기 %.0fdB 울림 %.2f 닮음 %.2f 걸림 %.0f'%((name,)+tuple(q)),flush=True)
P=[[('기쁨',"Speak happily, with excitement."),('기쁨',"Speak joyfully, with a bright and energetic voice."),('기쁨',"Speak with great joy and excitement, laughing."),('기쁨',"请开心地说一句话。"),('기쁨',"请非常开心地说一句话。"),('기쁨',"请兴高采烈地大声说一句话。"),
('놀람',"Speak in great surprise."),('놀람',"Speak in astonishment, with a loud, excited voice."),('놀람',"请用惊讶的语气说一句话。"),('놀람',"请用非常震惊的语气大声说一句话。")],
[('슬픔',"Speak in a sorrowful, tearful voice."),('슬픔',"Cry while speaking, sobbing with grief."),('슬픔',"请伤心地说一句话。"),('슬픔',"请非常伤心地说一句话。"),('슬픔',"请用哭泣的声音说一句话。"),
('속삭임',"Whisper."),('속삭임',"Whisper a secret."),('속삭임',"请小声地说。"),('속삭임',"请用耳语的方式轻声说。"),('속삭임',"请用非常轻的气声悄悄说。")],
[('두려움',"Speak in fear."),('두려움',"Speak fearfully, with a shaking voice."),('두려움',"Scream in terror."),('두려움',"请害怕地说一句话。"),('두려움',"请用非常恐惧、颤抖的声音说。"),
('다급함',"Speak quickly and urgently."),('다급함',"Shout a desperate warning, fast and urgent."),('다급함',"请用紧急的语气快速地说。"),('비장함',"Speak solemnly, in a low, heavy voice."),('비장함',"Speak with heroic resolve, strong and determined."),('차가움',"Speak coldly, without emotion.")],[]]
for n,i in P[g]: one(n+' | '+i,i)
if g==3:
    w,_=sf.read('ref.wav')
    for sec in (3,4,6,8,20):
        sf.write('r.wav',w[:sec*24000],24000)
        assert run([CLI,'--frontend-only','--speech-tokenizer','st.onnx','--campplus','cp.onnx','--prompt-audio','r.wav','--prompt-text','はい。','--prompt-speech-output','ref.gguf'])
        for n,i in (('지시 없음',''),('분노',"Speak angrily."),('이야기꾼',"Speak like a calm, warm storyteller.")): one('일본어 녹음 %.1f초 %s'%(min(sec,len(w)/24000),n),i)
