"""Capture real touchscreen attempts over USB; never generates samples."""
from pathlib import Path
import serial, time, csv, json
from serial.tools import list_ports
out=Path(__file__).resolve().parents[1]/'lcd/results'
out.mkdir(exist_ok=True)
samples=[]
with (out/'live_serial.log').open('a',encoding='utf-8',buffering=1) as log:
    deadline=time.monotonic()+3600
    while time.monotonic()<deadline:
        ports=[p.device for p in list_ports.comports() if p.vid==0x2e8a and p.pid==0x000a]
        if not ports:time.sleep(1);continue
        try:
            with serial.Serial(ports[0],115200,timeout=1) as port:
                port.write(b'r')
                while time.monotonic()<deadline:
                    line=port.readline().decode('utf-8','replace').strip()
                    if not line:continue
                    log.write(line+'\n')
                    if line.startswith('HA3_SAMPLE,'):
                        fields=line.split(',')
                        if len(fields)!=6:continue
                        n,expected,predicted,us,correct=map(int,fields[1:])
                        if n==1:samples=[]
                        samples.append([n,expected,predicted,us,correct])
                        with (out/'touchscreen_samples.csv').open('w',newline='') as f:
                            w=csv.writer(f);w.writerow(['sample','expected','predicted','latency_us','correct']);w.writerows(samples)
                        matrix=[[0]*10 for _ in range(10)]
                        for _,e,p,_,_ in samples:
                            if 0<=p<10:matrix[e][p]+=1
                        totals=[sum(s[1]==i for s in samples) for i in range(10)]
                        per_class=[{'digit':i,'correct':matrix[i][i],'total':totals[i],'accuracy':matrix[i][i]/totals[i] if totals[i] else None} for i in range(10)]
                        valid=[c for c in per_class if c['total']]
                        result={'source':'Real touchscreen inputs captured from Pico USB','total':len(samples),'correct':sum(s[-1] for s in samples),'accuracy':sum(s[-1] for s in samples)/len(samples),'mean_latency_ms':sum(s[3] for s in samples)/len(samples)/1000,'per_class':per_class,'confusion_matrix':matrix,'worst_observed_classes':[c['digit'] for c in valid if c['accuracy']==min(v['accuracy'] for v in valid)],'at_least_50_samples':len(samples)>=50}
                        (out/'touchscreen_summary.json').write_text(json.dumps(result,indent=2))
        except (serial.SerialException,OSError):time.sleep(1)
