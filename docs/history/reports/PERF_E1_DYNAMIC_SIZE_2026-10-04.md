# E1 Feature18 Dynamic input size experiment

## Measurement conclusions and implementation decisions

On the native RTX5070/616.56, both NVIDIA original 310.8.0.0 and Lecram310.8.3.0 accept a smaller Evaluate sub-area after creation of a maximum of 1920×1080. The image is actually written in 85/70/55/40% size, and 0, D3D12 debugErrors0, and GetDeviceRemovedReason=S_OK are written outside the area. After restoring to 1920×1080, the output is the same as the independent native size instance.

**But the reduction is not equivalent to the instance pixels created at the same small size. ** The results of the two runtime libraries and four combinations are consistent; modifying the Create size parameter field cannot eliminate the differences. 3b prefers using bounded instances created at their actual size, rather than treating the maximum instance dynamic sub-region as an equivalent replacement for existing fixed-size bins. This choice ensures that the existing size contract can be compared in the future; E1 only proves the native interface/resource behavior, and does not prove the dynamic image quality or long-term stability of natural materials/HDR/other GPUs.

## experimental design

test procedure`tests/perf/NrDynamicSizeExperiment.cpp`Only the products NgxCoreHost, DlssNrRuntimeAdapter and typed parameter definitions are called; the runtime library is not modified. The author generates RGB gradient/checkerboard RGBA8 proxy input, zero motion/depth, and output writes sentinel color first. Evaluate and reset each gear 5 times; the size sequence is 1920→1632→1344→1056→768→1920, and the 16:9 height is an even number. Each file independently creates the same size reference, the same input/parameters/Evaluate 5 times.

Four combinations: change only subrect/change size field at the same time × maximum size texture/actual size texture. There are a total of 8 independent processes in the two runtime libraries; each takes ≤180s. The starting point of the maximum size and the recovery of two different byte 0s are reference deterministic tests. Exactly refer to the process that failed the acceptance and retain exit1, **Do not change these logs to PASS**.

Each group of pixel reading/CPU fence waiting only exists in this test program, not the product playback performance. v1 first checks the return value/pixel, and v2 supplements the GPU timestamp before and after Evaluate itself; v2 only reports the last Evaluate diagnostic sample in each file, not the steady-state P95 or official income.

## observation

| input dimensions | subarea size | Different bytes than standalone instances of the same size | RGBA mean absolute difference (0–255) | Writing outside subregion |
|---|---|---:|---:|---:|
| 100% | 1920×1080 | 0 | 0 | 0 |
| 85% | 1632×918 | 2,057,215 | 0.388186 | 0 |
| 70% | 1344×756 | 1,406,047 | 0.397265 | 0 |
| 55% | 1056×594 | 879,524 | 0.398506 | 0 |
| 40% | 768×432 | 446,270 | 0.376668 | 0 |
| Recovery 100% | 1920×1080 | 0 | 0 | 0 |

Lecram subrect/full v2 GPU diagnostic samples: 100%6.31024ms, 85%5.09088, 70%3.75014, 55%3.17386, 40%2.43677, recovery 100%6.11018; small independent instances are 5.89414/4.79578/3.46461/3.03728/2.76026/6.05152 respectively. Other combined original values are in CSV. The frequency changes automatically and the sample is short. These numbers are not used to calculate the release performance percentage.

## Identity, orders and evidence

- Lecram SHA256 `F95FEB54137EA11979F9B4EC4F00AFD84B5C98A5624D3388FBF6A87714A39FCC`, the existing authorized community original bytes.
- Original SHA256 `E16BCF15E16E13F527491CDF7845B2FE6521A738D8F7C9C721866A8496E1FC8E`. 
- `nr-build.py E1 build-E1-v1/v2/v3 veyra_nr_dynamic_size_experiment` Both exit0; v2 plus reject recording, v3 plus GPU timestamp, not modified model output.
- `nr-e1.py E1-v1`and`E1-v2`Completed sequentially, the two summary JSONs are in`E:/项目/Veyra/logs/perf-nr-20261004/`. 
- each`E1-v2-{Lecram|original}-{subrect|dimensions}-{full|small}`The directory contains the original console/engine/observations.csv/result.json and file-by-file dynamic/reference RGBA. EXE SHA/command/runtime identity is recorded by the driver.

Not tested below 768×432, 4K/8K/HDR and other graphics cards. It cannot be extrapolated from "40% success" that 40% of any small source is safe, nor can it be declared that the image quality is passed by debugErrors0.
