import re
def parse(s):
    tok = re.findall(r'\(|\)|"(?:[^"\\]|\\.)*"|[^\s()"]+', s)
    stack=[[]]; 
    for t in tok:
        if t=='(': stack.append([])
        elif t==')':
            x=stack.pop(); stack[-1].append(x)
        else:
            if t.startswith('"'): t=t[1:-1].replace('\\"','"').replace('\\\\','\\')
            stack[-1].append(t)
    return stack[0][0]
def dump(x, ind=0):
    if isinstance(x,str):
        if re.fullmatch(r'-?[0-9]+(\.[0-9]+)?', x):
            return x
        return '"'+x.replace('\\','\\\\').replace('"','\\"')+'"'
    if not any(isinstance(c,list) for c in x):
        return '('+' '.join(dump(c) for c in x)+')'
    out='('+dump(x[0])
    rest=x[1:]
    i=0
    while i<len(rest) and not isinstance(rest[i],list):
        out+=' '+dump(rest[i]); i+=1
    for c in rest[i:]:
        out+='\n'+'\t'*(ind+1)+dump(c,ind+1)
    out+='\n'+'\t'*ind+')'
    return out
def kids(x, key):
    return [c for c in x if isinstance(c,list) and c and c[0]==key]
def kid(x,key):
    k=kids(x,key); return k[0] if k else None
