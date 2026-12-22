"""Run report.py first. Requires Matplotlib and a CJK font."""
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
from report import R,read,getdata,codes,mean
plt.rcParams.update({'font.sans-serif':['Noto Sans CJK JP','Microsoft YaHei','SimHei','DejaVu Sans'],'font.size':12,'axes.unicode_minus':False,'text.color':'#152e46','xtick.color':'#4e6576','ytick.color':'#4e6576'})
C='#00796e'; D='#315aae'; O='#b54926'
data=getdata()
rows=read('performance_summary.csv')[:5]
labels=['%s° / %s°'%(r['elevation'],r['azimuth']) for r in rows]
def top(fig,title,sub):
    fig.text(.065,.9,title,weight='bold',fontsize=21)
    fig.text(.065,.84,sub,color='#4e6576',fontsize=13)
def clean(a):
    for s in a.spines.values(): s.set_visible(False)
    a.tick_params(length=0,pad=9)
    a.set_axisbelow(True)
f,axes=plt.subplots(1,2,figsize=(14,6.8),gridspec_kw={'width_ratios':[1.5,1]})
f.subplots_adjust(top=.69,bottom=.19,left=.17,right=.95,wspace=.23)
top(f,'五个方向的 DSP 平均耗时相差不到 0.3 μs','DM8168  /  Q15 FIR    ·    每方向 3 轮，共 7,752 个完整块    ·    标签顺序为仰角 / 方位角')
a,b=axes
for ax in axes:
    clean(ax);ax.set_ylim(4.5,-.5);ax.grid(axis='y',color='#d7e3ea')
a.set(yticks=range(5),yticklabels=labels,xlim=(921.48,922.52),xticks=[921.5,921.7,921.9,922.1,922.3])
b.set(yticks=[],xlim=(0,1.58),xticks=[0,.4,.8,1.2])
a.set_title('各轮均值（空心）与合并均值（实心） / μs',loc='left',pad=14,color=C)
b.set_title('逐块总体标准差 / μs',loc='left',pad=14,color=D)
for i,(r,k) in enumerate(zip(rows,codes)):
    v=[mean(x) for c,x,e in data if c==k]
    a.plot([min(v),max(v)],[i,i],color='#9bc9c2',lw=2)
    a.scatter(v,[i]*3,s=60,facecolor='white',edgecolor=C,zorder=3)
    m=float(r['mean_ms'])*1000
    a.scatter(m,i,s=68,color=C,zorder=4)
    a.text(922.5,i,'%.3f'%m,ha='right',va='center',weight='bold')
    sd=float(r['sd_us']);b.barh(i,sd,.5,color=D);b.text(sd+.03,i,'%.3f'%sd,va='center')
f.text(.065,.055,'左图放大均值差异。单块计时分辨率为 2 μs，三轮均值的细微差异不能用来判定方向快慢。',fontsize=12)
f.savefig(str(R/'directions.png'),dpi=150)
plt.close(f)
f,axes=plt.subplots(5,1,figsize=(14,9),sharex=True)
f.subplots_adjust(top=.77,bottom=.13,left=.16,right=.96,hspace=.17)
top(f,'逐块耗时波动  |  最高 960 μs，未超过单块预算','每一行对应一个方向，按该方向的测试次序排列。每段 2,584 个块，保留首块与峰值。')
for j in range(3):f.text(.29+j*.266,.79,'第 %d 轮'%(j+1),ha='center',color=D)
for i,(a,k) in enumerate(zip(axes,codes)):
    clean(a); a.set(ylim=(915,965),yticks=[920,940,960],xlim=(0,7752))
    a.grid(axis='y',color='#e3ebef')
    a.text(-.07,.5,labels[i],transform=a.transAxes,va='center',ha='right',weight='bold')
    for j,x in enumerate([x for c,x,e in data if c==k]):
        xs=range(j*2584+1,(j+1)*2584+1)
        a.plot(xs,x,lw=.55,color=[C,D,C][j])
        a.scatter(xs[x.index(max(x))],max(x),s=18,color=O,zorder=5,clip_on=False)
        if j:a.axvline(j*2584,color='#8199a7',lw=.75,ls='--')
axes[-1].set_xticks([1,1292,2584,3876,5168,6460,7752])
f.text(.065,.039,'纵轴为 DSP 耗时（μs），横轴为该方向累计块序号。橙点标出每轮首次达到峰值的位置。',fontsize=12)
f.savefig(str(R/'blocks.png'),dpi=150)
