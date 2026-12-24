import numpy as np, sys
from scipy.optimize import least_squares
from scipy.signal import butter, freqs
np.random.seed(1)
def resp(f, R1,R2,R3,Ca,Cb,Cc,G=1.0,Rg=None):
    # node a: src-R1-a ; Ca from a to opamp output (SK feedback)
    # node b: a-R2-b ; Cb b->ref
    # node c: b-R3-c ; Cc c->ref ; c -> opamp +
    # opamp output = G * vc ; feedback divider ignored (ideal)
    s=2j*np.pi*np.asarray(f)
    n=len(s); A=np.zeros((n,3,3),complex); rhs=np.zeros((n,3),complex)
    ya=s*Ca
    A[:,0,0]=1/R1+1/R2+ya; A[:,0,1]=-1/R2; A[:,0,2]=-ya*G   # Ca to output = G*vc
    A[:,1,0]=-1/R2; A[:,1,1]=1/R2+1/R3+s*Cb; A[:,1,2]=-1/R3
    A[:,2,1]=-1/R3; A[:,2,2]=1/R3+s*Cc
    rhs[:,0]=1/R1
    x=np.linalg.solve(A,rhs[...,None])[...,0]
    return G*x[:,2]
def design(order, fc, G=1.0, R1=10e3, ntrial=40):
    f=np.logspace(np.log10(fc/30), np.log10(fc*10), 300)
    b,a=butter(order,2*np.pi*fc,analog=True)
    _,Ht=freqs(b,a,2*np.pi*f); mt=np.abs(Ht)
    def unpack(p):
        v=10**p
        return v
    def res(p):
        R2,R3,Ca,Cb,Cc=unpack(p)
        H=resp(f,R1,R2,R3,Ca,Cb,Cc,G); H=H/H[0]
        return np.concatenate([np.log(np.abs(H))-np.log(mt)])
    best=None
    for t in range(ntrial):
        p0=np.log10([R1*10**np.random.uniform(-.5,1), R1*10**np.random.uniform(-.5,1.5), 10**np.random.uniform(-10,-8),10**np.random.uniform(-10,-8),10**np.random.uniform(-11,-8.5)])
        r=least_squares(res,p0)
        if best is None or r.cost<best.cost: best=r
    return unpack(best.x), best.cost, f
if __name__=='__main__':
    order=int(sys.argv[1]); fc=float(sys.argv[2]); G=float(sys.argv[3])
    vals,cost,f=design(order,fc,G)
    R2,R3,Ca,Cb,Cc=vals
    print('cost',cost); print('R2 %.4g R3 %.4g Ca %.4gn Cb %.4gn Cc %.4gn'%(R2,R3,Ca*1e9,Cb*1e9,Cc*1e9))
    H=resp(f,10e3,R2,R3,Ca,Cb,Cc,G); H=H/H[0]
    b,a=butter(order,2*np.pi*fc,analog=True)
    for ff in [1000,18000,20000,24000,30000,48000,96000]:
        _,Ht=freqs(b,a,2*np.pi*ff); i=np.argmin(abs(f-ff))
        print(ff, round(20*np.log10(abs(H[i])),3), round(20*np.log10(abs(Ht)),3))
