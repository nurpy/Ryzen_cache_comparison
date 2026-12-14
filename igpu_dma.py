
#!/usr/bin/env python3
"""
igpu_dma.py: sustained memory traffic from the integrated Radeon GPU (no CUDA).

The iGPU lives inside the CPU's IO die and has no VRAM of its own: every buffer
is in system DRAM. A GPU buffer-to-buffer copy therefore READS and WRITES system
DRAM through the IO die's fabric and memory controllers, without crossing PCIe
and without using a CPU core to move the data.

DRAM traffic = 2 x copy rate (each copied byte is read once and written once).

Setup (Ubuntu/Debian):
    sudo apt install mesa-opencl-icd clinfo
    pip install pyopencl numpy
    export RUSTICL_ENABLE=radeonsi      # turns on Mesa's OpenCL driver for the Radeon iGPU
    clinfo -l                           # the Radeon iGPU should be listed

Run:
    RUSTICL_ENABLE=radeonsi taskset -c 11 python3 igpu_dma.py --seconds 60
    RUSTICL_ENABLE=radeonsi taskset -c 11 python3 igpu_dma.py --seconds 60 --target 10   # cap copy rate at 10 GB/s
    python3 igpu_dma.py --list          # show every OpenCL device found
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


def list_devices():
    for p in cl.get_platforms():
        for d in p.get_devices():
            kind = cl.device_type.to_string(d.type)
            print(f"  platform '{p.name}'  device '{d.name}'  type {kind}  vendor '{d.vendor}'")


def pick_device(hint, want_type):
    """Pick the first device of the wanted type whose name/vendor/platform contains `hint`."""
    for p in cl.get_platforms():
        for d in p.get_devices():
            text = f"{p.name} {d.name} {d.vendor}".lower()
            if (d.type & want_type) and hint.lower() in text:
                return d
    return None


def main():
    ap = argparse.ArgumentParser(description="iGPU memory-traffic generator (OpenCL)")
    ap.add_argument("--seconds", type=float, default=30, help="how long to run")
    ap.add_argument("--size-mb", type=int, default=128, help="size of each buffer (two are allocated)")
    ap.add_argument("--target", type=float, default=0, help="cap on COPY rate in GB/s (0 = max)")
    ap.add_argument("--hint", default="radeon", help="text to match in the device/platform/vendor name")
    ap.add_argument("--cpu", action="store_true", help="use a CPU OpenCL device (for testing only)")
    ap.add_argument("--list", action="store_true", help="list OpenCL devices and exit")
    args = ap.parse_args()

    if args.list:
        list_devices()
        return

    want = cl.device_type.CPU if args.cpu else cl.device_type.GPU
    dev = pick_device(args.hint, want)
    if dev is None:
        print(f"No {'CPU' if args.cpu else 'GPU'} OpenCL device matching '{args.hint}'. Devices found:")
        list_devices()
        print("For the Radeon iGPU: install mesa-opencl-icd and set RUSTICL_ENABLE=radeonsi")
        sys.exit(1)

    signal.signal(signal.SIGINT, on_signal)
    signal.signal(signal.SIGTERM, on_signal)

    ctx = cl.Context([dev])
    q = cl.CommandQueue(ctx)
    size = args.size_mb << 20

    src = cl.Buffer(ctx, cl.mem_flags.READ_WRITE, size)
    dst = cl.Buffer(ctx, cl.mem_flags.READ_WRITE, size)
    cl.enqueue_fill_buffer(q, src, np.uint8(1), 0, size)   # touch the memory once
    cl.enqueue_fill_buffer(q, dst, np.uint8(0), 0, size)
    q.finish()

    target = args.target * 1e9
    print(f"device: {dev.name}")
    print(f"buffers: 2 x {args.size_mb} MB, target copy rate: {args.target if target else 'max'} GB/s")
    print("  time      copy GB/s   DRAM GB/s (read+write)", flush=True)

    copied = 0
    window = 0
    t0 = time.perf_counter()
    last = t0
    while not stop and time.perf_counter() - t0 < args.seconds:
        cl.enqueue_copy(q, dst, src)     # GPU copy engine/shaders: read src, write dst
        q.finish()
        copied += size
        window += size

        if target > 0:                   # rate cap: sleep if ahead of schedule
            ahead = copied / target - (time.perf_counter() - t0)
            if ahead > 0:
                time.sleep(ahead)

        now = time.perf_counter()
        if now - last >= 1.0:
            rate = window / (now - last) / 1e9
            print(f"  {now - t0:6.1f} s  {rate:8.2f}    {2 * rate:8.2f}", flush=True)
            window = 0
            last = now

    elapsed = time.perf_counter() - t0
    rate = copied / elapsed / 1e9
    print(f"done: {elapsed:.1f} s, average copy {rate:.2f} GB/s = {2 * rate:.2f} GB/s of DRAM traffic")


if __name__ == "__main__":
    main()
