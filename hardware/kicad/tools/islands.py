import pcbnew
from collections import defaultdict
cu=[pcbnew.F_Cu,pcbnew.In1_Cu,pcbnew.In2_Cu,pcbnew.B_Cu]
def islands(board, net):
    its=[t for t in board.GetTracks() if t.GetNetname()==net]
    for f in board.GetFootprints():
        its+=[p for p in f.Pads() if p.GetNetname()==net]
    for z in board.Zones():
        if z.GetNetname()==net and not z.GetIsRuleArea(): its.append(z)
    par=list(range(len(its)))
    def fd(i):
        while par[i]!=i: par[i]=par[par[i]]; i=par[i]
        return i
    shapes=[]
    for it in its:
        d={}
        for l in cu:
            if it.IsOnLayer(l):
                d[l]=it.GetFilledPolysList(l) if it.GetClass()=='ZONE' else it.GetEffectiveShape(l)
        shapes.append(d)
    for i in range(len(its)):
        for j in range(i+1,len(its)):
            if fd(i)==fd(j): continue
            for l,s in shapes[i].items():
                if l in shapes[j]:
                    o=shapes[j][l]
                    hit = o.Collide(s) if it_zone(its[j]) else (s.Collide(o) if it_zone(its[i]) else s.Collide(o,0))
                    if hit: par[fd(i)]=fd(j); break
    groups=defaultdict(list)
    for i,it in enumerate(its): groups[fd(i)].append(it)
    return sorted(groups.values(), key=len, reverse=True)
def it_zone(it): return it.GetClass()=='ZONE'
def describe(it):
    P=lambda p:(round(p.x/1e6,3),round(p.y/1e6,3))
    if it.GetClass()=='PAD': return 'PAD %s.%s%s'%(it.GetParentFootprint().GetReference(),it.GetNumber(),P(it.GetPosition()))
    if it.GetClass()=='PCB_VIA': return 'VIA%s'%(P(it.GetPosition()),)
    if it.GetClass()=='ZONE': return 'ZONE'
    return 'TRK %s%s-%s'%(it.GetLayerName(),P(it.GetStart()),P(it.GetEnd()))
