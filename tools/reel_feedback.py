"""Map a stream of mic samples and player events back to the edit."""

from bisect import bisect_right
import json
import math
import os
import subprocess
import wave

RATE = 48000
MODES = ("wide", "tall", "both")
ACTIONS = ("picture", "start", "tick", "seek", "play", "pause", "wait",
           "mode", "cut", "mark", "end", "finish")


def clip_info(path):
  """The native frame counter for one tools/record take."""
  info = subprocess.check_output([
    os.getenv("MOPPE_FFPROBE", "ffprobe"), "-v", "error", "-select_streams",
    "v:0", "-show_entries", "stream=nb_frames,avg_frame_rate,r_frame_rate,"
    "width,height", "-of", "json", path])
  streams = json.loads(info)["streams"]
  if not streams:
    raise ValueError(f"missing video in {path.name}")
  video = streams[0]
  rate = video["avg_frame_rate"]
  if rate not in ("30/1", "60/1") or rate != video["r_frame_rate"]:
    raise ValueError(f"{path.name} needs a constant frame rate, 30 or 60 fps")
  count = int(video.get("nb_frames", "0"))
  if count <= 0:
    raise ValueError(f"missing frame count in {path.name}")
  return int(rate.split("/")[0]), count, video["width"], video["height"]


def write(path, data):
  temp = path.with_suffix(path.suffix + ".tmp")
  temp.write_text(data, encoding="utf-8")
  temp.replace(path)


def dump(path, obj):
  write(path, json.dumps(obj, ensure_ascii=False, indent=2) + "\n")


def check_event(event, data):
  if not isinstance(event, dict):
    raise ValueError("invalid event")
  kind = event.get("action")
  film = next((f for f in data["films"] if f["cut"] == event.get("cut")), None)
  if (not film or kind not in ACTIONS or event.get("mode") not in MODES or
      (data.get("clips") and event["mode"] != "wide") or
      type(event.get("playing")) is not bool or
      type(event.get("sample")) is not int or event["sample"] < 0 or
      type(event.get("frame")) is not int or
      not 0 <= event["frame"] < film["frames"]):
    raise ValueError("invalid position or note")
  speed = event.get("speed", 1)
  if (type(speed) not in (int, float) or not 0 <= speed <= 1 or
      (speed == 0 and event["playing"]) or
      type(event.get("voice", False)) is not bool):
    raise ValueError("invalid playback speed or hold")
  return {k: event[k] for k in ("action", "cut", "frame", "mode", "sample",
                                "playing", "speed", "voice") if k in event}


class Timeline:
  """The microphone never seeks. The movie can, in either direction."""

  def __init__(self, data, events):
    self.fps = data["fps"]
    self.films = {f["cut"]: f for f in data["films"]}
    self.events = sorted(events, key=lambda e: e["sample"])
    self.samples = [e["sample"] for e in self.events]

  def location(self, sample):
    i = max(0, bisect_right(self.samples, sample) - 1)
    event = self.events[i]
    frame = event["frame"]
    if event["playing"] and event["action"] not in ("picture", "wait"):
      # Estimate sub-tick motion. Never interpolate across a jump, stall
      # or change of film, even if it happens in the next few frames.
      advance = ((sample - event["sample"]) * self.fps / RATE *
                 event.get("speed", 1))
      if i + 1 < len(self.events):
        nxt = self.events[i + 1]
        delta = nxt["frame"] - frame
        if (nxt["action"] not in ("seek", "cut") and
            event["cut"] == nxt["cut"] and delta >= 0):
          advance = min(advance, delta)
      frame += round(max(0, advance))
    return self.describe(event, frame)

  def describe(self, event, frame):
    film = self.films[event["cut"]]
    frame = min(frame, film["frames"] - 1)
    shots = film["shots"]
    i = bisect_right([s[0] for s in shots], frame) - 1
    start, take, first, stride = shots[i]
    original = first + (frame - start) * stride
    return dict(cut=film["cut"], title=film["title"], mode=event["mode"],
                frame=frame, time=frame / self.fps, playing=event["playing"],
                speed=event.get("speed", 1) if event["playing"] else 0,
                voice=event.get("voice", False),
                shot=i + 1, take=take, source_frame=original,
                source=original / self.fps)

  def positions(self):
    """Short index for finding a moment without analysing the voice."""
    prev = None
    for event in self.events:
      spot = self.describe(event, event["frame"])
      here = (spot["cut"], spot["mode"], spot["shot"])
      if here != prev or event["action"] not in ("picture", "tick"):
        yield dict(mic=event["sample"] / RATE, action=event["action"], **spot)
      prev = here


