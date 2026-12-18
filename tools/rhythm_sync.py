#!/usr/bin/env python3
"""How far apart the park rhythm game's notes and music are, measured on a
phone recording rather than guessed.

    scrcpy --audio-source=playback --audio-dup --max-size 1200 --record round.mkv
    (play, or just watch, one rhythm round, then Ctrl-C scrcpy)
    python3 tools/rhythm_sync.py round.mkv pallettown 1 [from_s]

from_s: where in the recording the round roughly starts, if the whole-file
search fails (a microphone recording, where the room blurs the music).

Two clocks are recovered from the one file:

* THE MUSIC. The emulator renders the same tune with the same synth
  (`--demo rhythm:<tune>:<tier>:music`), so cross-correlating the recording
  against it finds when the tune's 0 ms played, to well under a millisecond.
* THE PICTURE. Every frame, each lane's column above the hit rings is scanned
  for note orbs. An orb at height y is due at t + (hitY - y) / speed, and the
  speed is measured from the orbs themselves. The chart's own due times
  (the .csv the emulator writes) then give when the chart's 0 ms was drawn.

The difference is the sync error: positive means the sound comes AFTER the
note reaches its ring. scrcpy captures audio in the mixer, ahead of the
speaker, so a little speaker delay (and all Bluetooth delay) is not seen.
"""
import os
import subprocess
import sys
import tempfile

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EMU = os.path.join(ROOT, 'tools', 'emu', 'tamapoke-emu')
RATE = 16000


def run(cmd, **kw):
    return subprocess.run(cmd, check=True, capture_output=True, **kw)


def pcm(path, rate=RATE):
    raw = run(['ffmpeg', '-v', 'error', '-i', path, '-vn', '-ac', '1', '-ar', str(rate),
               '-f', 's16le', '-']).stdout
    return np.frombuffer(raw, dtype=np.int16).astype(np.float32)


def envelope(x, hop=16):
    # onset strength: positive change of the smoothed magnitude, 1 kHz frames
    m = np.abs(x)
    n = len(m) // hop
    m = m[:n * hop].reshape(n, hop).mean(axis=1)
    d = np.diff(m, prepend=m[:1])
    d[d < 0] = 0
    return d - d.mean()


def xcorr_lag(a, b):
    """lag (in samples) at which b best matches inside a: a[lag + i] ~ b[i]"""
    n = 1 << int(np.ceil(np.log2(len(a) + len(b))))
    c = np.fft.irfft(np.fft.rfft(a, n) * np.conj(np.fft.rfft(b, n)), n)
    c = np.concatenate([c[-(len(b) - 1):], c[:len(a)]])
    lag = int(np.argmax(c)) - (len(b) - 1)
    return lag, c


def music_t0(rec_audio, ref_audio):
    """recording time (s) when the reference's sample 0 plays"""
    ea, eb = envelope(rec_audio), envelope(ref_audio)
    lag, c = xcorr_lag(ea, eb)
    coarse = lag * 16
    # refine on the waveform itself within +-20 ms of the envelope's answer
    lo = max(0, coarse - 320)
    seg = rec_audio[lo:lo + len(ref_audio) + 640]
    fine, c2 = xcorr_lag(np.abs(seg) - np.abs(seg).mean(), np.abs(ref_audio) - np.abs(ref_audio).mean())
    t = (lo + fine) / RATE
    peak = c.max() / (np.sqrt((ea ** 2).sum() * (eb ** 2).sum()) + 1e-9)
    return t, peak


