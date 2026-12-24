import numpy as np, subprocess
base=open('afe_complete.cir').read()
def run(rf=None,r6=None):
    s=base
    if rf: s=s.replace('RF    rec_o oc_fb  5.23k','RF    rec_o oc_fb  %s'%rf)
    if r6: s=s.replace('R6    lpf_o att    4.22k','R6    lpf_o att    %s'%r6)
    s=s.replace('.end\n','''.control
ac dec 200 5 200k
wrdata sw.txt vdb(jout) vdb(lin1)
.endc
.end
''')
    open('sw.cir','w').write(s)
    subprocess.run(['ngspice','-b','-D','ngbehavior=psa','sw.cir'],capture_output=True)
    d=np.loadtxt('sw.txt'); f=d[:,0]; o=d[:,1]
    j=np.argmin(abs(f-1000))
    return o[j], d[j,3]
for rf in ['5.23k','5.36k']:
  for r6 in ['4.22k','4.12k','4.02k','3.92k']:
    print(rf,r6,['%.3f'%x for x in run(rf,r6)])