def read_review(folder):
  data = json.loads((folder / "edit.json").read_text())
  events = [json.loads(line) for line in
            (folder / "events.jsonl").read_text().splitlines() if line.strip()]
  if not events:
    raise ValueError("no player positions saved")
  timeline = Timeline(data, events)
  dump(folder / "index.json", list(timeline.positions()))
  return timeline


class Frames:
  """Decode sequentially during play. Reuse a still for a paused comment."""

  def __init__(self, path, timeline, width, height):
    self.path = path
    self.timeline = timeline
    self.width = width
    self.height = height
    self.proc = None
    self.source = None
    self.number = -1
    self.image = None

  def close(self):
    if self.proc:
      # Stop the decoder before closing a pipe it is still writing to.
      # FFmpeg catches TERM and tries to flush into the closed pipe.
      self.proc.kill()
      self.proc.wait()
      self.proc.stdout.close()
      self.proc = None

  def open(self, film, mode, frame):
    self.close()
    seek = str(frame / self.timeline.fps)
    args = [os.getenv("MOPPE_FFMPEG", "ffmpeg"), "-nostdin", "-loglevel",
            "error", "-filter_complex_threads", "1"]
    for view in (("wide", "tall") if mode == "both" else (mode,)):
      args += ["-threads", "2", "-ss", seek, "-i", self.path / film[view]]
    if mode == "both":
      graph = ("[0:v]scale=960:540[a];[1:v]scale=304:540[b];"
               "[a][b]hstack=shortest=1,")
    else:
      graph = "[0:v]"
    size = f"{self.width}:{self.height}"
    graph += (f"scale={size}:force_original_aspect_ratio=decrease:"
              f"force_divisible_by=2,pad={size}:(ow-iw)/2:(oh-ih)/2,setsar=1")
    args += ["-filter_complex", graph, "-an", "-threads", "1", "-f",
             "rawvideo", "-pix_fmt", "yuv420p", "-"]
    self.proc = subprocess.Popen(args, stdout=subprocess.PIPE)
    self.number = frame - 1
    self.source = (film["cut"], mode)

  def get(self, spot):
    key = spot["cut"], spot["mode"]
    n = spot["frame"]
    if key != self.source or n < self.number or n > self.number + 30:
      self.open(self.timeline.films[key[0]], key[1], n)
    while self.number < n:
      count = self.width * self.height * 3 // 2
      self.image = self.proc.stdout.read(count)
      if len(self.image) != count:
        raise ValueError(f"cannot decode {key} at frame {n}")
      self.number += 1
    return self.image


def replay(folder):
  """Picture the user was watching, with the original mic as the only audio."""
  timeline = read_review(folder)
  with wave.open(str(folder / "mic.wav")) as audio:
    samples = audio.getnframes()
  if not samples:
    raise ValueError("no microphone samples to replay")
  fps = timeline.fps
  tall = all(e["mode"] == "tall" or timeline.films[e["cut"]].get("portrait")
             for e in timeline.events)
  w, h = (720, 1280) if tall else (1280, 720)
  source = Frames(folder / "films", timeline, w, h)
  out = folder / "replay.tmp.mp4"
  encoder = [os.getenv("MOPPE_FFMPEG", "ffmpeg"), "-y", "-loglevel", "error",
             "-f", "rawvideo", "-pixel_format", "yuv420p", "-video_size",
             f"{w}x{h}", "-framerate", str(fps),
             # A raw pipe loses the original colour tags. Tell the encoder
             # the decoded samples are already 709 to avoid a second matrix.
             "-colorspace", "bt709", "-color_range", "tv",
             "-color_primaries", "bt709", "-color_trc", "bt709", "-i", "-", "-i",
             folder / "mic.wav", "-map", "0:v", "-map", "1:a", "-c:v",
             "libx264", "-threads", "4", "-preset", "veryfast", "-crf", "18",
             "-color_primaries", "bt709", "-color_trc", "bt709", "-colorspace",
             "bt709", "-c:a", "aac", "-b:a", "160k", "-movflags", "+faststart",
             out]
  try:
    with subprocess.Popen(encoder, stdin=subprocess.PIPE) as writer:
      for i in range(math.ceil(samples * fps / RATE)):
        sample = min(samples - 1, round((i + .5) * RATE / fps))
        writer.stdin.write(source.get(timeline.location(sample)))
    if writer.returncode:
      raise RuntimeError("FFmpeg could not finish the replay")
    out.replace(folder / "replay.mp4")
  finally:
    source.close()
    out.unlink(missing_ok=True)