def frames(path, start, dur):
    """frame times (s, in the recording's own clock) and RGB frames at width
    300, for `dur` seconds from `start` only -- a whole recording would not
    fit in memory"""
    info = run(['ffprobe', '-v', 'error', '-select_streams', 'v:0', '-show_entries',
                'stream=width,height', '-of', 'csv=p=0', path]).stdout.decode().strip().split(',')
    w0, h0 = int(info[0]), int(info[1])
    W = 300
    H = int(round(h0 * W / w0 / 2)) * 2
    p = subprocess.run(['ffmpeg', '-v', 'info', '-copyts', '-ss', f'{start:.3f}', '-t', f'{dur:.3f}',
                        '-i', path, '-an', '-vf', f'scale={W}:{H},showinfo', '-fps_mode', 'passthrough',
                        '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-'], check=True, capture_output=True)
    ts = []
    for line in p.stderr.decode(errors='replace').split('\n'):
        if 'Parsed_showinfo' in line and 'pts_time:' in line:
            ts.append(float(line.split('pts_time:')[1].split()[0]))
    ts = np.array(ts)
    fr = np.frombuffer(p.stdout, dtype=np.uint8).reshape(-1, H, W, 3)
    n = min(len(fr), len(ts))
    return ts[:n], fr[:n]


LANE_RGB = np.array([(236, 84, 92), (80, 196, 112), (84, 140, 240)], dtype=np.float32)


def lane_mask(img, lane, tol=60):
    d = np.abs(img.astype(np.float32) - LANE_RGB[lane]).sum(axis=2)
    return d < tol


