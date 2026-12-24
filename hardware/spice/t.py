import numpy as np
f=np.array([1000,13000,25000,37000,49000.])
s=2j*np.pi*f
R1=R2=3300;C1=2.2e-9;C2=1.1e-9;K=1
a11=1/R1+1/R2+s*C1; a12=-1/R2 - s*C1*K; a21=-1/R2+0*s; a22=1/R2+s*C2
det=a11*a22-a12*a21
Vb=(1/R1)*a22/det
print(Vb)
print(np.round(20*np.log10(abs(K*Vb)),3))
