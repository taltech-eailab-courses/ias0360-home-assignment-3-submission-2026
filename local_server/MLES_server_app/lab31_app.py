"""Lightweight course API for Lab 3.1, without unrelated model imports."""
from pathlib import Path
import sys
from fastapi import FastAPI
from pydantic import BaseModel

sys.path.insert(0, str(Path(__file__).parent / "models"))
from example_model import ModelA, SamplePredictIn

app = FastAPI(title="Lab 3 API")
model = ModelA()

class Greet(BaseModel):
    name: str

@app.get("/api/v1/healthcheck")
def healthcheck():
    return {"data": "healthy"}

@app.post("/api/v1/greet")
def greet(body: Greet):
    return {"data": f"Hello, {body.name}!"}

@app.post("/api/v1/predict_a")
def predict(body: SamplePredictIn):
    return {"data": str(model.predict(body.x))}