def find_rings(fr):
    """hit line y and lane centre xs. The rings are drawn every frame in a
    dimmed lane colour, so they are the lane-coloured pixels that PERSIST;
    the orbs pass through and do not."""
    sample = fr[::max(1, len(fr) // 60)]
    hit, xs = [], []
    for l in range(3):
        acc = sum(lane_mask(img, l, tol=130).astype(np.float32) for img in sample) / len(sample)
        acc[: acc.shape[0] // 2] = 0          # the rings are in the lower half
        ys, x = np.where(acc > 0.7)
        if len(ys) < 10:
            return None, None
        hit.append((ys.min() + ys.max()) / 2)
    # the canvas is 466 wide and fills the width, its three lanes in thirds
    W = fr.shape[2]
    xs = [int(round(W * (2 * l + 1) / 6)) for l in range(3)]
    return int(round(np.median(hit))), xs


def orb_times(ts, fr, hit_y, xs, ring_r):
    """(lane, frame time, y) for every orb centre seen above the rings"""
    out = []
    for t, img in zip(ts, fr):
        for l, x in enumerate(xs):
            col = img[: hit_y - ring_r, max(0, x - 2): x + 3]
            m = lane_mask(col, l, tol=90).any(axis=1)
            # orbs are runs of lane colour; the run's centre is the orb's
            y = 0
            while y < len(m):
                if m[y]:
                    y1 = y
                    while y1 < len(m) and m[y1]:
                        y1 += 1
                    if y1 - y >= 4:
                        out.append((l, t, (y + y1 - 1) / 2))
                    y = y1
                else:
                    y += 1
    return out


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        sys.exit(2)
    rec, tune = sys.argv[1], sys.argv[2]
    tier = sys.argv[3] if len(sys.argv) > 3 else '1'
    tmp = tempfile.mkdtemp()
    ref = os.path.join(tmp, 'ref.wav')
    run([EMU, '--wav', ref, '--demo', f'rhythm:{tune}:{tier}:music'], env=dict(os.environ, SDL_VIDEODRIVER='dummy'))
    chart = [l.split(',') for l in open(os.path.join(tmp, 'ref.csv')).read().split('\n')[1:] if l]
    due = sorted((int(r[1]), int(r[2])) for r in chart if r[0] == 'note')

    a = pcm(rec)
    b = pcm(ref)
    if len(sys.argv) > 4:
        lo = max(0, int((float(sys.argv[4]) - 5) * RATE))
        t_music, peak = music_t0(a[lo:lo + len(b) + 15 * RATE], b)
        t_music += lo / RATE
    else:
        t_music, peak = music_t0(a, b)
    print(f'music:   the tune starts at {t_music * 1000:8.1f} ms into the recording (match {peak:.2f})')

    ts, fr = frames(rec, max(0.0, t_music - 1), 31)
    hit_y, xs = find_rings(fr)
    if hit_y is None:
        print('no hit rings found: is a rhythm round in the recording?')
        sys.exit(1)
    print(f'picture: {len(ts)} frames, hit line at y={hit_y}, lanes at x={xs}')
    orbs = orb_times(ts, fr, hit_y, xs, ring_r=int(fr.shape[2] * 46 / 466) + 2)
    if len(orbs) < 50:
        print('too few notes seen to measure the picture')
        sys.exit(1)
    # The speed is whichever makes the sightings agree best: at the right one,
    # every sighting of a note names the same due time. Tracking orbs frame to
    # frame is no good at 120 Hz, where they move about a pixel a frame.
    orbs = np.array(orbs)
    due_by_lane = [np.array([d / 1000 for d, dl in due if dl == l]) for l in range(3)]

    def fit(speed):
        est = orbs[:, 1] + (hit_y - orbs[:, 2]) / speed
        cands = np.concatenate([est[orbs[:, 0] == l][::5, None] - due_by_lane[l][None, :]
                                for l in range(3)], axis=None)
        hist, edges = np.histogram(cands, bins=np.arange(cands.min(), cands.max() + 0.02, 0.01))
        rough = edges[np.argmax(hist)] + 0.005
        diffs = []
        for l in range(3):
            k = est[orbs[:, 0] == l] - rough
            d = k[:, None] - due_by_lane[l][None, :]
            near = d[np.arange(len(k)), np.argmin(np.abs(d), axis=1)]
            diffs.append(near[np.abs(near) < 0.1])
        diffs = np.concatenate(diffs)
        spread = np.percentile(np.abs(diffs - np.median(diffs)), 90) if len(diffs) else 9
        return spread, len(diffs), rough, diffs

    best = None
    for speed in np.arange(60, 600, 2.0):
        spread, n, rough, diffs = fit(speed)
        score = spread - n * 1e-6
        if n > len(orbs) * 0.5 and (best is None or score < best[0]):
            best = (score, speed, rough, diffs)
    if best is None:
        print('could not match the orbs to the chart: is this the right tune and tier?')
        sys.exit(1)
    _, speed, rough, diffs = best
    print(f'         orbs fall at {speed:.0f} px/s')
    t_pic = rough + float(np.median(diffs))
    spread = float(np.percentile(np.abs(np.array(diffs) - np.median(diffs)), 90)) * 1000
    print(f'picture: the chart starts at {t_pic * 1000:8.1f} ms into the recording '
          f'({len(diffs)} sightings, 90% within {spread:.0f} ms)')
    # and whether it holds through the round: the gap per 5 s of the chart
    est = orbs[:, 1] + (hit_y - orbs[:, 2]) / speed - t_pic
    k = est[:, None] - np.array([d / 1000 for d, _ in due])[None, :]
    j = np.argmin(np.abs(k), axis=1)
    near = k[np.arange(len(k)), j]
    chart_t = np.array([due[i][0] for i in j])
    ok = np.abs(near) < 0.1
    row = []
    for a in range(0, 30000, 5000):
        sel = ok & (chart_t >= a) & (chart_t < a + 5000)
        if sel.sum() > 20:
            row.append(f'{a // 1000:2d}-{a // 1000 + 5}s {(t_music - t_pic - np.median(near[sel])) * 1000:+5.0f}')
    print('drift:   sound minus picture, ms:  ' + '   '.join(row))
    gap = (t_music - t_pic) * 1000
    print()
    print(f'SYNC: the sound is {abs(gap):.0f} ms {"LATER" if gap > 0 else "EARLIER"} than the notes reaching their rings')
    print('      (at the mixer; the speaker adds a little more, Bluetooth a lot more)')


if __name__ == '__main__':
    main()
