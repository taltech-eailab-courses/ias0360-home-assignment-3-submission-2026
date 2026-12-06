# IAS0360 Home Assignment 3, main part - live gesture test on the Pico

Markkus Koddala, student code 253101IAPM

Deployment and real-time test of the optimized model from HW2 (GAP head,
700 parameters, int8, TFLite Micro) on a Raspberry Pi Pico W with a Waveshare
Pico Eval Board. Classes: `negative` (stationary), `ring` (O), `slope` (L),
`wing` (W). Training, quantisation and the model C array are in the HW2 submission.

## Layout

| Path | What |
|---|---|
| `firmware/` | Pico firmware: records 2.1 s of IMU data at 2000 Hz, preprocesses, runs the model, prints the result over USB serial. It waits for a trigger byte from the host. |
| `firmware/lib/model/` | the HW2 int8 model (`gesture_model_data.cpp`), TFLite Micro wrapper |
| `firmware/src/` | C++ preprocessing, identical to the Python steps of HW2 |
| `tools/live_test.py` | host script: tells which gesture to draw, triggers the Pico, logs expected and predicted, prints statistics |
| `results/live_test_full.csv` | the logged trials of the final 52-trial test (the reported result) |
| `results/live_test_partial.csv` | an earlier partial run of 18 trials, kept for reference |
| `report/` | IEEE report source |

## Build and flash (inside the course Docker image, from the repository root)

```sh
cd main_part/firmware && mkdir -p build && cd build
cmake .. && make -j8 main
~/flash.sh main.uf2        # or: picotool load main.uf2 -f -x
```

## Run the live test (on the host, needs `pyserial`)

```sh
cd main_part
python tools/live_test.py --ping      # connection check
python tools/live_test.py             # 52 trials, 13 per class, random order
python tools/live_test.py --stats results/live_test_full.csv
```

Hold the board upright (gravity on -x), as for the HW2 own recordings. For
each trial the script prints the gesture to draw and waits for Enter. Then the
LED is blue for 1 s (get ready) and green for 2.1 s (draw the gesture), yellow
while the Pico computes, and then shows the predicted class colour.

## Expected output

One line per trial, then statistics:

```
Trial 3/52: draw  >>> RING <<<  (Enter = go, r = skip, q = quit)
  predicted slope     WRONG   (0.00, 0.31, 0.62, 0.07)
...
Overall: K/52 correct = xx.x %
Per class (expected -> correct / tries): ...
Worst predicted pattern: <class>
Confusion matrix (rows expected, columns predicted): ...
Average on the Pico: preprocessing ~310 ms, inference ~14 ms
```

On the Pico the model file is 5520 B, the tensor arena 5076 B, flash use of the
whole firmware 146 KB and RAM 61 KB.

## Result of the final test (results/live_test_full.csv)

38 of 52 correct = 73.1 %. The worst predicted pattern is **ring**.

| Expected | Tries | Correct | Predicted as |
|---|---|---|---|
| negative | 13 | 7 | negative 7, slope 5, ring 1 |
| ring | 13 | 6 | ring 6, slope 7 |
| slope | 13 | 13 | slope 13 |
| wing | 13 | 12 | wing 12, slope 1 |

Mean time on the Pico per trial: preprocessing 305.6 ms, inference 14.0 ms. The analysis is in `report/report.pdf`.
