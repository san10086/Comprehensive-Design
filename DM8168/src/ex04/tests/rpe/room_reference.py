"""Independent double-precision sample-by-sample room model (no production C).

The reference accepts arbitrary source PCM and HRIRs; no block size assumptions.
It returns pre-quantization ear samples to support acoustic measurements.
"""
import math

RATE = 44100

def render(pcm, hrir, preset, distances, frames):
    dual = len(hrir) == 2
    sources = [[pcm[2*n+s] for n in range(len(pcm)//2)] for s in range(2)] if dual else [
        [int((pcm[2*n]+pcm[2*n+1])/2) for n in range(len(pcm)//2)]]
    scale = .5 if dual else 1.
    distances = [v/10 for v in distances]
    poles = []
    for d in distances:
        q = 2-math.cos(2*math.pi*(18000-(d-1)*12000/7)/RATE)
        poles.append(q-math.sqrt(q*q-1))
    dry = [[[0.,0.] for _ in range(frames)] for _ in sources]
    # Scatter convolution independently of the production FIR/history layout.
    for s, data in enumerate(sources):
        for n, v in enumerate(data):
            if v:
                for ear in range(2):
                    for k, c in enumerate(hrir[s][ear]):
                        if n+k < frames: dry[s][n+k][ear] += v*c/32768.
    low = [[0.,0.] for _ in sources]
    taps = [[0]*6,[7,11,17,23,31,43],[19,29,41,53,71,89]][preset]
    taps = [int(t*RATE/1000+.5) for t in taps]
    weights = [.25,.20,.17,.15,.13,.10]
    sends = [[scale*v/math.sqrt(distances[s]) for v in data] for s,data in enumerate(sources)]
    lengths = [[1499,1601,1867,2053],[1523,1627,1901,2081]]
    ap_lengths = [[211,73],[223,89]]
    comb = [[[0.]*n for n in row] for row in lengths]
    ap = [[[0.]*n for n in row] for row in ap_lengths]
    comb_low = [[0.]*4 for _ in range(2)]
    rt = 1.5 if preset == 2 else .45
    feedback = [[10**(-3*n/(RATE*rt)) for n in row] for row in lengths]
    damping = .25 if preset == 2 else .4
    predelay = 1103 if preset == 2 else 353
    eg,lg = [(0,0),(.18,.15),(.25,.30)][preset]
    result = []
    for n in range(frames):
        ears = [0.,0.]
        for s in range(len(sources)):
            for ear in range(2):
                low[s][ear] = (1-poles[s])*dry[s][n][ear]+poles[s]*low[s][ear]
                ears[ear] += scale*low[s][ear]/distances[s]
            if preset:
                for k, delay in enumerate(taps):
                    at = n-delay
                    v = sends[s][at]*weights[k] if 0 <= at < len(sends[s]) else 0.
                    side = (k+s)%2
                    ears[side] += eg*v*math.sqrt(.8)
                    ears[1-side] += eg*v*math.sqrt(.2)
        if preset:
            at = n-predelay
            x = sum(row[at] for row in sends) if 0 <= at < len(sends[0]) else 0.
            for ear in range(2):
                value = 0.
                for k, buf in enumerate(comb[ear]):
                    p = n%len(buf); v = buf[p]
                    comb_low[ear][k] = (1-damping)*v+damping*comb_low[ear][k]
                    buf[p] = x+feedback[ear][k]*comb_low[ear][k]
                    value += v/4
                for buf in ap[ear]:
                    p = n%len(buf); v = buf[p]
                    y = v-.5*value; buf[p] = value+.5*y; value = y
                ears[ear] += lg*value
        result.extend(.5*v for v in ears)
    return result

def quantize(values):
    return [max(-32768,min(32767,int(v+.5 if v >= 0 else v-.5))) for v in values]

def fixture(frames=317):
    pcm=[]
    for t in range(frames):
        pcm.extend([24000 if t==0 else (t*7919)%12001-6000 if t<317 else 0,
                    -20000 if t==7 else (t*3571)%9001-4500 if t<229 else 0])
    return pcm
