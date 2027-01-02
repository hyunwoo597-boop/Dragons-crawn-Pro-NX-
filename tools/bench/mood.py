# 감정 종류와 세기를 조절할 수 있는지 본다. 같은 글을 지시만 바꿔 읽힌다. 인자: 묶음 번호
import sys,re
s=open('tools/bench/cosy.py',encoding='utf-8').read();g=int(sys.argv[1]);sys.argv=['x','ko']
exec(s[:s.index("ZH={")].replace("'cosyvoice3-Q8_0-'+who","'mood'"))
MOOD={'기쁨':("Speak with a slight smile, gently cheerful.","Speak happily and cheerfully.","Speak with overjoyed excitement, cheering loudly."),
'슬픔':("Speak a little sadly, in a subdued voice.","Speak sadly and slowly.","Speak very sadly and slowly, voice choking with tears."),
'분노':("Speak with slight irritation.","Speak angrily.","Shout in furious anger."),
'두려움':("Speak a little nervously.","Speak in fear, with a trembling voice.","Speak in extreme terror, panicking."),
'놀람':("Speak with mild surprise.","Speak in surprise.","Exclaim in total shock and astonishment."),
'속삭임':("Speak softly.","Speak in a low whisper.","Whisper very quietly, barely audible, holding your breath."),
'이야기꾼':("Speak like a calm, warm storyteller.","Narrate like a seasoned storyteller, dramatic and engaging.","Narrate an epic legend with a grand, solemn, powerful voice.")}
TXT='어둠이 내리면 성문이 닫힌다. 그 전에 반드시 돌아와야 한다.'
def one(name,ins,steps):
    global base
    b0=base;base=base+['--diffusion-steps',str(steps)];Z=[];keep=None
    for seed in (1,2):
        y,sec=say(ins,TXT,seed)
        if y is None: continue
        x=trim(rs(y,24000,16000).astype(np.float32),16000).astype(np.float32);f0,_=pyworld.harvest(x.astype(np.float64),16000,70,600);v=f0[f0>0];a=feel(x)
        e=np.sqrt(np.mean(y**2));Z.append((pron(x,TXT),np.median(v),np.std(12*np.log2(v/np.median(v))),a[0],a[2],len(x)/16000,20*np.log10(e),len(v)/len(f0),float(emb(x)@me),sec))
        if keep is None: keep=y
    base=b0;q=np.mean(Z,0);print('SUM\t%s\t%d번\t발음 %.2f 높이 %d 억양 %.1f 흥분 %.2f 긍정 %.2f 길이 %.1f 크기 %.0fdB 울림 %.2f 닮음 %.2f 걸림 %.0f'%((name,steps)+tuple(q)),flush=True);return keep
J=[]
if g==0: one('지시 없음','',10)
for n in list(MOOD)[g::3]:
    for k,w in enumerate(('약하게','보통','강하게')):
        y=one(n+' '+w,MOOD[n][k],10)
        if y is not None: J+=[y,np.zeros(14400)]
    one(n+' 강하게',MOOD[n][2],5)
    sf.write('j.wav',np.concatenate(J),24000);J=[];subprocess.run('ffmpeg -v error -y -i j.wav -b:a 64k j.mp3',shell=True,check=True)
    print('MP3_BEGIN mood_'+n);print(base64.b64encode(open('j.mp3','rb').read()).decode(),flush=True)
