import subprocess, sys, cmath, math
R='/home/claude/fw90.Lg4q/spx90_v12.bin'
fs=31250.0
def coefs(words):
    # words: dict idx->value ; run probe_coef for steps 8..55 with all words set via repeated runs: use a single index change on top of factory
    pass
def run(idx, val, s0, s1):
    out=subprocess.run(['./probe_coef',R,'30',str(idx),str(s0),str(s1),str(val)],capture_output=True,text=True).stdout
    line=out.strip().split('\n')[-1]
    c=[int(x) for x in line.split(':')[1].split('adr')[0].split()]
    return c
def biquad(c):
    v=[sum(c[4*k:4*k+4])/4096.0 for k in range(5)]
    return v  # b0, -?: order b0, (x1), (x2), (y1), (y2)
def analyze(b0,b1,b2,a1,a2):
    # y = b0 x + b1 x1 + b2 x2 + a1 y1 + a2 y2  (ROM sign convention: feedback added)
    A1,A2=-a1,-a2
    def q_of(c1,c2,c0=1.0):
        # roots of c0 z^2 + c1 z + c2
        d=cmath.sqrt(c1*c1-4*c0*c2); z=(-c1+d)/(2*c0)
        s=2*fs*(z-1)/(z+1)
        w=abs(s); q=w/(-2*s.real) if s.real!=0 else float('inf')
        return w/(2*math.pi), q
    fp,qp=q_of(A1,A2)
    fz,qz=q_of(b1/b0,b2/b0)
    return fp,qp,fz,qz
for name,idx,vals in [('MIDGAIN',4,[12,-12,6,15,-15,1]),('MIDQ',5,[5,10,20,50])]:
    for v in vals:
        c=run(idx,v,16,35)
        if idx==4: pass
        b=biquad(c)
        fp,qp,fz,qz=analyze(*b)
        print(name,v,'coef',['%.4f'%x for x in b],'pole f %.1f Q %.3f  zero f %.1f Q %.3f'%(fp,qp,fz,qz))
