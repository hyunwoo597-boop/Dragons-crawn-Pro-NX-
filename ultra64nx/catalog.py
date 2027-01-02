# 게임 목록 글 만들기. 앱에 넣는 것(pack.py)과 업데이트로 올리는 것(publish.py)이 같은 꼴을 쓴다
import json, os
HERE = os.path.dirname(os.path.abspath(__file__))
def games(): return json.load(open(HERE + '/../nsptool/games.json')), json.load(open(HERE + '/alias.json'))
def lines(k, g, a):
    size = g['size'] if isinstance(g['size'], list) else [g['size']]; tip = a.get('tip', g.get('tip'))
    return [f'[{k}]', 'engine=' + g['engine'], 'title=' + g['title'], 'version=' + g['version'], 'tid=' + g['tid'], *(f'size={n}' for n in size), 'options=%d' % g['options'], 'alias=' + ','.join(a['alias']), *('pad=' + '|'.join(p) for p in g['pad'])] + (['tip=' + tip] if tip else [])
def text(T): assert not any('\n' in l or '\r' in l for l in T); return ('\n'.join(T) + '\n').encode()
