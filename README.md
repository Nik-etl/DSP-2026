# DSP-2026

Coursework for my 2026 Digital Signal Processing course.

Two larger projects sit alongside the weekly lecture and lab folders:

### Wave-logger
An ESP32-S3 device that measures wave period from accelerometer motion. It runs
a live FFT pipeline (Hann window, DC removal, spectral SNR gating) to report the
dominant wave frequency and period. See [`Wave-logger/`](Wave-logger/README.md).

![Example Python Plot](Wave-logger/images/example-plot.png)
*Wave logger output*

### Image Processing Mini-Project
A MATLAB pipeline that isolates a bird and extracts its outline from a photo
shot through binoculars, fusing RGB Canny edges with Otsu segmentation and a 2D
FFT low-pass. See [`image-processing-mini-project/`](image-processing-mini-project/README.md).

![the tit](image-processing-mini-project/images/otsucomb.png)

*Great Tit image processing lab output*

## Directory Layout

Weekly folders, each covering one lecture/lab topic:

| Folder | Topic |
| :--- | :--- |
| `1-signals-systems` | Signals and systems |
| `2-sampling-aliasing` | Sampling and aliasing |
| `3-discrete-time-signals` | Discrete-time signals |
| `4-Z-transform` | Z-transform |
| `5-fourier-series-transforms` | Fourier series and transforms |
| `6-digital-filters` | Digital filters |
| `7-audio-processing` | Audio processing |
| `8-image-processing` | Image processing |
| `9-image-processing-labs` | Image processing labs |
| `10-traditional-vs-ai-filters` | Traditional vs. AI filters |
| `11-image-signals-preprocessing` | Image signal preprocessing |

| Project | Topic |
| :--- | :--- |
| `Wave-logger` | ESP32 wave period logger (embedded FFT) |
| `image-processing-mini-project` | MATLAB bird detection & outline extraction |
