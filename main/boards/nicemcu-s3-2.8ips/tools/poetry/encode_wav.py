"""Encode finalized SAPI WAVs to device-compatible Opus, using PyAV."""
import json
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import av


def encode(job):
    index, wave, output = job
    output.parent.mkdir(parents=True, exist_ok=True)
    temporary = output.with_suffix(".tmp.ogg")
    with av.open(str(wave)) as source, av.open(str(temporary), "w", format="ogg") as dest:
        stream = dest.add_stream("libopus", rate=24000, options={"frame_duration": "60", "application": "audio"})
        stream.layout = "mono"
        stream.bit_rate = 24000
        resampler = av.AudioResampler(format="s16", layout="mono", rate=24000)
        for frame in source.decode(audio=0):
            for resampled in resampler.resample(frame):
                for packet in stream.encode(resampled):
                    dest.mux(packet)
        for resampled in resampler.resample(None):
            for packet in stream.encode(resampled):
                dest.mux(packet)
        for packet in stream.encode(None):
            dest.mux(packet)
    temporary.replace(output)
    return index


def main():
    root = Path(sys.argv[1])
    jobs = json.loads((root / "synthesis-jobs.json").read_text(encoding="utf-8"))
    pending = {i: (i, root / "wav" / f"{i}.wav", root / "public" / j["audio"]) for i,j in enumerate(jobs)}
    pending = {i: j for i,j in pending.items() if not j[2].is_file()}
    with ThreadPoolExecutor(max_workers=6) as executor:
        while pending:
            ready = [j for j in pending.values() if j[1].is_file()]
            for index in executor.map(encode,ready):
                pending.pop(index)
            print(f"Encoded {len(jobs)-len(pending)}/{len(jobs)}",flush=True)
            if pending:
                if (root / "synthesis-finished").exists() and not ready:
                    raise RuntimeError(f"Missing {len(pending)} synthesized recordings")
                time.sleep(3)


if __name__ == "__main__":
    main()
