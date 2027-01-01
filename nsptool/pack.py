# 사용: pack.py 버전 엔진폴더 출력.html 소스주소 [개인용.json]. 엔진폴더/<이름>/main, main.npdm. 게임, 패치, 키는 넣지 않는다
# 개인용.json은 본인이 가진 표지, 패치, 필터를 넣은 것으로, 저장소에 올리지 않고 그것으로 만든 제작기도 나눠 주지 않는다
import base64,sys,os,json
ver,eng,out,src=sys.argv[1:5]; mine=os.path.abspath(sys.argv[5]) if len(sys.argv)>5 else ''; eng,out=map(os.path.abspath,(eng,out)); os.chdir(os.path.dirname(os.path.abspath(__file__)))
b=lambda p:base64.b64encode(open(p,'rb').read()).decode(); T=lambda p:open(p).read(); G=json.load(open('games.json')); E={}
for k,g in G.items():
    d=os.path.join(eng,g.pop('engine'))
    if not os.path.exists(d+'/main'): sys.exit('엔진 없음: '+d)
    v=[int(x) for x in g['version'].split('.')]; n=(v[0]*100-g.pop('base',99)+v[1])*65536; E[k]={**g,'main':b(d+'/main'),'npdm':b(d+'/main.npdm'),'patch':n}
s=T('page.html')
for k,x,n in (('@NSP@',T('nsp.js'),1),('@PATCH@',T('patch.js'),1),('@ENGINES@',json.dumps(E,ensure_ascii=False),1),('@NAMES@',T('titles.json'),1),('@SRC@',src,1),('@MINE@',T(mine) if mine else 'null',1),('@VER@',ver,3)): assert s.count(k)==n and '</script' not in x,(k,s.count(k)); s=s.replace(k,x)
open(out,'w').write(s); print(len(s)//1024,'KB')
