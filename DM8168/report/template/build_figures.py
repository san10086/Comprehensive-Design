"""Rebuild report graphics from the versioned board observations and project assets."""
from pathlib import Path
import csv, hashlib, json, wave, shutil
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.colors import LinearSegmentedColormap
import numpy as np

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1] / "src" / "ex04"
PIC = HERE / "pic"
BATCH = ROOT / "report/material/20261224-ku100-v1"
DATA = ROOT / "report/template/data"
if not (BATCH / "material-index.csv").is_file() or not DATA.is_dir():
    raise SystemExit("Redrawing requires the local ex04 archives. Use build_report.py to compile with saved figures.")
PIC.mkdir(exist_ok=True)
plt.rcParams.update({
    "font.family": "sans-serif", "font.sans-serif": ["Microsoft YaHei", "SimHei", "DejaVu Sans"],
    "axes.unicode_minus": False, "pdf.fonttype": 42, "font.size": 9.5,
    "axes.spines.top": False, "axes.spines.right": False, "axes.spines.left": False,
    "axes.edgecolor": "#96A8B6", "axes.labelcolor": "#243F56", "axes.titleweight": "bold",
    "text.color": "#193950", "xtick.color": "#465F70", "ytick.color": "#465F70",
    "xtick.major.size": 0, "ytick.major.size": 0, "axes.axisbelow": True, "lines.linewidth": 1.65,
    "legend.frameon": False, "legend.fontsize": 9, "axes.titlepad": 9, "axes.titlesize": 10.5,
})
BLUE, TEAL, GOLD, GRAY, LIGHT = "#214D79", "#007C78", "#BA5421", "#667D90", "#DFE8ED"
manifest = {"inputs": {}, "metrics": {}, "figures": []}
index = BATCH / "material-index.csv"
with index.open(encoding="utf-8-sig") as stream:
    hashes = {row["relative_path"]: row["sha256"] for row in csv.DictReader(stream)}


def source(path):
    path = path.resolve()
    digest = hashlib.sha256(path.read_bytes()).hexdigest()
    if BATCH in path.parents and path != index and digest != hashes[path.relative_to(BATCH).as_posix()]:
        raise ValueError(f"Archived file changed: {path}")
    manifest["inputs"][path.relative_to(ROOT).as_posix()] = digest
    return path


def stage(n):
    folder, = BATCH.glob(f"{n:02d}-*")
    return folder


def rows(n, name):
    path, = (stage(n)/"derived").rglob(name+".csv")
    with source(path).open(encoding="utf-8-sig") as stream:
        return list(csv.DictReader(stream))


def num(data, key):
    return np.array([float(row[key]) for row in data])


def finish(fig, name):
    fig.savefig(PIC/(name+".pdf"), bbox_inches="tight", pad_inches=.08, metadata={"CreationDate": None})
    manifest["figures"].append(name)
    plt.close(fig)


def panel(ax, label, axis="y"):
    ax.set_title(label, loc="left", color=BLUE)
    if axis:
        ax.grid(axis=axis, color=LIGHT, lw=.7)


def libraries():
    fig, axes = plt.subplots(2, 2, figsize=(7.15, 4.35), layout="constrained",
                             gridspec_kw={"height_ratios":[1.16,1]})
    banks = [("mit_kemar", "MIT KEMAR"), ("ku100", "Neumann KU100")]
    for j,(bank,title) in enumerate(banks):
        root = ROOT/"assets/hrir"/bank
        coords = np.loadtxt(source(root/"catalog.txt"), dtype=int)
        el, az, code = coords.T
        assert np.array_equal((el+90)*360+az, code) and len(set(code)) == [710,578][j]
        a = axes[0,j]
        panel(a, f"{title}    /    {len(code)} 个方向", "both")
        a.scatter(az,el,s=3.3,lw=0,c=[BLUE,TEAL][j])
        a.scatter([90],[0],marker="o",s=62,edgecolor=GOLD,facecolor="none",lw=1.35)
        a.set(xlim=(-7,367),ylim=(-98,98),xticks=[0,90,180,270,360],yticks=[-90,-45,0,45,90],xlabel="方位角 / °")
        a.spines["bottom"].set_visible(False)
        a=axes[1,j]
        panel(a, "共同方向    0° 仰角，90° 方位")
        if j:
            a.axvspan(256/44.1,512/44.1,color="#EEF3F5")
            a.text(8.7,.40,"补零区",ha="center",color=GRAY,fontsize=8.5)
        for side,label,color in [("L","左耳",TEAL),("R","右耳",BLUE)]:
            with wave.open(str(source(root/f"elev0/{side}0e090a.wav")),"rb") as w:
                assert (w.getnchannels(),w.getframerate(),w.getsampwidth(),w.getnframes())==(1,44100,2,512)
                y=np.frombuffer(w.readframes(512),dtype="<i2")/32768
            if j: assert not np.any(y[256:])
            a.plot(np.arange(512)/44.1,y,label=label,color=color,lw=1)
        a.set(xlim=(0,512/44.1),xlabel="时间 / ms",xticks=[0,2,4,6,8,10])
    axes[0,0].set_ylabel("仰角 / °")
    axes[1,0].set_ylabel("PCM / 32768")
    lim=max(max(abs(x) for x in a.get_ylim()) for a in axes[1])
    for a in axes[1]: a.set_ylim(-lim,lim)
    axes[1,1].texts[0].set_y(.58*lim)
    axes[1,0].legend(ncol=2,loc="upper right")
    finish(fig,"hrir-pair")


