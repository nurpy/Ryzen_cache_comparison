
// gpu_dma.cu — sustained GPU DMA traffic generator for fabric-load experiments.
//
// The GPU's copy engines DMA directly to/from *pinned* host memory, so this
// loads the CPU's IO die (root port -> fabric -> home agents -> memory
// controllers -> DRAM) without using a CPU core to move the data.
//
// Build:  nvcc -O2 -o gpu_dma gpu_dma.cu
// Run:    taskset -c 11 ./gpu_dma <mode> <seconds> [size_MB] [target_GBps]
//           mode        h2d  = GPU reads system DRAM
//                       d2h  = GPU writes system DRAM
//                       both = both directions at once (max load)
//           seconds     how long to run (Ctrl-C or kill also stops it cleanly)
//           size_MB     size of each copy, default 256
//           target_GBps total rate cap in GB/s, 0 or omitted = as fast as possible
//
// Example: taskset -c 11 ./gpu_dma both 60 256 20

#include <cuda_runtime.h>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

#define CHECK(call) do { cudaError_t e_ = (call); if (e_ != cudaSuccess) { \
    fprintf(stderr, "%s failed: %s\n", #call, cudaGetErrorString(e_)); exit(1); } } while (0)

static volatile std::sig_atomic_t g_stop = 0;
static void on_signal(int) { g_stop = 1; }

using Clock = std::chrono::steady_clock;
static double secs_since(Clock::time_point t0) {
    return std::chrono::duration<double>(Clock::now() - t0).count();
}

int main(int argc, char** argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: %s <h2d|d2h|both> <seconds> [size_MB] [target_GBps]\n", argv[0]);
        return 1;
    }
    const bool do_h2d = !strcmp(argv[1], "h2d") || !strcmp(argv[1], "both");
    const bool do_d2h = !strcmp(argv[1], "d2h") || !strcmp(argv[1], "both");
    if (!do_h2d && !do_d2h) { fprintf(stderr, "mode must be h2d, d2h or both\n"); return 1; }

    const double seconds = atof(argv[2]);
    const size_t size    = (argc > 3 ? strtoull(argv[3], nullptr, 10) : 256) << 20;
    const double target  = (argc > 4 ? atof(argv[4]) : 0.0) * 1e9;   // bytes/s, 0 = unlimited

    std::signal(SIGINT, on_signal);
    std::signal(SIGTERM, on_signal);

    // Sleep instead of spin while waiting on the GPU, so this thread doesn't
    // burn a CPU core at 100% (must be set before any other CUDA call).
    CHECK(cudaSetDeviceFlags(cudaDeviceScheduleBlockingSync));

    // Pinned host buffers: required so the GPU DMAs directly. Pageable memory
    // would make the driver memcpy through a staging buffer with a CPU core.
    void *h_src = nullptr, *h_dst = nullptr, *d_src = nullptr, *d_dst = nullptr;
    if (do_h2d) { CHECK(cudaMallocHost(&h_src, size)); CHECK(cudaMalloc(&d_dst, size)); }
    if (do_d2h) { CHECK(cudaMallocHost(&h_dst, size)); CHECK(cudaMalloc(&d_src, size)); }
    if (h_src) memset(h_src, 1, size);   // touch pages once so they're really allocated

    cudaStream_t up, down;
    CHECK(cudaStreamCreate(&up));
    CHECK(cudaStreamCreate(&down));

    printf("mode=%s size=%zu MB target=%s\n", argv[1], size >> 20,
           target > 0 ? argv[4] : "max");
    fflush(stdout);

    size_t total = 0, window = 0;
    const auto t0 = Clock::now();
    auto last_report = t0;

    while (!g_stop && secs_since(t0) < seconds) {

	const int DEPTH = 4;   // copies queued per direction before waiting

	for (int k = 0; k < DEPTH; k++) {
		if (do_h2d) CHECK(cudaMemcpyAsync(d_dst, h_src, size, cudaMemcpyHostToDevice, up));
		if (do_d2h) CHECK(cudaMemcpyAsync(h_dst, d_src, size, cudaMemcpyDeviceToHost, down));
	}


        CHECK(cudaStreamSynchronize(up));
        CHECK(cudaStreamSynchronize(down));

        const size_t moved = DEPTH*  size * (do_h2d + do_d2h);
        total  += moved;
        window += moved;

        // Rate cap: if we're ahead of the target, sleep until we're back on schedule.
        if (target > 0) {
            const double ahead = total / target - secs_since(t0);
            if (ahead > 0)
                std::this_thread::sleep_for(std::chrono::duration<double>(ahead));
        }

        // Report achieved bandwidth about once per second.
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

    if (h_src) cudaFreeHost(h_src);
    if (h_dst) cudaFreeHost(h_dst);
    if (d_src) cudaFree(d_src);
    if (d_dst) cudaFree(d_dst);
    cudaStreamDestroy(up);
    cudaStreamDestroy(down);
    return 0;
}
