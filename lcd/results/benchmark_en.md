# SD-to-HTTP measurements on Pico W

The same 10,800-byte handwritten image was read from SD for every run. Each configuration was measured three times. Configuration order was rotated between repetitions. No automatic retries were used.

Timing includes SD chunk reads, JSON construction, HTTP requests, the final OCR response, USB packet status prints, and the specified delays between packets. Initial Wi-Fi connection and image verification are excluded. This is total upload time, not pure network latency.

| Chunk bytes | Delay ms | Packets | Mean ms | Min ms | Max ms | Failed/attempted HTTP | Complete uploads |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 256 | 0 | 43 | 10001.5 | 9051.5 | 11540.9 | 0/129 | 3/3 |
| 256 | 20 | 43 | 11922.7 | 9903.5 | 15682.6 | 0/129 | 3/3 |
| 256 | 100 | 43 | 13054.0 | 13001.0 | 13099.6 | 0/129 | 3/3 |
| 512 | 0 | 22 | 6655.6 | 6550.9 | 6791.7 | 0/66 | 3/3 |
| 512 | 20 | 22 | 7812.4 | 6431.9 | 9945.1 | 0/66 | 3/3 |
| 512 | 100 | 22 | 8710.7 | 8678.1 | 8761.8 | 0/66 | 3/3 |
| 1024 | 0 | 11 | 3451.1 | 3437.6 | 3463.2 | 0/33 | 3/3 |
| 1024 | 20 | 11 | 3338.0 | 3272.5 | 3405.9 | 0/33 | 3/3 |
| 1024 | 100 | 11 | 4520.2 | 4382.5 | 4702.1 | 0/33 | 3/3 |
| 2048 | 0 | 6 | 2530.2 | 2429.4 | 2626.1 | 0/18 | 3/3 |
| 2048 | 20 | 6 | 2678.3 | 2551.3 | 2839.0 | 0/18 | 3/3 |
| 2048 | 100 | 6 | 4689.7 | 2963.6 | 7922.7 | 0/18 | 3/3 |

A zero observed failure count in this small experiment does not establish reliability under other network conditions. The source SD image was verified unchanged after all 36 runs.

All 738 application-level HTTP requests completed; observed failures: 0. All 36 reconstructed server PNGs match the source image byte-for-byte, and all 36 OCR results are HELLO.

The fastest observed mean was 2530.2 ms with 2048-byte chunks and 0 ms inter-packet delay. For zero delay, 2048-byte packets were 3.95 times faster than 256-byte packets. Larger chunks reduce the number of HTTP requests and associated SD, JSON and connection overhead. Explicit delays add waiting between packets. Network variation means a 20 ms configuration may occasionally finish sooner than an individual zero-delay run. Three repeats do not establish a universal optimum.

The tested firmware had lwIP debug logging enabled; its USB logging overhead is included. These values describe this build and hotspot session, not a pure network throughput benchmark. No application-level retry loop was used.
