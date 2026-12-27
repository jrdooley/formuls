from analyse import *
def hf_frames(x, cut=3000, L=240):
    X=np.fft.rfft(x); f=np.fft.rfftfreq(len(x),1/SR); X[f<cut]=0; h=np.fft.irfft(X,len(x))
    fr=h[:len(h)//L*L].reshape(-1,L); return 10*np.log10((fr**2).mean(1)+1e-20)
for s in [7,12,-12]:
    print(f"semis {s:+d}: stepped sine (notes change every 250 ms); HF (>3 kHz) level, dB re signal RMS")
    for a in ["DRY","A","B","D4","E4","E2"]:
        p=dict(sig=5) if a=="DRY" else dict(sig=5,semis=s)
        w,_=render(a,**p); rms=10*np.log10((w[SR:]**2).mean())
        hf=hf_frames(w)[int(0.3*SR/240):]-rms
        print(f"   {a:4s} worst 5ms frame {hf.max():6.1f} dB   median {np.median(hf):6.1f} dB")
