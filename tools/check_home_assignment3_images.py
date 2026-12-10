from pathlib import Path
import struct,json
root=Path(__file__).resolve().parents[1]
build=root/'lcd/build'
data=(build/'switching.uf2').read_bytes();flash={};erased=set()
for offset in range(0,len(data),512):
    block=data[offset:offset+512];magic1,magic2,flags,address,size,index,total,family=struct.unpack_from('<8I',block)
    assert magic1==0x0A324655 and magic2==0x9E5D5157 and size==256
    assert index//16 not in erased or address%4096!=0
    if index//16 not in erased:
        assert address%4096==0
        erased.add(index//16)
    flash[address]=block[32:288]
results={}
for name,address,limit in [('application1',0x10000000,0x140000),('application2',0x10140000,0xC0000)]:
    binary=(build/(name+'.bin')).read_bytes();assert len(binary)<=limit
    restored=b''.join(flash[a] for a in range(address,address+len(binary),256))[:len(binary)]
    assert binary==restored
    vector=address+(256 if name=='application1' else 0)
    sp,pc=struct.unpack_from('<II',flash[vector])
    assert 0x20000000<=sp<=0x20042000 and pc&1 and address<=pc<address+limit
    results[name]={'bytes':len(binary),'flash_limit_bytes':limit,'vector_address':hex(vector),'initial_sp':hex(sp),'reset_handler':hex(pc),'combined_uf2_matches_bin':True}
out=root/'lcd/results';out.mkdir(exist_ok=True)
(out/'image_validation.json').write_text(json.dumps(results,indent=2))
print(json.dumps(results,indent=2))
