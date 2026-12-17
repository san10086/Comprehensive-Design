BEGIN {
    FS=","
    print "block,kind,frames,dsp_us,dsp_ms,budget_ms,over_budget" > csv
}
/^DSP_TIME,/ {
    ++n
    expected = n<=215 ? 1024 : (n==216 ? 340 : 511)
    if (NF!=3 || n>217 || $2!=expected || $3!~/^[0-9]+$/ || $3<2 || $3>65534 || $3%2) bad=1
    kind = n<=215 ? "full" : (n==216 ? "partial" : "tail")
    us=$3+0
    over=(us*44100 > $2*1000000)
    printf "%d,%s,%d,%d,%.3f,%.6f,%d\n",n,kind,$2,us,us/1000,$2*1000/44100,over > csv
    if (n<=215) {
        if (n==1 || us<lo) lo=us
        if (us>hi) hi=us
        sum+=us
        late+=over
        i=n
        while (i>1 && a[i-1]>us) { a[i]=a[i-1]; i-- }
        a[i]=us
    }
}
END {
    if (bad || n!=217) { print "INVALID timing log, records =",n; exit 1 }
    print "Q15 FIR spatial40 / 44100 Hz / PCM16 stereo / 1024 frames"
    print "full=215 partial=1 tail=1 (statistics include all full blocks only)"
    printf "mean_ms=%.4f min_ms=%.3f p95_ms=%.3f max_ms=%.3f\n",sum/215000,lo/1000,a[205]/1000,hi/1000
    printf "budget_ms=%.6f over_budget=%d/215\n",1024000/44100,late
}
