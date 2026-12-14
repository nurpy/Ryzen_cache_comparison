
// gpu_dma_hip.cpp: sustained GPU DMA traffic for AMD GPUs (HIP / ROCm).
// Same behavior as gpu_dma.cu: the GPU's DMA engines move data between pinned
// system memory and the GPU's own VRAM over PCIe.
//
// Build:  hipcc -O2 -o gpu_dma_hip gpu_dma_hip.cpp
// Run:    taskset -c 11 ./gpu_dma_hip <mode> <seconds> [size_MB] [target_GBps] [device]
//           mode        h2d  = GPU reads system DRAM
//                       d2h  = GPU writes system DRAM
//                       both = both directions at once
//           seconds     how long to run (Ctrl-C / kill also stops it cleanly)
//           size_MB     size of each copy, default 256
//           target_GBps total rate cap in GB/s, 0 = as fast as possible
//           device      HIP device index, default 0 (check the printed name/bus!)
//
// Laptop GPUs are often not on ROCm's official support list. If HIP reports no
// device, try setting HSA_OVERRIDE_GFX_VERSION to the nearest supported desktop
// chip, e.g.  HSA_OVERRIDE_GFX_VERSION=11.0.0 ./gpu_dma_hip ...   (RDNA 3)
//             HSA_OVERRIDE_GFX_VERSION=10.3.0 ./gpu_dma_hip ...   (RDNA 2)

#include <hip/hip_runtime.h>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

#define CHECK(call) do { hipError_t e_ = (call); if (e_ != hipSuccess) { \
    fprintf(stderr, "%s failed: %s\n", #call, hipGetErrorString(e_)); exit(1); } } while (0)

static volatile std::sig_atomic_t g_stop = 0;
static void on_signal(int) { g_stop = 1; }

using Clock = std::chrono::steady_clock;
static double secs_since(Clock::time_point t0) {
    return std::chrono::duration<double>(Clock::now() - t0).count();
}

int main(int argc, char** argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: %s <h2d|d2h|both> <seconds> [size_MB] [target_GBps] [device]\n", argv[0]);
        return 1;
    }
    const bool do_h2d = !strcmp(argv[1], "h2d") || !strcmp(argv[1], "both");
    const bool do_d2h = !strcmp(argv[1], "d2h") || !strcmp(argv[1], "both");
    if (!do_h2d && !do_d2h) { fprintf(stderr, "mode must be h2d, d2h or both\n"); return 1; }

    const double seconds = atof(argv[2]);
    const size_t size    = (argc > 3 ? strtoull(argv[3], nullptr, 10) : 256) << 20;
    const double target  = (argc > 4 ? atof(argv[4]) : 0.0) * 1e9;   // bytes/s, 0 = unlimited
    const int    device  = (argc > 5 ? atoi(argv[5]) : 0);
    const int    DEPTH   = 4;                                         // copies queued per direction

    std::signal(SIGINT, on_signal);
    std::signal(SIGTERM, on_signal);

    // List devices so you can confirm you're using the discrete GPU, not an iGPU.
    int count = 0;
    CHECK(hipGetDeviceCount(&count));
    for (int d = 0; d < count; d++) {
        hipDeviceProp_t p;
        CHECK(hipGetDeviceProperties(&p, d));
        printf("  device %d: %s  (PCI bus %02x:%02x.0)%s\n", d, p.name, p.pciBusID,
               p.pciDeviceID, d == device ? "  <- using" : "");
    }
    if (device >= count) { fprintf(stderr, "device %d does not exist\n", device); return 1; }
    CHECK(hipSetDevice(device));

    // Sleep instead of spin while waiting on the GPU (set before allocating).
    CHECK(hipSetDeviceFlags(hipDeviceScheduleBlockingSync));

    // Pinned host buffers: the GPU DMAs into/out of them directly.
    void *h_src = nullptr, *h_dst = nullptr, *d_src = nullptr, *d_dst = nullptr;
    if (do_h2d) { CHECK(hipHostMalloc(&h_src, size, hipHostMallocDefault)); CHECK(hipMalloc(&d_dst, size)); }
    if (do_d2h) { CHECK(hipHostMalloc(&h_dst, size, hipHostMallocDefault)); CHECK(hipMalloc(&d_src, size)); }
    if (h_src) memset(h_src, 1, size);

    hipStream_t up, down;
    CHECK(hipStreamCreate(&up));
    CHECK(hipStreamCreate(&down));

    printf("mode=%s size=%zu MB depth=%d target=%s\n", argv[1], size >> 20, DEPTH,
           target > 0 ? argv[4] : "max");
    fflush(stdout);

    size_t total = 0, window = 0;
    const auto t0 = Clock::now();
    auto last_report = t0;

    while (!g_stop && secs_since(t0) < seconds) {
        for (int k = 0; k < DEPTH; k++) {
            if (do_h2d) CHECK(hipMemcpyAsync(d_dst, h_src, size, hipMemcpyHostToDevice, up));
            if (do_d2h) CHECK(hipMemcpyAsync(h_dst, d_src, size, hipMemcpyDeviceToHost, down));
        }
        CHECK(hipStreamSynchronize(up));
        CHECK(hipStreamSynchronize(down));

        const size_t moved = (size_t)DEPTH * size * (do_h2d + do_d2h);
        total  += moved;
        window += moved;

        if (target > 0) {
            const double ahead = total / target - secs_since(t0);
            if (ahead > 0)
                std::this_thread::sleep_for(std::chrono::duration<double>(ahead));
        }

        const double since = std::chrono::duration<double>(Clock::now() - last_report).count();
        if (since >= 1.0) {
            printf("  %6.1f s  %7.2f GB/s\n", secs_since(t0), window / since / 1e9);
            fflush(stdout);
            window = 0;
            last_report = Clock::now();
        }
    }

    const double elapsed = secs_since(t0);
    printf("done: %.1f s, average %.2f GB/s (%s)\n", elapsed, total / elapsed / 1e9, argv[1]);

    if (h_src) hipHostFree(h_src);
    if (h_dst) hipHostFree(h_dst);
    if (d_src) hipFree(d_src);
    if (d_dst) hipFree(d_dst);
    hipStreamDestroy(up);
    hipStreamDestroy(down);
    return 0;
}
