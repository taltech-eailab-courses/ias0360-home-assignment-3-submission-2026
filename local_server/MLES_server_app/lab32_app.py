"""Lab 3.2 endpoints using the course ONNX model and OCR functions."""
from pathlib import Path
import os
import re
import numpy as np
import onnxruntime as ort
import pytesseract
from fastapi import HTTPException
from pydantic import BaseModel
from lab31_app import app
from text_recognition import ocr_preprocessing, ocr_predict

root = Path(__file__).parent
tesseract = Path(r"C:\Program Files\Tesseract-OCR\tesseract.exe")
if tesseract.exists():
    pytesseract.pytesseract.tesseract_cmd = str(tesseract)
os.environ.setdefault("BUFFER_DIR", str(root.parent / "buffers"))
from services.temp_file_manager import prepare_storage, create_storage, store_packet, retrieve_full_data
prepare_storage()
session = ort.InferenceSession(str(root / "models" / "mnist-12.onnx"), providers=["CPUExecutionProvider"])
pending = {}

class Pixels(BaseModel):
    x: str

class Packet(Pixels):
    request_id: str
    packet_index: int
    total_packets: int

def pixels(text, count):
    try:
        values = [int(v) for v in text.strip().strip(",").split(",")]
    except ValueError:
        raise HTTPException(400, "Invalid pixel values")
    if len(values) != count or any(v < 0 or v > 255 for v in values):
        raise HTTPException(400, "Invalid pixel count or range")
    return values

@app.post("/api/v1/mnist")
def mnist(body: Pixels):
    image = np.array(pixels(body.x, 784), dtype=np.float32).reshape(1, 1, 28, 28) / 255.0
    result = session.run(None, {session.get_inputs()[0].name: image})[0]
    return {"data": str(int(np.argmax(result)))}

@app.post("/api/v1/ocr_chunked")
def ocr_packet(body: Packet):
    rid, index = body.request_id, body.packet_index
    if not re.fullmatch(r"[A-Za-z0-9_-]{1,64}", rid) or not 1 <= body.total_packets <= 43 or not 0 <= index < body.total_packets:
        raise HTTPException(400, "Invalid packet metadata")
    if index == 0:
        first_count = len(body.x.strip().strip(",").split(","))
        if first_count not in (256, 512, 1024, 2048) or (10800 + first_count - 1) // first_count != body.total_packets:
            raise HTTPException(400, "Invalid chunk size or packet count")
        pixels(body.x, first_count)
        create_storage(rid)
        pending[rid] = (0, first_count, body.total_packets)
    state = pending.get(rid)
    if state is None or state[0] != index or state[2] != body.total_packets:
        raise HTTPException(400, "Out-of-order packet")
    expected = min(state[1], 10800 - index * state[1])
    values = pixels(body.x, expected)
    store_packet(("," if index else "") + ",".join(map(str, values)), rid)
    pending[rid] = (index + 1, state[1], state[2])
    if index < body.total_packets - 1:
        return {"data": "Large request received."}
    full = retrieve_full_data(rid, index, 6)
    pending.pop(rid, None)
    image, error = ocr_preprocessing(full)
    if error:
        raise HTTPException(400, error)
    import cv2
    cv2.imwrite(str(Path(os.environ["BUFFER_DIR"]) / (rid + ".png")), image)
    return {"data": ocr_predict(image)}
