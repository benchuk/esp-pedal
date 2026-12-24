import numpy as np
from scipy.optimize import least_squares
from scipy.signal import butter, freqs
# passive 3rd-order RC ladder: Rs(source) - R1 - n1 - R2 - n2 - R3 - n3 ; C1 n1->ref, C2 n2->ref, C3 n3->ref(or out)
# output loaded by RL to ref. returns transfer n3/source
def ladder(f, R1,R2,R3,C1,C2,C3,RL=1e12,Rs=0.0):
    s=2j*np.pi*f
    # nodal analysis nodes: n1,n2,n3 ; source node through Rs? include Rs in R1
    Ra=R1+Rs
    Y1=1/Ra; Y2=1/R2; Y3=1/R3
    A=np.zeros((len(f),3,3),complex); b=np.zeros((len(f),3),complex)
    A[:,0,0]=Y1+Y2+s*C1; A[:,0,1]=-Y2
    A[:,1,0]=-Y2; A[:,1,1]=Y2+Y3+s*C2; A[:,1,2]=-Y3
    A[:,2,1]=-Y3; A[:,2,2]=Y3+s*C3+1/RL
    b[:,0]=Y1
    x=np.linalg.solve(A,b[...,None])[...,0]
    return x[:,2]
f=np.logspace(1,6,400)
fc=32000.0
b,a=butter(3,2*np.pi*fc,analog=True)
_,Ht=freqs(b,a,2*np.pi*f)
magt=np.abs(Ht)
def unpack(p):
    R2,R3,C1,C2,C3=10**p
    return R2,R3,C1,C2,C3
def res(p,RL):
    R2,R3,C1,C2,C3=unpack(p)
    H=ladder(f,R1,R2,R3,C1,C2,C3,RL)
    H=H/np.abs(H[0])
    return np.log(np.abs(H)+1e-12)-np.log(magt)
R1=10000.0
for RL in [1e12, 1e6]:
    best=None
    for trial in range(6):
        p0=np.log10([R1*np.random.uniform(.5,4),R1*np.random.uniform(.5,8),1e-9*np.random.uniform(.1,5),1e-9*np.random.uniform(.1,5),1e-9*np.random.uniform(.05,3)])
        r=least_squares(res,p0,args=(RL,))
        if best is None or r.cost<best.cost: best=r
    R2,R3,C1,C2,C3=unpack(best.x)
    print('RL',RL,'cost',best.cost)
    print(f'R1={R1:.0f} R2={R2:.0f} R3={R3:.0f} C1={C1*1e9:.3f}n C2={C2*1e9:.3f}n C3={C3*1e9:.3f}n')
    H=ladder(f,R1,R2,R3,C1,C2,C3,RL); H=H/abs(H[0])
    for ff in [1000,18000,20000,24000,48000]:
        i=np.argmin(abs(f-ff)); print(ff, 20*np.log10(abs(H[i])), 20*np.log10(magt[i]))