def geometry():
    t=np.linspace(0,2*np.pi,361)
    s,c=np.sin(t),np.cos(t)
    fig,axes=plt.subplots(1,3,figsize=(7.1,2.67),layout="constrained")
    angle=np.deg2rad(40)
    for j,(ax,title,xl,yl) in enumerate(zip(axes,["俯视   /   水平运动","正视   /   三维轨迹","侧视   /   三维轨迹"],
                                             ["右 x","右 x","前 y"],["前 y","上 z","上 z"])):
        panel(ax,title,"both")
        ax.set(aspect="equal",xlabel=xl,ylabel=yl,xticks=[-3,0,3],yticks=[-3,0,3],xlim=(-4,4),ylim=(-4.3,3.7))
        ax.scatter(0,0,c=GRAY,s=18,zorder=4)
        if j==0:
            ax.plot(3*s,3*c,c=BLUE,label="圆周")
            ax.plot(3*s,3*c-1,c=TEAL,ls="--",label="偏心")
        else:
            ax.plot(2*s if j==1 else 2*np.cos(angle)*c,2*np.sin(angle)*c,c=BLUE,label="斜圈")
            ax.plot(2*s if j==1 else 3+0*t,2*c,c=GOLD,ls="--",label="竖圈")
        ax.legend(loc="upper center",bbox_to_anchor=(.5,-.30),ncol=2,handlelength=1.5,columnspacing=.9,fontsize=8.5)
    finish(fig,"motion-trajectories")


def room():
    fig,(a,b)=plt.subplots(1,2,figsize=(7.1,2.8),layout="constrained",gridspec_kw={"width_ratios":[1.25,1]})
    panel(a,"板端输出    /    正文 RMS（dBFS）")
    data=rows(6,"listening-files")
    for preset,title,color,mark in zip(["dry","small","hall"],["干声","小房间","大厅"],[GRAY,TEAL,BLUE],["s","D","o"]):
        group=[d for d in data if d["case"].startswith("listen-"+preset+"-")]
        x=[float(d["case"].split("-")[-1]) for d in group]
        y=num(group,"body_rms_dbfs")
        a.plot(x,y,color=color,marker=mark,label=title,ms=5)
        a.text(8.35,y[-1],title,va="center",color=color)
    a.set(xticks=[1,4,8],xlabel="相对距离",xlim=(.6,10.6),yticks=[-60,-54,-48,-42,-36],ylim=(-62,-34))
    ref=json.loads(source(DATA/"numerical-report.json").read_text(encoding="utf-8"))
    ref=[d for d in ref if d.get("measurement")=="low_frequency_t20"]
    panel(b,"主机实验    /    低频衰减时间（s）","x")
    for i,(k,title,col) in enumerate(zip(["target","rt60_seconds"],["设计目标","外推值"],["#B6C7D2",TEAL])):
        bars=b.barh(np.array([1,0])+.16-.32*i,num(ref,k),height=.26,color=col,label=title)
        b.bar_label(bars,fmt="%.3f",fontsize=9,padding=3)
    b.set(xlim=(0,2.03),xticks=[0,.5,1,1.5],yticks=[1,0],yticklabels=["小房间","大厅"],ylim=(-.5,1.8),xlabel="T60 / s")
    b.legend(ncol=2,loc="upper left",columnspacing=.9,handlelength=1)
    finish(fig,"room-response")


