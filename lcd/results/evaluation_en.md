# Real-time Pico touchscreen evaluation

50 new drawings: five per digit. No supplied control images are included.

Correct predictions: 42/50 (84%).
Input quantization plus inference: mean 159.486 ms; median 159.517 ms; range 159.188-159.765 ms.

| Digit | Correct | Accuracy |
|---|---:|---:|
| 0 | 5/5 | 100% |
| 1 | 2/5 | 40% |
| 2 | 5/5 | 100% |
| 3 | 5/5 | 100% |
| 4 | 5/5 | 100% |
| 5 | 5/5 | 100% |
| 6 | 5/5 | 100% |
| 7 | 3/5 | 60% |
| 8 | 5/5 | 100% |
| 9 | 2/5 | 40% |

Worst observed classes: 1 and 9 (2/5 each). Digit 7 scored 3/5. Digits 0, 2, 3, 4, 5, 6, 8 scored 5/5.

Confusions: 1 -> 4 twice; 1 -> 7 once; 7 -> 1 once; 7 -> 2 once; 9 -> 3 twice; 9 -> 4 once.

Only five drawings per class were collected, so per-class rates are descriptive of this small session. Timing excludes touchscreen capture, resizing, display rendering and USB logging. The measured interval includes set_input_image() and predict().

Verified: 50 sequential sample IDs, five examples per class, 50 valid 784-byte input arrays and a completion marker.

Visual inspection of the eight errors shows recognizable handwritten digits, rather than the earlier corrupted OCR raster. A plausible explanation is the difference between touchscreen stroke style/placement and MNIST training samples, especially for 1, 7 and 9. This explanation is a hypothesis; this session does not isolate its cause. No model or preprocessing was changed during the 50-sample run.
