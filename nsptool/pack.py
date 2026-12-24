# 사용: pack.py 버전 main main.npdm 출력.html 아이콘.jpg ob64kr_game.bin 한글판롬.z64 패치.xdelta [credit]
# 게임 파일과 패치는 저장소에 두지 않는다. 게임 파일은 롬 내용에서 만든 열쇠로 잠가서 넣는다.
import base64,sys,os,gzip,subprocess,tempfile
A=[os.path.abspath(x) if i in (2,3,4,5,6,7,8) else x for i,x in enumerate(sys.argv)]; os.chdir(os.path.dirname(os.path.abspath(__file__)))
R=lambda p:open(p,'rb').read(); b=lambda d:base64.b64encode(d).decode(); z=lambda d:gzip.compress(d,9,mtime=0)
with tempfile.TemporaryDirectory() as t:
    open(t+'/m','wb').write(z(R(A[6]))); open(t+'/k','wb').write(R(A[7])[0x1060:0x2E210])
    subprocess.run(['node','-e',"const N=require('./nsp.js'),f=require('fs'),t=process.argv[1],d=new Uint8Array(f.readFileSync(t+'/m'));N.ctr(N.expand(N.sha256(new Uint8Array(f.readFileSync(t+'/k'))).subarray(0,16)),0,d);f.writeFileSync(t+'/o',d)",t],check=True); mod=R(t+'/o')
s=open('page.html').read()
for k,v in (('@NSP@',open('nsp.js').read()),('@TITLE@',open('title.js').read()),('@PATCH@',open('patch.js').read()),('@MAIN@',b(R(A[2]))),('@NPDM@',b(R(A[3]))),('@ICON@',b(R(A[5]))),('@MOD@',b(mod)),('@VCD@',b(z(R(A[8])))),('@RANGES@',open('ranges.json').read()),('@CREDIT@','checked' if 'credit' in A else ''),('@VER@',A[1])): assert s.count(k)==1 and '</script' not in v,k; s=s.replace(k,v)
open(A[4],'w').write(s); print(len(s)//1024,'KB')