def motion():
    data=rows(7,"energy-250ms")
    cycles=rows(7,"cycles")
    names=["circle","line","radial","tilted40","front-circle"]
    fig,(a,b)=plt.subplots(1,2,figsize=(7.15,3.72),layout="constrained",gridspec_kw={"width_ratios":[2.8,1]})
    panel(a,"左、右耳能量比    /    每格 250 ms",None)
    panel(b,"周期间峰差 / LSB","x")
    ids=[bank+"-"+t for t in names for bank in ("mit_kemar","ku100")]
    levels=np.array([num([d for d in data if d["case"]==key],"lr_db") for key in ids])
    assert levels.shape==(10,40)
    peaks=[int(next(d["period_peak_lsb"] for d in cycles if d["case"]==key)) for key in ids]
    cmap=LinearSegmentedColormap.from_list("ear",[BLUE,"#F4F6F5","#C45D2B"])
    im=a.imshow(levels,aspect="auto",extent=(0,10,9.5,-.5),interpolation="nearest",vmin=-8,vmax=8,cmap=cmap)
    a.set(yticks=range(10),yticklabels=[l+"   "+bank for l in ("圆周","横穿","径向","斜圈","竖圈") for bank in ("KEMAR","KU100")],
          xticks=[0,2.5,5,7.5,10],xlabel="正文时间 / s")
    a.axvline(5,color="#213A4A",lw=1,ls="--")
    for y in np.arange(1.5,9,2):a.axhline(y,color="white",lw=3)
    bars=b.barh(range(10),peaks,height=.62,color=[BLUE,TEAL]*5)
    b.bar_label(bars,padding=3,fontsize=8.5)
    b.set(yticks=[],ylim=(9.5,-.5),xlim=(0,160),xticks=[0,60,120],xlabel="最大绝对差")
    cb=fig.colorbar(im,ax=[a,b],orientation="horizontal",fraction=.05,aspect=42,pad=.05)
    cb.set_ticks([-8,-4,0,4,8],labels=["右耳较强   −8","−4","0 dB","+4","+8   左耳较强"])
    finish(fig,"motion-energy")


def mapping():
    data=rows(8,"windows-20ms")
    fig,axes=plt.subplots(1,2,figsize=(7.1,2.42),sharey=True,layout="constrained")
    for j,(a,ch) in enumerate(zip(axes,"LR")):
        panel(a,["左路独奏    /    女声","右路独奏    /    男声"][j])
        d=[v for v in data if v["channel"]==ch]
        for side,label,col in zip("LR",["录音左路","录音右路"],[BLUE,GOLD]):
            a.plot(num(d,"source_start_s")+.01,num(d,side+"_ac_dbfs"),color=col,lw=1,label=label)
        a.set(xlabel="原素材时间 / s",xticks=np.arange(1,6)+j*5,xlim=(1+j*5,5+j*5),ylim=(-104,0))
    axes[0].set_ylabel("去直流 RMS / dBFS")
    axes[0].legend(loc="upper center",ncol=2,fontsize=8.5,handlelength=1)
    finish(fig,"p2-channels")


