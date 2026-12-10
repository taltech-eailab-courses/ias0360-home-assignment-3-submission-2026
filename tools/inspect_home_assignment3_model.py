from pathlib import Path
import importlib.util, json, hashlib
root=Path(__file__).resolve().parents[1]
schema_path=root/'.venv/Lib/site-packages/tensorflow/lite/python/schema_py_generated.py'
spec=importlib.util.spec_from_file_location('ha3_tflite_schema',schema_path)
schema=importlib.util.module_from_spec(spec);spec.loader.exec_module(schema)
folder=root/'lcd/model'
data=(folder/'model.tflite').read_bytes()
model=schema.Model.GetRootAsModel(data,0);graph=model.Subgraphs(0)
def tensor(index):
    t=graph.Tensors(index);q=t.Quantization()
    return {'shape':[t.Shape(i) for i in range(t.ShapeLength())],'type':t.Type(),'scale':q.Scale(0) if q and q.ScaleLength() else None,'zero_point':q.ZeroPoint(0) if q and q.ZeroPointLength() else None}
names={v:k for k,v in vars(schema.BuiltinOperator).items() if isinstance(v,int)}
ops=[]
for i in range(graph.OperatorsLength()):
    op=graph.Operators(i);code=model.OperatorCodes(op.OpcodeIndex())
    ops.append({'operation':names.get(code.BuiltinCode(),str(code.BuiltinCode())),'output':tensor(op.Outputs(0))})
metadata={'bytes':len(data),'sha256':hashlib.sha256(data).hexdigest(),'input':tensor(graph.Inputs(0)),'output':tensor(graph.Outputs(0)),'operations':ops}
(folder/'deployment_metadata.json').write_text(json.dumps(metadata,indent=2))
assert metadata['input']['shape']==[1,28,28,1]
assert metadata['output']['shape']==[1,10]
assert metadata['input']['type']==schema.TensorType.INT8
assert metadata['output']['type']==schema.TensorType.INT8
print(json.dumps(metadata,indent=2))
