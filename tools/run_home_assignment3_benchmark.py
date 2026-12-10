"""Capture measurements emitted by the physical Pico SD/HTTP experiment."""
from pathlib import Path
from serial.tools import list_ports
import serial,time,csv,json,statistics
from PIL import Image
root=Path(__file__).resolve().parents[1]
out=root/'lcd/results'
rows=[];complete=False;image=None
deadline=time.monotonic()+1200
with (out/'benchmark_serial.log').open('w',encoding='utf-8',buffering=1) as log:
    while time.monotonic()<deadline:
        ports=[p.device for p in list_ports.comports() if p.vid==0x2e8a and p.pid==10]
        if not ports:time.sleep(.5);continue
        try:
            with serial.Serial(ports[0],115200,timeout=1) as port:
                time.sleep(.5);port.write(b'b')
                while time.monotonic()<deadline:
                    line=port.readline().decode('utf-8','replace').strip()
                    if not line:continue
                    log.write(line+'\n')
                    if line.startswith('HA3_BENCHMARK_ERROR'):raise RuntimeError(line)
                    if line.startswith('HA3_BENCHMARK_PIXELS,'):
                        image=bytes(map(int,line.split(',')[1:]));assert len(image)==10800
                        (out/'benchmark_image.bin').write_bytes(image)
                        Image.frombytes('L',(180,60),image).save(out/'benchmark_image.png')
                    if line.startswith('HA3_BENCHMARK_RESULT\t'):
                        parts=line.split('\t',8);assert len(parts)==9,line
                        size,delay,repeat,us,attempted,failed,ok=map(int,parts[1:8])
                        row=dict(chunk_bytes=size,delay_ms=delay,repeat=repeat,elapsed_ms=us/1000,attempted_requests=attempted,failed_requests=failed,complete=bool(ok),ocr=parts[8])
                        rows.append(row)
                        with (out/'benchmark_runs.csv').open('w',newline='') as f:
                            writer=csv.DictWriter(f,fieldnames=row.keys());writer.writeheader();writer.writerows(rows)
                        print(f"{len(rows)}/36: chunk={size}, delay={delay}, repeat={repeat}, {us/1000:.1f} ms, failures={failed}, OCR={parts[8]}",flush=True)
                    if line.startswith('HA3_BENCHMARK_COMPLETE'):
                        assert line.endswith('image_unchanged=1'),line
                        complete=True;break
            if complete:break
        except serial.SerialException:
            time.sleep(.5)
assert complete and len(rows)==36 and image is not None,'Incomplete hardware experiment'
assert len({(r['chunk_bytes'],r['delay_ms'],r['repeat']) for r in rows})==36
summary=[]
for size in [256,512,1024,2048]:
    for delay in [0,20,100]:
        group=[r for r in rows if r['chunk_bytes']==size and r['delay_ms']==delay];assert len(group)==3
        summary.append(dict(chunk_bytes=size,delay_ms=delay,packets_per_upload=(10800+size-1)//size,mean_ms=statistics.mean(r['elapsed_ms'] for r in group),min_ms=min(r['elapsed_ms'] for r in group),max_ms=max(r['elapsed_ms'] for r in group),failed_requests=sum(r['failed_requests'] for r in group),attempted_requests=sum(r['attempted_requests'] for r in group),completed_uploads=sum(r['complete'] for r in group),ocr_results=[r['ocr'] for r in group]))
result=dict(source='Physical Pico W reading the same real handwritten HELLO image from SD; laptop captures USB only',runs=36,image_unchanged=True,summary=summary)
(out/'benchmark_summary.json').write_text(json.dumps(result,indent=2))
lines=['# SD-to-HTTP measurements on Pico W','','The same 10,800-byte handwritten image was read from SD for every run. Each configuration was measured three times. Configuration order was rotated between repetitions. No automatic retries were used.','','Timing includes SD chunk reads, JSON construction, HTTP requests, the final OCR response, USB packet status prints, and the specified delays between packets. Initial Wi-Fi connection and image verification are excluded. This is total upload time, not pure network latency.','','| Chunk bytes | Delay ms | Packets | Mean ms | Min ms | Max ms | Failed/attempted HTTP | Complete uploads |','|---:|---:|---:|---:|---:|---:|---:|---:|']
for r in summary:lines.append(f"| {r['chunk_bytes']} | {r['delay_ms']} | {r['packets_per_upload']} | {r['mean_ms']:.1f} | {r['min_ms']:.1f} | {r['max_ms']:.1f} | {r['failed_requests']}/{r['attempted_requests']} | {r['completed_uploads']}/3 |")
lines+=['','A zero observed failure count in this small experiment does not establish reliability under other network conditions. The source SD image was verified unchanged after all 36 runs.']
(out/'benchmark_en.md').write_text('\n'.join(lines)+'\n')
print('BENCHMARK VERIFIED COMPLETE: 36 hardware runs, same image unchanged.',flush=True)