def controls():
    fig,(a,b)=plt.subplots(1,2,figsize=(7.1,2.8),layout="constrained",gridspec_kw={"width_ratios":[.97,1.38]})
    panel(a,"定位阶段    /    RPE 时间占比","x")
    data=rows(10,"stages")
    bars=a.barh(range(4),num(data,"rpe_percent_first_to_last_poll"),color=[BLUE,BLUE,TEAL,TEAL],height=.56)
    a.bar_label(bars,fmt="%.2f%%",padding=3,fontsize=8.6)
    a.set(yticks=range(4),yticklabels=["单源右","单源左","双源左 / 右","双源右 / 左"],xlim=(0,15.7),xticks=[0,5,10],ylim=(3.5,-.5),xlabel="调用时间 / 音频时长（%）")
    panel(b,"KU100 斜圈    /    相位与在线控制")
    d=[r for r in rows(11,"status") if r["library"]=="ku100" and r["stage"] in ["TILT","PAUSE","RESUME","RESTART"]]
    cmd=[r for r in rows(11,"switches") if r["library"]=="ku100" and r["stage"] in ["PAUSE","RESUME","RESTART"]]
    times=num(cmd,"elapsed_us")/1e6
    b.axvspan(*times[:2],color="#DCEFEA")
    b.scatter(num(d,"elapsed_us")/1e6,num(d,"motion_phase")/44100,color=BLUE,s=12)
    for x,y,label,align in zip(times,num(cmd,"motion_phase")/44100,["暂停","恢复","重启"],["right","left","left"]):
        b.axvline(x,ls=":",lw=1,c=TEAL)
        b.scatter(x,y,c=GOLD,s=23,zorder=4)
        b.text(x,8.4,label,ha=align,color=TEAL,fontsize=8.5)
    b.set(xlabel="引擎时间 / s",ylim=(-.5,9.6),yticks=[0,2,4,6,8],ylabel="周期内位置 / s")
    finish(fig,"control-phase")


def vnc():
    data=rows(12,"sessions")
    fields=["dropped","capture_xruns","playback_xruns","over_budget","service_over_budget"]
    counts=np.array([num(data,k) for k in fields]).T.astype(int)
    assert counts[1:].sum(axis=0).tolist()==[43,0,29,74,90]
    fig,(a,b)=plt.subplots(1,2,figsize=(7.15,3.05),layout="constrained",gridspec_kw={"width_ratios":[1.5,1]})
    panel(a,"各会话最终计数    /    次或块",None)
    panel(b,"最长块服务时间 / ms","x")
    a.imshow(counts,cmap=LinearSegmentedColormap.from_list("count",["#F4F7F8","#90C8C5",TEAL,BLUE]),vmin=0,vmax=40,aspect="auto")
    for (i,j),n in np.ndenumerate(counts):
        a.text(j,i,str(n),ha="center",va="center",color="white" if n>=20 else BLUE,weight="bold")
    a.set(yticks=range(6),yticklabels=["01   试跑 5 s","02   单源小房间","03   双源 4 至 8","04   双源固定 8","05   大厅斜圈","06   大厅竖圈"],
          xticks=range(5),xticklabels=["音频\n丢块","采集\n溢出","播放\n欠载","RPE\n超预算","服务\n超预算"])
    a.axhline(.5,color="white",lw=4)
    bars=b.barh(range(6),num(data,"service_max_us")/1000,color=[GRAY]+[BLUE]*5,height=.53)
    b.bar_label(bars,fmt="%.1f",padding=3,fontsize=8.5)
    b.axvline(1024000/44100,color=GOLD,ls="--",lw=1.5)
    b.set(yticks=[],xticks=[0,50,100,150],ylim=(5.5,-.5),xlim=(0,182),xlabel="虚线为 23.22 ms 预算")
    finish(fig,"vnc-sessions")

    data=rows(12,"memory")
    fig,(a,b)=plt.subplots(2,1,figsize=(7.1,2.96),layout="constrained",sharex=True)
    for ax,metric,ylabel,col in [(a,"VmRSS","Qt 常驻内存",BLUE),(b,"MemFree","系统空闲内存",TEAL)]:
        d=[v for v in data if v[metric]]
        x=num(d,"uptime")-float(data[0]["uptime"])
        y=num(d,metric)/1024
        ax.plot(x,y,color=col,lw=1.2)
        ax.fill_between(x,y,alpha=.095,color=col)
        ax.set(ylim=(0,43 if ax==a else 25),ylabel=ylabel+"\nMiB",xlim=(0,1000))
        ax.grid(axis="y",color=LIGHT)
        i=np.argmax(y) if ax==a else np.argmin(y)
        label=("采样最高 " if ax==a else "采样最低 ")+f"{y[i]:.2f} MiB"
        ax.scatter(x[i],y[i],color=GOLD,s=18,zorder=5)
        ax.annotate(label,xy=(x[i],y[i]),xytext=(720,13 if ax==a else 18),ha="center",fontsize=8.5,color=GOLD,
                    arrowprops=dict(arrowstyle="-",color=GOLD,lw=.85),bbox=dict(facecolor="white",edgecolor="none",pad=1))
    b.set_xlabel("相对首个内存样本的时间 / s")
    finish(fig,"vnc-memory")


