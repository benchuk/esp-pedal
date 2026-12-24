"""Text-level removal of tracks/vias (pcbnew Remove segfaults).
specs: list of (kind 'seg'|'via', net, layer or None, (x1,y1), (x2,y2) or None)"""
import re
def blocks(s, tag):
    out=[]; i=0
    pat='\n\t('+tag
    while True:
        k=s.find(pat,i)
        if k<0: break
        d=0; j=k+1
        while True:
            c=s[j]
            if c=='(': d+=1
            elif c==')':
                d-=1
                if d==0: break
            j+=1
        out.append((k,j+1)); i=j
    return out
def num(b,key):
    m=re.search(r'\('+key+r'\s+([-\d.]+)\s+([-\d.]+)',b); return (float(m.group(1)),float(m.group(2)))
def near(a,b,t=0.003): return abs(a[0]-b[0])<t and abs(a[1]-b[1])<t
def delete(path, out, specs):
    s=open(path).read(); kill=[]
    for kind in ('segment','via'):
        for a,e in blocks(s,kind):
            b=s[a:e]
            net=re.search(r'\(net (?:\d+ )?"?([^")\n]*)"?\)',b)
            lay=re.search(r'\(layer "([^"]+)"',b)
            for sp in specs:
                k,n,l,p1,p2=sp[:5]
                if (k=='seg')!=(kind=='segment'): continue
                if n and net and net.group(1)!=n: continue
                if l and lay and lay.group(1)!=l: continue
                if kind=='via':
                    if near(num(b,'at'),p1): kill.append((a,e)); break
                else:
                    st,en=num(b,'start'),num(b,'end')
                    if (near(st,p1) and near(en,p2)) or (near(st,p2) and near(en,p1)): kill.append((a,e)); break
    kill=sorted(set(kill),reverse=True)
    for a,e in kill: s=s[:a]+s[e:]
    open(out,'w').write(s); return len(kill)
