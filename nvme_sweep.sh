
#!/bin/bash
# nvme_sweep.sh: run the probe benchmark under increasing NVMe DMA load.
#
# The SSD DMAs straight into fio's buffers (--direct=1), which loads the IO die
# (root port -> fabric -> home agents -> memory controllers) lightly, up to the
# drive's maximum (around 6 GB/s for a PCIe 4.0 drive).
#
# READ-ONLY: fio only reads the raw device, so it is safe even on your system
# drive. Never change --rw to a write mode on a raw device; that destroys data.
#
# Usage:  sudo ./nvme_sweep.sh
# (run as root so fio can open the raw device; your SCHED_FIFO probe also works as root)

set -u

# ---- settings ---------------------------------------------------------------
DEV=/dev/nvme0n1          # your ADATA LEGEND 860 (check with: lsblk -d)
FIO_CPU=11                # core for fio; keep it (and its sibling 23) out of your probe set
PROBE="./a.out"           # probe benchmark to run under each load level
RATES="0 500m 1g 2g 3g 4g max"   # 0 = no load baseline, max = no rate cap
SETTLE=30                  # seconds to let fio reach steady state before probing
OUTDIR=nvme_results
# -----------------------------------------------------------------------------

if [ ! -b "$DEV" ]; then
    echo "error: $DEV is not a block device (check lsblk -d)" >&2
    exit 1
fi
command -v fio >/dev/null || { echo "error: fio not installed (sudo apt install fio)" >&2; exit 1; }

mkdir -p "$OUTDIR"
SUMMARY="$OUTDIR/summary.txt"
: > "$SUMMARY"

FIO_PID=""
cleanup() { [ -n "$FIO_PID" ] && kill -INT "$FIO_PID" 2>/dev/null; wait 2>/dev/null; }
trap cleanup EXIT

for RATE in $RATES; do
    echo "=================== NVMe DMA rate: $RATE ===================" | tee -a "$SUMMARY"

    if [ "$RATE" != 0 ]; then
        RATEOPT=""
        [ "$RATE" != max ] && RATEOPT="--rate=$RATE"

        # Long runtime; we stop it with SIGINT once the probe finishes.
        fio --name=dma --filename="$DEV" --readonly --rw=read \
            --bs=1M --direct=1 --ioengine=io_uring --iodepth=32 \
            --time_based --runtime=3600 \
            --cpus_allowed="$FIO_CPU" $RATEOPT \
            --output="$OUTDIR/fio_$RATE.txt" &
        FIO_PID=$!
        sleep "$SETTLE"
    fi

    # Run the probe and keep its output
    $PROBE 2>&1 | tee "$OUTDIR/probe_$RATE.txt" | tee -a "$SUMMARY"

    if [ "$RATE" != 0 ]; then
        kill -INT "$FIO_PID" 2>/dev/null      # fio writes its results on SIGINT
        wait "$FIO_PID" 2>/dev/null
        FIO_PID=""
        # Achieved bandwidth (use this on your x-axis, not the requested rate)
        BW=$(grep -m1 -o 'READ: bw=[^ ,]*' "$OUTDIR/fio_$RATE.txt")
        echo "fio achieved: ${BW:-unknown (see $OUTDIR/fio_$RATE.txt)}" | tee -a "$SUMMARY"
    fi
    echo | tee -a "$SUMMARY"
done

echo "All results in $OUTDIR/  (summary: $SUMMARY)"