def timing():
    data=rows(13,"sessions")
    hist=json.loads(source(DATA/"stable01-analysis.json").read_text(encoding="utf-8"))
    old=[hist["rpe_average_us_per_block"]/1000]+[hist["final"][k]/1000 for k in ("process_max_us","service_max_us","input_to_write_max_us")]
    values=np.array([old]+[[float(d[key+"_ms"]) for key in ("process_avg","process_max","service_max","input_to_write_max")] for d in data])
    manifest["metrics"]["timing_ms"]=values.tolist()
    fig,(a,b)=plt.subplots(1,2,figsize=(7.1,3.1),layout="constrained",gridspec_kw={"width_ratios":[1.3,1]})
    panel(a,"各阶段软件计时    /    ms","x")
    panel(b,"最长块服务时间占预算比例","x")
    for i,(v,color) in enumerate(zip(values,[GRAY,BLUE,TEAL])):
        bars=a.barh(np.arange(4)*1.25+(i-1)*.32,v,height=.23,color=color)
        a.bar_label(bars,fmt="%.2f",padding=2,fontsize=8)
    a.set(yticks=np.arange(4)*1.25,yticklabels=["平均处理","最长处理","最长服务","采集至写入\n最长区间"],xticks=[0,3,6,9],xlim=(0,11.6),ylim=(4.4,-.65))
    share=values[:,2]*44100/10240
    b.barh(range(3),[100]*3,height=.38,color="#E9EFF2")
    bars=b.barh(range(3),share,height=.38,color=[GRAY,BLUE,TEAL])
    b.bar_label(bars,fmt="%.1f%%",padding=4)
    b.set(yticks=range(3),yticklabels=["早期固定","双源大厅","大厅斜圈"],xticks=[0,50,100],xlim=(0,100),ylim=(2.45,-.45))
    b.set_xlabel("100% = 23.22 ms")
    finish(fig,"board-timing")

    fig,ax=plt.subplots(figsize=(7.1,2.18),layout="constrained")
    st=rows(13,"status")
    for mode,label,color,marker in zip(["dual","motion"],["双源大厅","大厅斜圈"],[BLUE,TEAL],["o","s"]):
        d=[x for x in st if x["run"]==mode]
        t=num(d,"elapsed_s")
        ax.plot(t,num(d,"service_max_us")/1000,drawstyle="steps-post",lw=1.3,color=color,marker=marker,ms=2.2,label=label)
    ev,=rows(13,"xrun-intervals")
    ax.axvspan(float(ev["after_s"]),float(ev["by_s"]),color=GOLD,alpha=.55)
    ax.annotate("播放欠载 +1   /   477.17 至 482.21 s",xy=(480,5),xytext=(200,4.25),arrowprops=dict(arrowstyle="-",color=GOLD),color=GOLD,fontsize=8.5)
    ax.set(xlim=(0,600),ylim=(3,7.55),ylabel="累计服务峰值 / ms",xlabel="引擎时间 / s")
    ax.grid(axis="y",color=LIGHT)
    ax.legend(loc="lower left",ncol=2)
    finish(fig,"long-status")



def dsp_layout():
    symbols = [x for x in rows(2,"dsp-symbols") if x["static_MPY2_in_dsp_spatial_se674"]]
    labels = ["inplace","dual_directions_inplace","float","motion_float"]
    symbols = [next(d for d in symbols if d["symbol"]=="dsp_spatial_process_"+k) for k in labels]
    fig,(a,b)=plt.subplots(1,2,figsize=(7.12,2.22),layout="constrained")
    for ax,key,title,color in [(a,"section_bytes","链接代码段长度 / B",BLUE),
                                (b,"static_MPY2_in_dsp_spatial_se674","静态 MPY2 条数",TEAL)]:
        panel(ax,title,"x")
        values=num(symbols,key)
        bars=ax.barh(range(4),values,color=color,height=.5)
        ax.bar_label(bars,fmt="%d",padding=3)
        ax.set(ylim=(3.5,-.5),xlim=(0,1.30*max(values)),yticks=[])
    a.set(yticks=range(4),yticklabels=labels,xticks=[0,500,1000,1500,2000])
    b.set_xticks([0,4,8,12])
    assert sum(values)==28
    finish(fig,"dsp-layout")


