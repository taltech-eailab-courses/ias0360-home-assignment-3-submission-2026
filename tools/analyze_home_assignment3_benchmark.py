from pathlib import Path
import json,statistics
from PIL import Image
root=Path(__file__).resolve().parents[1]
out=root/'lcd/results'
data=json.loads((out/'benchmark_summary.json').read_text())
summary=data['summary']
assert data['runs']==36 and data['image_unchanged']
assert len(summary)==12 and all(r['completed_uploads']==3 for r in summary)
attempted=sum(r['attempted_requests'] for r in summary)
failed=sum(r['failed_requests'] for r in summary)
assert attempted==738
image=(out/'benchmark_image.bin').read_bytes()
start=(out/'benchmark_serial.log').stat().st_ctime
image_manifest=out/'benchmark_server_images.json'
server_images=([root/name for name in json.loads(image_manifest.read_text())] if image_manifest.exists() else [p for p in (root/'local_server/buffers').glob('id_253427_*.png') if p.stat().st_mtime>=start])
assert len(server_images)==36,(len(server_images),start)
assert all(Image.open(p).convert('L').tobytes()==image for p in server_images)
assert all(all(text=='HELLO' for text in r['ocr_results']) for r in summary)
best=min(summary,key=lambda r:r['mean_ms'])
small=next(r for r in summary if r['chunk_bytes']==256 and r['delay_ms']==0)
large=next(r for r in summary if r['chunk_bytes']==2048 and r['delay_ms']==0)
validation={'runs':36,'http_requests':attempted,'failed_http_requests':failed,'matching_server_images':36,'all_ocr_outputs':'HELLO','same_source_image_for_all_runs':True,'fastest_configuration':best,'speedup_2048_vs_256_zero_delay':small['mean_ms']/large['mean_ms']}
(out/'benchmark_validation.json').write_text(json.dumps(validation,indent=2))
with (out/'benchmark_en.md').open('a') as f:
    f.write(f"\nAll {attempted} application-level HTTP requests completed; observed failures: {failed}. All 36 reconstructed server PNGs match the source image byte-for-byte, and all 36 OCR results are HELLO.\n")
    f.write(f"\nThe fastest observed mean was {best['mean_ms']:.1f} ms with {best['chunk_bytes']}-byte chunks and {best['delay_ms']} ms inter-packet delay. For zero delay, 2048-byte packets were {small['mean_ms']/large['mean_ms']:.2f} times faster than 256-byte packets. Larger chunks reduce the number of HTTP requests and associated SD, JSON and connection overhead. Explicit delays add waiting between packets. Network variation means a 20 ms configuration may occasionally finish sooner than an individual zero-delay run. Three repeats do not establish a universal optimum.\n")
    f.write('\nThe tested firmware had lwIP debug logging enabled; its USB logging overhead is included. These values describe this build and hotspot session, not a pure network throughput benchmark. No application-level retry loop was used.\n')
print(json.dumps(validation,indent=2))
