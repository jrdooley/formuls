import numpy as np, subprocess, sys, wave
SR=48000; DUR=3.0
def render(alg, **p):
    args=[f"./{alg}", str(SR), str(DUR)]+[f"{k}={v}" for k,v in p.items()]
    r=subprocess.run(args, capture_output=True)
    ns=float(r.stderr.decode().split()[-1])
    return np.frombuffer(r.stdout, dtype=np.float32).astype(np.float64), ns
def bh(n):
    a=[0.35875,0.48829,0.14128,0.01168]; t=np.arange(n)/n*2*np.pi
    return a[0]-a[1]*np.cos(t)+a[2]*np.cos(2*t)-a[3]*np.cos(3*t)
def spec(x):
    x=x[int(SR*0.8):int(SR*2.8)]; n=len(x)
    X=np.abs(np.fft.rfft(x*bh(n)))**2; f=np.fft.rfftfreq(n,1/SR); return f,X
def peaks(f,X,rel_db=-50):
    thr=X.max()*10**(rel_db/10); pk=[]
    for i in range(3,len(X)-3):
        if X[i]>thr and X[i]==X[i-3:i+4].max(): pk.append(f[i])
    return np.array(pk)
def metrics(dry, wet, r, bw=4.0, f0=220):
    fd,Xd=spec(dry); fw,Xw=spec(wet)
    tgt=peaks(fd,Xd)*r; tgt=tgt[tgt<SR/2-100]
    mask=np.zeros_like(Xw,bool)
    for t in tgt: mask|=np.abs(fw-t)<=bw
    sig=Xw[mask].sum(); art=Xw[~mask].sum()
    sar=10*np.log10(sig/max(art,1e-30))
    # pitch error of the strongest dry partial
    f1=fd[np.argmax(Xd)]*r; sel=np.abs(fw-f1)<f1*0.03
    idx=np.where(sel)[0]; i=idx[np.argmax(Xw[idx])]
    a,b,c=np.log(Xw[i-1:i+2]+1e-30); d=0.5*(a-c)/(a-2*b+c); fpk=fw[i]+d*(fw[1]-fw[0])
    cents=1200*np.log2(fpk/f1)
    # envelope modulation: RMS over 5 ms frames
    P=SR/(r*f0); L=int(round(P*np.ceil(0.02*SR/P)));
    seg=wet[int(SR*0.8):int(SR*2.8)]; fr=seg[:len(seg)//L*L].reshape(-1,L)
    rms=np.sqrt((fr**2).mean(1)); am=100*rms.std()/rms.mean()
    return sar, cents, am
if __name__=="__main__":
    algs=sys.argv[1].split(","); shifts=[-12,-7,-5,4,7,12]
    for sig,name,f0 in [(0,"saw220",220),(0,"saw110",110),(1,"inharm220",220),(2,"sine220",220)]:
        dry,_=render("DRY",sig=sig,freq=f0)
        print(f"\n== {name}: SAR dB (target partials vs everything else) | pitch err cents | env mod %")
        print("semis  "+"".join(f"{a:>22}" for a in algs))
        for s in shifts:
            row=f"{s:+5d}  "
            for a in algs:
                w,ns=render(a,sig=sig,freq=f0,semis=s)
                sar,c,am=metrics(dry,w,2**(s/12),f0=f0); row+=f"{sar:7.1f} {c:+6.1f} {am:6.1f}  "
            print(row)
    print("\nns/sample:", {a: round(render(a,sig=0,freq=220,semis=7)[1],1) for a in algs})
