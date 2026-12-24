import numpy as np
from scipy.optimize import differential_evolution
from scipy.signal import butter, freqs
from design_sk import resp
import sys
order=int(sys.argv[1]); fc=float(sys.argv[2]); G=float(sys.argv[3]); R1=float(sys.argv[4])
f=np.logspace(2,np.log10(fc*8),200)
b,a=butter(order,2*np.pi*fc,analog=True)
_,Ht=freqs(b,a,2*np.pi*f); mt=np.abs(Ht)
def cost(p):
    R2,R3,Ca,Cb,Cc=10**p
    H=resp(f,R1,R2,R3,Ca,Cb,Cc,G); H=H/H[0]
    return np.sum((20*np.log10(np.abs(H))-20*np.log10(mt))**2)
r=differential_evolution(cost,[(3,5.5),(3,6),(-11,-7.5),(-11,-7.5),(-12,-7.5)],seed=2,popsize=30,tol=1e-10,maxiter=2000)
R2,R3,Ca,Cb,Cc=10**r.x
print('cost',r.fun,'R1',R1,'R2 %.5g R3 %.5g Ca %.4gn Cb %.4gn Cc %.4gn'%(R2,R3,Ca*1e9,Cb*1e9,Cc*1e9))
ff=np.array([1000,18000,20000,24000,30000,48000,96000.])
H=resp(ff,R1,R2,R3,Ca,Cb,Cc,G); H=H/H[0]
_,Ht=freqs(b,a,2*np.pi*ff)
for x,h,t in zip(ff,H,Ht): print(x, round(float(20*np.log10(abs(h))),3), round(float(20*np.log10(abs(t))),3))
