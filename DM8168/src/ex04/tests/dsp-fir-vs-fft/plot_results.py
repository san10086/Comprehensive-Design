"""Optional figure generation with Matplotlib and a Chinese font."""
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
from statistics import mean, pstdev
from stability import read, ROOT  # read(tag) loads results/raw/<tag>.csv
plt.rcParams.update({'font.family':'sans-serif','font.sans-serif':['Noto Sans CJK JP','Microsoft YaHei','SimHei','DejaVu Sans'],'axes.unicode_minus':False,'font.size':11,'text.color':'#152f46','xtick.color':'#52687a','ytick.color':'#52687a'})
colors=['#00776F','#BD5022']
names=['Q15 FIR','FFT OLA']
runs=[[read(k+str(i)) for i in range(1,4)] for k in ('fir','fft')]
def heading(f,title,sub):
    f.text(.055,.91,title,fontsize=21,weight='bold')
    f.text(.055,.854,sub,fontsize=12,color='#52687a')
    for i in range(2):
        f.text(.744+.109*i,.913,'● '+names[i],color=colors[i],fontsize=12,weight='bold')
def clean(ax):
    for s in ax.spines.values(): s.set_visible(False)
    ax.tick_params(length=0,pad=7)
    ax.set_axisbelow(True)
f,axes=plt.subplots(2,3,figsize=(14,7.5))
heading(f,'逐块耗时  |  六轮峰值均出现在首块','单块耗时（μs）   /   每轮 215 个完整块，按算法分行，两行纵轴跨度均为 50 μs')
f.subplots_adjust(left=.085,right=.96,bottom=.15,top=.755,wspace=.24,hspace=.46)
for i in range(2):
    for j in range(3):
        ax=axes[i,j]; clean(ax)
        y=runs[i][j]; c=colors[i]
        ax.plot(range(1,216),y,lw=1.25,color=c)
        ax.scatter(1,y[0],s=35,color=c)
        ax.text(9,y[0]-1,'首块 %d'%y[0],color=c,va='center')
        ax.set_title(names[i]+'   /   第 %d 轮'%(j+1),loc='left',color=c,weight='bold',fontsize=12)
        base=[910,1030][i]
        ax.set(ylim=(base-2,base+48),xlim=(-4,220),xticks=[1,50,100,150,215],yticks=range(base,base+41,10))
        ax.grid(axis='y',color='#dbe4ea')
f.text(.51,.064,'轮内完整块序号',ha='center',fontsize=12)
f.savefig(str(ROOT/'block-times.png'),dpi=155)
plt.close(f)
f,axes=plt.subplots(2,2,figsize=(14,7.5))
heading(f,'DSP 性能对比  |  FIR 平均每块少用 112.64 μs','DM8168 C674x    /    40e045    /    44.1 kHz    /    1024 帧每块    /    每种算法 645 个完整块')
f.subplots_adjust(left=.135,right=.955,bottom=.16,top=.735,wspace=.38,hspace=.68)
data=[sum(r,[]) for r in runs]
for ax,(title,fn,fmt) in zip(axes.flat,[('平均耗时（ms）',lambda x:mean(x)/1000,'%.6f'),('最大耗时（ms）',lambda x:max(x)/1000,'%.3f'),('逐块总体标准差（μs）',pstdev,'%.3f'),('逐块变异系数（%）',lambda x:100*pstdev(x)/mean(x),'%.4f')]):
    clean(ax); vals=[fn(x) for x in data]
    ax.set_title(title,loc='left',weight='bold',fontsize=14,pad=10)
    ax.barh([1,0],vals,height=.48,color=colors)
    ax.set(xticks=[],yticks=[1,0],yticklabels=names,xlim=(0,max(vals)*1.32),ylim=(-.48,1.48))
    for i,v in enumerate(vals):ax.text(v+.025*max(vals),1-i,fmt%v,va='center',weight='bold',fontsize=13,color=colors[i])
f.text(.055,.061,'各指标从零起算，分别使用独立刻度。两种实现均无完整块超出 23.22 ms 预算。',fontsize=12,color='#52687a')
f.savefig(str(ROOT/'performance.png'),dpi=155)
