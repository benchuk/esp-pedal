import numpy as np, itertools
E96=[1.00,1.02,1.05,1.07,1.10,1.13,1.15,1.18,1.21,1.24,1.27,1.30,1.33,1.37,1.40,1.43,1.47,1.50,1.54,1.58,1.62,1.65,1.69,1.74,1.78,1.82,1.87,1.91,1.96,2.00,2.05,2.10,2.15,2.21,2.26,2.32,2.37,2.43,2.49,2.55,2.61,2.67,2.74,2.80,2.87,2.94,3.01,3.09,3.16,3.24,3.32,3.40,3.48,3.57,3.65,3.74,3.83,3.92,4.02,4.12,4.22,4.32,4.42,4.53,4.64,4.75,4.87,4.99,5.11,5.23,5.36,5.49,5.62,5.76,5.90,6.04,6.19,6.34,6.49,6.65,6.81,6.98,7.15,7.32,7.50,7.68,7.87,8.06,8.25,8.45,8.66,8.87,9.09,9.31,9.53,9.76]
def e96(lo,hi):
    return sorted(set(round(m*10**d,3) for d in range(2,6) for m in E96 if lo<=m*10**d<=hi))
caps_c1=[1e-9,1.2e-9,1.5e-9,1.8e-9,2.2e-9,2.7e-9,3.3e-9,3.9e-9,4.7e-9]
caps_c2=[100e-12,120e-12,150e-12,180e-12,220e-12,270e-12,330e-12,390e-12,470e-12,560e-12,680e-12,820e-12,1e-9]
f=np.logspace(1,6,6000)
def resp(R1,R2,C1,C2,K):
    s=2j*np.pi*f
    a11=1/R1+1/R2+s*C1; a12=-1/R2 - s*C1*K; a21=-1/R2+0*s; a22=1/R2+s*C2
    det=a11*a22-a12*a21
    Vb=(1/R1)*(1/R2)/det
    return K*Vb
Rload_div_target=0.4717
best=[]
for Rg in [4.7e3,5.6e3,6.8e3,8.2e3,10e3]:
  for Rf in e96(1.0*Rg,1.3*Rg):
    K=1+Rf/Rg
    for R1 in [2.2e3,2.7e3,3.3e3,3.9e3,4.7e3,5.6e3]:
     for R2 in [2.2e3,2.7e3,3.3e3,3.9e3,4.7e3,5.6e3,6.8e3,8.2e3,10e3]:
      for C1 in caps_c1:
       for C2 in caps_c2:
        H=resp(R1,R2,C1,C2,K); m=abs(H)/K
        idx=np.where(m<1/np.sqrt(2))[0]
        if len(idx)==0: continue
        fc=f[idx[0]]
        if not (29000<fc<32000): continue
        # butterworth shape error 1k-60k
        sel=(f>1000)&(f<60000)
        bt=1/np.sqrt(1+(f/fc)**4)
        err=np.max(np.abs(20*np.log10(m[sel]/bt[sel])))
        if err<0.15:
            best.append((err,K,Rg,Rf,R1,R2,C1,C2,fc))
best.sort()
for b in best[:20]:
    err,K,Rg,Rf,R1,R2,C1,C2,fc=b
    print(f'err={err:.3f}dB K={K:.4f} Rg={Rg:.0f} Rf={Rf:.0f} R1={R1:.0f} R2={R2:.0f} C1={C1*1e9:.2f}n C2={C2*1e12:.0f}p fc={fc:.0f}')
print(len(best))
for C2 in caps_c2:
    H=resp(3300,3300,2.2e-9,C2,2.12); m=abs(H)/H[0].real*0+ abs(H)/abs(H[0])
    idx=np.where(m<1/np.sqrt(2))[0]
    print(C2, f[idx[0]] if len(idx) else None, m.max(), abs(H[0]))
