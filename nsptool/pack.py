# 사용: pack.py 버전 main main.npdm 출력.html 소스주소. 게임, 패치, 키는 넣지 않는다
import base64,sys,os
A=[os.path.abspath(x) if i in (2,3,4) else x for i,x in enumerate(sys.argv)]; os.chdir(os.path.dirname(os.path.abspath(__file__)))
b=lambda p:base64.b64encode(open(p,'rb').read()).decode(); T=lambda p:open(p).read(); v=[int(x) for x in A[1].split('.')]; s=T('page.html')
for k,x,n in (('@NSP@',T('nsp.js'),1),('@PATCH@',T('patch.js'),1),('@MAIN@',b(A[2]),1),('@NPDM@',b(A[3]),1),('@NAMES@',T('titles.json'),1),('@SRC@',A[5],1),('@PATCHNO@',str((v[0]*100-99+v[1])*65536),1),('@VER@',A[1],2)): assert s.count(k)==n and '</script' not in x,(k,s.count(k)); s=s.replace(k,x)
open(A[4],'w').write(s); print(len(s)//1024,'KB')
