import ctypes as C, wave, random, array
lib=C.CDLL('./pc-results/test.so')
lib.render.argtypes=[C.c_char_p,C.c_void_p,C.c_int]
def read(p):
    with wave.open(p,'rb') as f: return f.readframes(f.getnframes())
def samples(b):
    a=array.array('h'); a.frombytes(b); return a
def run(mode,b,sizes):
    if lib.prepare(mode)!=0: raise RuntimeError('setup')
    out=C.create_string_buffer(4096)
    pos=0; k=0; data=[]
    while pos<len(b):
        chunk=b[pos:pos+4*sizes[k%len(sizes)]]
        n=len(chunk)//4
        if lib.render(chunk,out,n)!=n: raise RuntimeError('render')
        data.append(out.raw[:len(chunk)])
        pos+=len(chunk);k+=1
    return b''.join(data)
def compare(name,a,b):
    if len(a)!=len(b): raise ValueError('length mismatch')
    diff=[abs(i-j) for i,j in zip(samples(a),samples(b))]
    print('%s samples=%d peak=%d tail=%d MAE=%.8f over1=%d'%(name,len(diff),max(diff),max(diff[-1022:]),sum(diff)/len(diff),sum(v>1 for v in diff)))
    if max(diff)>1: raise ValueError('error > 1 LSB')
pcm=read('input.wav')
ref=read('reference.wav')
if len(pcm)!=220500*4 or len(ref)!=221011*4: raise ValueError('fixture sizes')
rng=random.Random(500)
for name,b in [('sweep',pcm),('impulse',b'\xff\x7f'*2+b'\0'*8192),('silence',b'\0'*4100),
               ('stereo',array.array('h',[rng.randint(-32768,32767) for i in range(16386)]).tobytes())]:
    # Deliver an explicit separate zero block exactly as the ARM file pipeline does.
    def with_tail(mode,sizes):
        data=run(mode,b,sizes)
        tail=C.create_string_buffer(511*4)
        if lib.render(bytes(511*4),tail,511)!=511: raise ValueError('tail')
        return data+tail.raw
    fir=with_tail(6,[1024])
    fft=with_tail(10,[1024])
    if name=='sweep':
        if fir!=ref: raise ValueError('PC FIR differs from archived board PCM')
        print('Q15 PC vs archived DM8168 output: exact')
        for key,raw in [('fir',fir),('fft',fft)]:
            with wave.open('pc-results/'+key+'.wav','wb') as f:
                f.setparams((2,2,44100,0,'NONE','not compressed'));f.writeframes(raw)
    compare(name,fir,fft)
    compare(name+' variable',fir,with_tail(10,[1,17,511,1024,73]))
print('PC_NUMERIC_OK')