def tail_detail():
    data=rows(6,"differences")
    event,=data
    assert event["case"]=="hall-near" and event["channel"]=="R"
    center=int(event["frame_1based"])
    run,=stage(6).glob("raw/*/results/hall-near.wav")
    ref=stage(6)/"fixtures/hall-near-reference.wav"
    def right(path):
        with wave.open(str(source(path)),"rb") as f:
            assert f.getnchannels()==2 and f.getsampwidth()==2
            return np.frombuffer(f.readframes(f.getnframes()),dtype="<i2")[1::2].astype(int)
    x,y=right(run),right(ref)
    n=min(len(x),len(y))
    assert list(np.flatnonzero(x[:n]!=y[:n])+1)==[center]
    fig,(a,b)=plt.subplots(1,2,figsize=(7.15,1.79),layout="constrained",gridspec_kw={"width_ratios":[1.45,1]})
    panel(a,"大厅近场右耳    /    局部 PCM 值")
    panel(b,"板端减参考    /    LSB")
    t=np.arange(center-6,center+7)
    a.plot(t,y[t-1],color=GRAY,ls="--",lw=1.1)
    a.scatter(t,x[t-1],s=17,color=BLUE)
    a.scatter(center,x[center-1],color=GOLD,s=30,zorder=5)
    a.scatter(center,y[center-1],facecolor="white",edgecolor=GOLD,s=18,zorder=6)
    b.vlines(center,0,1,color=GOLD,lw=2)
    b.scatter(t,x[t-1]-y[t-1],color=[GOLD if i==center else BLUE for i in t],s=18)
    b.set(yticks=[0,1],ylim=(-.18,1.38))
    b.text(center+.5,1,"26 − 25 = 1",ha="left",va="center",color=GOLD,fontsize=8.5)
    for ax in (a,b):
        ax.set(xticks=[center-6,center,center+6],xlim=(center-7,center+7))
        ax.ticklabel_format(style="plain",useOffset=False)
    finish(fig,"tail-detail")


def drop_steps():
    series=rows(12,"engine-status")
    finals=rows(12,"sessions")[1:]
    fig,axes=plt.subplots(5,1,sharex=True,sharey=True,figsize=(7.1,3.44),layout="constrained")
    for a,end,label in zip(axes,finals,["02   单源小房间","03   双源变距","04   双源固定","05   大厅斜圈","06   大厅竖圈"]):
        group=[d for d in series if d["run"]==end["run"]]+[end]
        x=num(group,"processed")
        y=num(group,"dropped")
        assert np.all(np.diff(x)>=0) and np.all(np.diff(y)>=0)
        a.step(x,y,color=BLUE,where="post",lw=1.3)
        a.fill_between(x,y,step="post",color=BLUE,alpha=.12)
        change=np.flatnonzero(np.diff(y)>0)+1
        a.scatter(x[change],y[change],s=18,color=GOLD,zorder=4)
        a.set(yticks=[],ylim=(-.4,17.5),xlim=(0,1980),xticks=[0,300,600,900,1200,1500,1800])
        a.text(-.018,.47,label,ha="right",va="center",transform=a.transAxes,fontsize=9)
        a.text(1900,y[-1],str(int(y[-1])),va="center",color=BLUE)
        a.grid(axis="x",color=LIGHT)
    axes[0].set_title("累计丢块数（各行同一尺度）",loc="left",color=BLUE)
    axes[-1].set_xlabel("已处理块数")
    finish(fig,"vnc-drops")


if __name__=="__main__":
    source(index)
    dsp_layout()
    tail_detail()
    drop_steps()
    libraries()
    geometry()
    room()
    motion()
    mapping()
    controls()
    vnc()
    timing()
    for name in ["05-dual-hall-b8","06-tilt-top","07-tilt-front","08-tilt-side","09-vertical-top","10-vertical-front","11-vertical-side"]:
        p=source(stage(12)/"screenshots"/"vnc-2721"/(name+".png"))
        shutil.copyfile(p,PIC/p.name)
    output=HERE/"build/figure-data-manifest.json"
    output.parent.mkdir(exist_ok=True)
    output.write_text(json.dumps(manifest,ensure_ascii=False,indent=2),encoding="utf-8")
    print(f"Generated {len(manifest['figures'])} vector figures and copied 7 original screenshots.")
