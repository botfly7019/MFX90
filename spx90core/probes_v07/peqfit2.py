import subprocess, math
R='/home/claude/fw90.Lg4q/spx90_v12.bin'; fs=31250.0
def coefs(words, s0, s1):
    # build argument list: probe_coef supports one index; extend: write words via a tiny wrapper
    args=['./probe_multi',R,'30',str(s0),str(s1)]+[f'{i}={v}' for i,v in words.items()]
    out=subprocess.run(args,capture_output=True,text=True).stdout.strip().split('\n')[-1]
    return [float(x) for x in out.split()]
def bq(c):
    v=[sum(c[4*k:4*k+4]) for k in range(5)]
    b0,b1,b2,a1,a2=v; return b0,b1,b2,-a1,-a2   # standard: y = b.x - a.y
def rbj(b0,b1,b2,a1,a2):
    aA=(1-a2)/(1+a2); cw=-b1*(1+aA)/2; w=math.acos(max(-1,min(1,cw)))
    alA=(b0*(1+aA))-1; A=math.sqrt(alA/aA) if aA>0 else 0; al=math.sqrt(alA*aA)
    return w*fs/(2*math.pi), 40*math.log10(A), math.sin(w)/(2*al), w/(2*al), al
scale=[0,32,35,40,45,50,56,63,70,80,90,100,110,125,140,160,180,200,220,250,280,315,355,400,450,500,560,630,700,800,900,1000,1100,1200,1400,1600,1800,2000,2200,2500,2800,3200,3600,4000,4500,5000,5600,6300,7000,8000,9000,10000,11000]
print('MID: words idx3 freq, idx4 gain, idx5 Q')
for f,g,q in [(25,12,10),(25,12,5),(25,12,20),(25,12,50),(25,-12,10),(25,6,10),(21,12,10),(31,12,10),(43,12,10),(43,12,50),(37,15,30)]:
    c=coefs({3:f,4:g,5:q},36,55); fr,gd,qs,qw,al=rbj(*bq(c))
    print(f'  f {scale[f]:5d} g {g:+3d} Q {q/10:.1f} -> f {fr:7.1f} gain {gd:+6.2f}  Qrbj(sin) {qs:.3f} Qw {qw:.3f}  ratio Q/Qrbj {q/10/qs:.3f}')
print('HI: idx6 freq idx7 gain idx8 Q')
for f,g,q in [(37,12,10),(49,12,10),(29,-9,20),(43,15,50)]:
    c=coefs({6:f,7:g,8:q},16,35); fr,gd,qs,qw,al=rbj(*bq(c))
    print(f'  f {scale[f]:5d} g {g:+3d} Q {q/10:.1f} -> f {fr:7.1f} gain {gd:+6.2f}  Qrbj(sin) {qs:.3f} Qw {qw:.3f}  ratio {q/10/qs:.3f}')
print('HPF idx2 (steps 8-10), LPF idx9 (12-14)')
for h in [1,9,13,19,31]:
    c=coefs({2:h},8,10); print('  HPF',scale[h],['%.5f'%x for x in c])
for l in [31,37,43,49,52,53]:
    c=coefs({9:l},12,14); print('  LPF',scale[l] if l<53 else 'THRU',['%.5f'%x for x in c])
