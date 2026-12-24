import numpy as np, subprocess, sys, itertools
base=open('afe_complete.cir').read()
def run(c7,c8,tag=''):
    s=base.replace('C7    oc_a  rec_o  1.2n','C7    oc_a  rec_o  %s'%c7).replace('C8    oc_b  vref   1.0n','C8    oc_b  vref   %s'%c8)
    s=s.replace('.end\n','''.control
ac dec 200 5 200k
wrdata sw.txt vdb(rec_o) vdb(jout)
.endc
.end
''')
    open('sw.cir','w').write(s)
    subprocess.run(['ngspice','-b','-D','ngbehavior=psa','sw.cir'],capture_output=True)
    d=np.loadtxt('sw.txt'); f=d[:,0]; y=d[:,1]; o=d[:,3]
    ref=y[np.argmin(abs(f-1000))]
    i=np.where(y<ref-3)[0][0]
    def at(yy,fx):
        j=np.argmin(abs(f-fx)); return yy[j]
    j1=np.argmin(abs(f-1000))
    sel=(f>=20)&(f<=18000)
    return f[i], at(y,18000)-ref, at(y,24000)-ref, at(o,1000), o[sel].max()-o[sel].min(), at(o,18000)-at(o,1000)
for c7,c8 in itertools.product(['680p','820p','1n','1.2n'],['470p','560p','680p','820p','1n']):
    r=run(c7,c8)
    print(c7,c8,'fc=%.0f 18k=%.2f 24k=%.2f out1k=%.3f flat=%.3f out18k_rel=%.3f'%r)
