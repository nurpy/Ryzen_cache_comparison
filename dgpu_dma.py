
#!/usr/bin/env python3
"""
dgpu_dma.py: sustained PCIe DMA traffic for a discrete AMD GPU using OpenCL (no ROCm needed).

Copies run between a buffer in SYSTEM memory (ALLOC_HOST_PTR) and a buffer in the
GPU's own VRAM, so every byte crosses PCIe and touches system DRAM:
    h2d  = GPU DMA reads system DRAM   (host buffer -> VRAM)
    d2h  = GPU DMA writes system DRAM  (VRAM -> host buffer)
    both = both at once, on separate queues

Sanity check: if the reported rate is higher than your PCIe link can carry
(check `sudo lspci -vv -s <gpu> | grep LnkSta` during a run), the driver put the
"host" buffers in VRAM and the copies never left the GPU.

Setup (Ubuntu/Debian):
    sudo apt install mesa-opencl-icd clinfo
    pip install pyopencl numpy
    export RUSTICL_ENABLE=radeonsi
    python3 dgpu_dma.py --list          # find your discrete GPU's name

Run:
    RUSTICL_ENABLE=radeonsi taskset -c 11 python3 dgpu_dma.py both --seconds 30 --hint "RX 7600"
    RUSTICL_ENABLE=radeonsi taskset -c 11 python3 dgpu_dma.py h2d --seconds 60 --target 8
"""
import argparse
import signal
import sys
import time

import numpy as np
import pyopencl as cl

stop = False


def on_signal(*_):
    global stop
    stop = True


def all_devices():
    for p in cl.get_platforms():
        for d in p.get_devices():
            yield p, d


def list_devices():
    for p, d in all_devices():
        kind = cl.device_type.to_string(d.type)
        mem = d.global_mem_size >> 20
        print(f"  platform '{p.name}'  device '{d.name}'  type {kind}  mem {mem} MB")


def pick_device(hint, want_type):
    for p, d in all_devices():
        text = f"{p.name} {d.name} {d.vendor}".lower()
        if (d.type & want_type) and hint.lower() in text:
            return d
    return None


def main():
    ap = argparse.ArgumentParser(description="discrete-GPU PCIe DMA traffic generator (OpenCL)")
    ap.add_argument("mode", nargs="?", choices=["h2d", "d2h", "both"], default="both")
    ap.add_argument("--seconds", type=float, default=30)
    ap.add_argument("--size-mb", type=int, default=256, help="size of each copy")
    ap.add_argument("--depth", type=int, default=4, help="copies queued per direction before waiting")
    ap.add_argument("--target", type=float, default=0, help="total rate cap in GB/s (0 = max)")
    ap.add_argument("--hint", default="radeon", help="text to match in device/platform name")
    ap.add_argument("--cpu", action="store_true", help="use a CPU OpenCL device (testing only)")
    ap.add_argument("--list", action="store_true", help="list OpenCL devices and exit")
    args = ap.parse_args()

    if args.list:
        list_devices()
        return

    want = cl.device_type.CPU if args.cpu else cl.device_type.GPU
    dev = pick_device(args.hint, want)
    if dev is None:
        print(f"No matching device for '{args.hint}'. Devices found:")
        list_devices()
        print("Tip: install mesa-opencl-icd and set RUSTICL_ENABLE=radeonsi")
        sys.exit(1)

    do_h2d = args.mode in ("h2d", "both")
    do_d2h = args.mode in ("d2h", "both")

    signal.signal(signal.SIGINT, on_signal)
    signal.signal(signal.SIGTERM, on_signal)

    ctx = cl.Context([dev])
    up = cl.CommandQueue(ctx)       # one queue per direction so they can overlap
    down = cl.CommandQueue(ctx)
    size = args.size_mb << 20
    mf = cl.mem_flags

    # Host-side buffers in system memory the GPU can DMA to/from directly.
    # Device-side buffers are plain buffers, which a discrete GPU puts in VRAM.
    if do_h2d:
        host_src = cl.Buffer(ctx, mf.READ_ONLY | mf.ALLOC_HOST_PTR, size)
        dev_dst = cl.Buffer(ctx, mf.READ_WRITE, size)
        cl.enqueue_fill_buffer(up, host_src, np.uint8(1), 0, size)
        cl.enqueue_fill_buffer(up, dev_dst, np.uint8(0), 0, size)
    if do_d2h:
        dev_src = cl.Buffer(ctx, mf.READ_WRITE, size)
        host_dst = cl.Buffer(ctx, mf.WRITE_ONLY | mf.ALLOC_HOST_PTR, size)
        cl.enqueue_fill_buffer(down, dev_src, np.uint8(1), 0, size)
        cl.enqueue_fill_buffer(down, host_dst, np.uint8(0), 0, size)
    up.finish()
    down.finish()

    target = args.target * 1e9
    print(f"device: {dev.name}")
    print(f"mode={args.mode} size={args.size_mb} MB depth={args.depth} "
          f"target={args.target if target else 'max'} GB/s", flush=True)

    total = 0
    window = 0
    t0 = time.perf_counter()
    last = t0
    while not stop and time.perf_counter() - t0 < args.seconds:
        for _ in range(args.depth):
            if do_h2d:
                cl.enqueue_copy(up, dev_dst, host_src)    # GPU reads system DRAM
            if do_d2h:
                cl.enqueue_copy(down, host_dst, dev_src)  # GPU writes system DRAM
        up.finish()
        down.finish()

        moved = args.depth * size * (do_h2d + do_d2h)
        total += moved
        window += moved

        if target > 0:
            ahead = total / target - (time.perf_counter() - t0)
            if ahead > 0:
                time.sleep(ahead)

        now = time.perf_counter()
        if now - last >= 1.0:
            print(f"  {now - t0:6.1f} s  {window / (now - last) / 1e9:7.2f} GB/s", flush=True)
            window = 0
            last = now

    elapsed = time.perf_counter() - t0
    print(f"done: {elapsed:.1f} s, average {total / elapsed / 1e9:.2f} GB/s ({args.mode})")


if __name__ == "__main__":
    main()
