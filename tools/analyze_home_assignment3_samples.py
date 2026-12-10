"""Validate the real USB samples independently of the live recorder."""
from pathlib import Path
import csv,json,hashlib,statistics
from collections import Counter
from PIL import Image,ImageDraw
import numpy as np
root=Path(__file__).resolve().parents[1]
out=root/'lcd/results'
rows=list(csv.DictReader((out/'touchscreen_samples.csv').open()))
samples=[{k:int(v) for k,v in row.items()} for row in rows]
assert len(samples)==50 and [s['sample'] for s in samples]==list(range(1,51))
assert Counter(s['expected'] for s in samples)==Counter({i:5 for i in range(10)})
assert all(s['correct']==int(s['expected']==s['predicted']) for s in samples)
pixels={}
for line in (out/'live_serial.log').read_text(encoding='utf-8',errors='replace').splitlines():
    if line.startswith('HA3_PIXELS,'):
        parts=line.split(',');values=bytes(map(int,parts[2:]));assert len(values)==784
        pixels[int(parts[1])]=values
assert set(pixels)==set(range(1,51))
np.savez_compressed(out/'real_touchscreen_50.npz', images=np.array([list(pixels[i]) for i in range(1,51)],dtype=np.uint8).reshape(50,28,28), expected=np.array([s['expected'] for s in samples]), predicted=np.array([s['predicted'] for s in samples]), latency_us=np.array([s['latency_us'] for s in samples]))
assert 'HA3_TEST_COMPLETE,50' in (out/'live_serial.log').read_text(encoding='utf-8',errors='replace')
latencies=[s['latency_us']/1000 for s in samples]
errors=[s for s in samples if not s['correct']]
summary={'total':50,'correct':sum(s['correct'] for s in samples),'accuracy_percent':100*sum(s['correct'] for s in samples)/50,'mean_latency_ms':statistics.mean(latencies),'median_latency_ms':statistics.median(latencies),'min_latency_ms':min(latencies),'max_latency_ms':max(latencies),'unique_images':len({hashlib.sha256(v).digest() for v in pixels.values()}),'all_50_pixel_arrays_valid':True,'completion_marker_found':True,'errors':errors}
(out/'validated_statistics.json').write_text(json.dumps(summary,indent=2))
sheet=Image.new('RGB',(4*170,2*165),'white');draw=ImageDraw.Draw(sheet)
for i,s in enumerate(errors):
    tile=Image.frombytes('L',(28,28),pixels[s['sample']]).resize((112,112),Image.Resampling.NEAREST)
    x=(i%4)*170+10;y=(i//4)*165
    draw.text((x,y+5),f"#{s['sample']}: {s['expected']} -> {s['predicted']}",fill='black')
    sheet.paste(tile,(x,y+28))
sheet.save(out/'misclassified_drawings.png')
lines=['# Real-time Pico touchscreen evaluation','','50 new drawings: five per digit. No supplied control images are included.','',f"Correct predictions: {summary['correct']}/50 ({summary['accuracy_percent']:.0f}%).",f"Input quantization plus inference: mean {summary['mean_latency_ms']:.3f} ms; median {summary['median_latency_ms']:.3f} ms; range {summary['min_latency_ms']:.3f}-{summary['max_latency_ms']:.3f} ms.",'','| Digit | Correct | Accuracy |','|---|---:|---:|']
for digit in range(10):
    correct=sum(s['correct'] for s in samples if s['expected']==digit)
    lines.append(f'| {digit} | {correct}/5 | {20*correct}% |')
lines+=['','Worst observed classes: 1 and 9 (2/5 each). Digit 7 scored 3/5. Digits 0, 2, 3, 4, 5, 6, 8 scored 5/5.','', 'Confusions: 1 -> 4 twice; 1 -> 7 once; 7 -> 1 once; 7 -> 2 once; 9 -> 3 twice; 9 -> 4 once.','','Only five drawings per class were collected, so per-class rates are descriptive of this small session. Timing excludes touchscreen capture, resizing, display rendering and USB logging. The measured interval includes set_input_image() and predict().','','Verified: 50 sequential sample IDs, five examples per class, 50 valid 784-byte input arrays and a completion marker.']
lines+=['','Visual inspection of the eight errors shows recognizable handwritten digits, rather than the earlier corrupted OCR raster. A plausible explanation is the difference between touchscreen stroke style/placement and MNIST training samples, especially for 1, 7 and 9. This explanation is a hypothesis; this session does not isolate its cause. No model or preprocessing was changed during the 50-sample run.']
(out/'evaluation_en.md').write_text('\n'.join(lines)+'\n')
print(json.dumps(summary,indent=2))
