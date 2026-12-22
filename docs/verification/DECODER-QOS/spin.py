# A program without a window that keeps one core busy: work done and the kind of core, every 5 s.
import ctypes, time, sys
k=ctypes.windll.kernel32; n=int(sys.argv[1]); end=time.perf_counter()+n; mark=time.perf_counter()+5; work=0; cores=[0,0]
while time.perf_counter()<end:
    for _ in range(20000): work+=1
    cores[k.GetCurrentProcessorNumber()>=12]+=1
    if time.perf_counter()>=mark: print(f'{n-(end-time.perf_counter()):.0f}s work {work/1e6:.0f}M performance {100*cores[0]/sum(cores):.0f}%',flush=True); work=0; cores=[0,0]; mark+=5
