"""Use existing PIO headers when Windows blocks pioasm; run after cmake configure."""
from pathlib import Path
import re,json,hashlib,sys
root=Path(__file__).resolve().parents[1]
build=Path(sys.argv[1]).resolve() if len(sys.argv)>1 else root/'lab_3.2/lcd/build'
manifest=json.loads((root/'lab_3.2/lcd/config/pio/source_manifest.json').read_text())
for source,key in [
 (Path.home()/'.pico-sdk/sdk/2.2.0/src/rp2_common/pico_cyw43_driver/cyw43_bus_pio_spi.pio','cyw43_pio_source_sha256'),
 (root/'lab_3.2/lcd/lib/sd_card_driver/sd_driver/SDIO/rp2040_sdio.pio','sdio_pio_source_sha256')]:
 if hashlib.sha256(source.read_bytes()).hexdigest()!=manifest[key]:
  raise RuntimeError('PIO source changed: regenerate its header with pioasm first')

headers={
 'cyw43_bus_pio_spi.pio':root/'lab_3.2/lcd/config/pio/cyw43_bus_pio_spi.pio.h',
 'rp2040_sdio.pio':root/'lab_3.2/lcd/lib/sd_card_driver/sd_driver/rp2040_sdio.pio.h'}
ninja=build/'build.ninja'
lines=[];count=0
for line in ninja.read_text().splitlines():
 if 'COMMAND =' in line and 'pioasm.exe -o c-sdk -v 0 ' in line:
  for name,header in headers.items():
   if name+' ' in line:
    match=re.search(r' -v 0 (\S+) (\S+?)"?$',line)
    if not match:raise RuntimeError('Unexpected generator command')
    output=match.group(2).rstrip('"')
    cmake=Path.home()/'.pico-sdk/cmake/v4.3.4/bin/cmake.exe'
    line='  COMMAND = '+cmake.as_posix().replace(':','$:')+' -E copy_if_different '+header.as_posix().replace(':','$:')+' '+output.replace(':','$:')
    count+=1;break
 lines.append(line)
ninja.write_text('\n'.join(lines)+'\n')
print('Using existing PIO headers:',count)
