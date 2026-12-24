import numpy as np
def resp(f,R1,R2,C1,C2,K):
    s=2j*np.pi*np.atleast_1d(f)
    a11=1/R1+1/R2+s*C1; a12=-1/R2 - s*C1*K; a21=-1/R2; a22=1/R2+s*C2
    det=a11*a22-a12*a21
    Vb=(1/R1)*a22/det
    return K*Vb
print(resp([1000],3300,3300,2.2e-9,1.1e-9,1))
f=np.logspace(1,6,3000)
res=[]
for R1 in [1e3,1.5e3,2.2e3,2.7e3,3.3e3,3.9e3,4.7e3]:
  for R2 in [2.2e3,3.3e3,4.7e3,5.6e3,6.8e3,8.2e3,10e3,12e3,15e3,18e3,22e3]:
   for C1 in [470e-12,680e-12,1e-9,1.2e-9,1.5e-9,1.8e-9,2.2e-9,2.7e-9,3.3e-9,4.7e-9]:
    for C2 in [100e-12,150e-12,220e-12,270e-12,330e-12,390e-12,470e-12,560e-12,680e-12,820e-12,1e-9,1.2e-9,1.5e-9]:
     m=abs(resp(f,R1,R2,C1,C2,2.12))/2.12
     idx=np.where(m<1/np.sqrt(2))[0]
     if len(idx)==0: continue
     fc=f[idx[0]]; peak=m.max()
     if 28500<fc<32500 and peak<1.02:
        res.append((abs(fc-30500),R1,R2,C1,C2,fc,peak))
for r in sorted(res)[:25]: print(r)
