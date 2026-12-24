import base64,sys
import os; os.chdir(os.path.dirname(os.path.abspath(__file__)))  # 사용: pack.py 버전 main main.npdm 출력.html
b=lambda p:base64.b64encode(open(p,'rb').read()).decode()
s=open('page.html').read(); js=open('nsp.js').read(); assert '</script' not in js
for k,v in (('@NSP@',js),('@MAIN@',b(sys.argv[2])),('@NPDM@',b(sys.argv[3])),('@ICON@',b(sys.argv[5] if len(sys.argv)>5 else 'icon.jpg')),('@RANGES@',open('ranges.json').read()),('@TITLE@',open('title.js').read()),('@CREDIT@','checked' if 'credit' in sys.argv else ''),('@VER@',sys.argv[1])): assert s.count(k)==1,k; s=s.replace(k,v)
open(sys.argv[4],'w').write(s); print(len(s)//1024,'KB')
