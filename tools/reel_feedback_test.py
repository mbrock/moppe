"""Exercise the commentary timeline, recorder and export without a microphone."""
from base64 import b64encode
from contextlib import redirect_stdout
import io
import json
from pathlib import Path
import runpy
import shutil
import subprocess
import tempfile
import threading
import unittest
from urllib.error import HTTPError
from urllib.parse import quote
from urllib.request import Request, urlopen
import wave

from reel_feedback import RATE, Timeline, check_event, clip_info, dump, replay

server = runpy.run_path(str(Path(__file__).with_name("reel-feedback")))
DATA = dict(fps=30, films=[
  dict(cut="trip", title="Trip", frames=30, wide="wide.mp4", tall="tall.mp4",
       shots=[[0, "bend", 120, 1], [15, "lake", 90, 2]]),
  dict(cut="ride", title="Ride", frames=30, wide="wide.mp4", tall="tall.mp4",
       shots=[[0, "road", 60, 1]]),
])


def event(t, frame, action="picture", playing=True, cut="trip", mode="wide"):
  return dict(action=action, sample=round(t * RATE), frame=frame, cut=cut,
              mode=mode, playing=playing)


class FeedbackTest(unittest.TestCase):
  @unittest.skipUnless(shutil.which("ffmpeg") and shutil.which("ffprobe"),
                       "needs FFmpeg and ffprobe")
  def test_native_takes_preserve_framing_rate_and_filenames(self):
    with tempfile.TemporaryDirectory() as temp:
      folder = Path(temp)
      films = folder / "films"
      films.mkdir()
      tall = films / "turn #1.mp4"
      wide = films / "run.mp4"
      fast = films / "quick.mp4"
      for path, size, fps in [(tall, "90x160", 30), (wide, "160x90", 30),
                              (fast, "160x90", 60)]:
        subprocess.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i",
                        f"color=blue:s={size}:r={fps}", "-frames:v", "9",
                        "-c:v", "libx264", path], check=True)
      clips = server["clip_data"]
      self.assertEqual(clips([fast])["fps"], 60)
      for files in ([tall, tall], [tall, fast], [wide, folder / tall.name]):
        with self.assertRaises(ValueError):
          clips(files)
      data = clips([tall, wide])
      self.assertEqual([f["portrait"] for f in data["films"]], [True, False])
      self.assertNotIn("tall", data["films"][0])
      with server["screening"](films, data) as room:
        self.assertEqual(room.movies, {tall.name, wide.name})
        thread = threading.Thread(target=room.serve_forever)
        thread.start()
        try:
          url = "http://" + room.address + room.prefix + quote(tall.name)
          with urlopen(url, timeout=5) as f:
            self.assertEqual(f.read(), tall.read_bytes())
        finally:
          room.shutdown()
          thread.join()
      with self.assertRaises(ValueError):
        check_event(event(0, 0, cut=tall.name, mode="both"), data)
      dump(folder / "edit.json", data)
      first = check_event(event(0, 2, cut=tall.name), data)
      (folder / "events.jsonl").write_text(json.dumps(first) + "\n")
      with wave.open(str(folder / "mic.wav"), "wb") as w:
        w.setparams((1, 2, RATE, 0, "NONE", "not compressed"))
        w.writeframes(bytes(2 * RATE // 5))
      replay(folder)
      self.assertEqual(clip_info(folder / "replay.mp4"), (30, 6, 720, 1280))
      # Pair matching frames from two directories. Replacing the result
      # must leave an earlier review's hard link undisturbed.
      compare = runpy.run_path(str(Path(__file__).with_name("reel-compare")))
      newer = folder / "new.mp4"
      shutil.copyfile(wide, newer)
      pair = folder / "pair.mp4"
      for args in [(wide, fast, None), (wide, tall, None), (wide, newer, (2, 10))]:
        with self.assertRaises(ValueError):
          compare["compare"](pair, *args)
      for crop in [(-1, 0, 20, 20), (32, 0, 130, 20), (0, 1, 32, 0)]:
        with self.assertRaises(ValueError):
          compare["compare"](pair, wide, newer, crop=crop)
      filters = subprocess.check_output(
        ["ffmpeg", "-hide_banner", "-filters"], text=True)
      if "drawtext" in filters:
        compare["compare"](pair, wide, newer, (1, 7), square=True)
        original = films / "saved.mp4"
        original.hardlink_to(pair)
        compare["compare"](pair, wide, newer)
        self.assertEqual(clip_info(original), (30, 6, 180, 130))
        self.assertEqual(clip_info(pair), (30, 9, 320, 130))
        compare["compare"](pair, wide, newer, (2, 7),
                           crop=(43, 5, 65, 53), magnify=2)
        self.assertEqual(clip_info(pair), (30, 5, 260, 146))

  def test_pause_backwards_seek_cut_and_source_speed(self):
    timeline = Timeline(DATA, [
      event(0, 0, "start"), event(.5, 15), event(.6, 18, "pause", False),
      event(4, 18, "mark", False), event(7, 3, "seek", False),
      event(7.5, 3, "play"), event(8, 0, "cut", False, "ride", "tall")])
    def at(t):
      return timeline.location(round(t * RATE))

    self.assertEqual(at(.2)["source_frame"], 126)
    self.assertEqual(at(.5)["shot"], 2)
    self.assertEqual(at(6)["source_frame"], 96)
    self.assertEqual(at(7)["frame"], 3)
    self.assertEqual(at(7.8)["frame"], 12)
    self.assertEqual(at(8)["take"], "road")
    self.assertEqual(at(8)["mode"], "tall")
    mark, = [e for e in timeline.positions() if e["action"] == "mark"]
    self.assertEqual((mark["mic"], mark["time"], mark["source"]), (4, .6, 3.2))

  def test_hold_the_last_presented_frame_during_a_stall(self):
    t = Timeline(DATA, [event(0, 12), event(2, 13)])
    self.assertEqual(t.location(RATE)["frame"], 12)
    self.assertEqual(t.location(2 * RATE)["frame"], 13)

  def test_voice_pacing_without_frame_callbacks(self):
    events = [dict(event(0, 0, "play"), speed=.4),
              dict(event(1, 12, "pause", False), speed=0, voice=True),
              dict(event(4, 12, "play"), speed=.6)]
    t = Timeline(DATA, [check_event(e, DATA) for e in events])
    self.assertEqual(t.location(RATE // 2)["frame"], 6)
    held = t.location(3 * RATE)
    self.assertTrue(held["voice"])
    self.assertEqual((held["frame"], held["speed"]), (12, 0))
    self.assertEqual(t.location(9 * RATE // 2)["frame"], 21)
    for speed in [0, -1, 2, float("nan"), True, ".5"]:
      with self.assertRaises(ValueError):
        check_event(dict(event(0, 1), speed=speed), DATA)

  def test_only_the_shown_films_and_valid_positions(self):
    for e in (event(0, 30), event(-1, 0), event(0, 5, cut="../file"),
              event(0, 1, mode="missing"), event(0, 1.5), None):
      with self.subTest(e=e), self.assertRaises(ValueError):
        check_event(e, DATA)

  def test_media_seeks(self):
    interval = server["byte_range"]
    for value, expected in [(None, (0, 10)), ("bytes=4-", (4, 10)),
                            ("bytes=0-1", (0, 2)), ("bytes=9-20", (9, 10)),
                            ("bytes=-3", (7, 10))]:
      self.assertEqual(interval(value, 10), expected)
    for value in ("bytes=10-", "bytes=-0", "bytes=-", "bytes=6-1"):
      with self.assertRaises(ValueError):
        interval(value, 10)

  def test_loopback_incremental_save_and_retry(self):
    with tempfile.TemporaryDirectory() as temp, redirect_stdout(io.StringIO()):
      work = Path(temp)
      for name in ("wide.mp4", "tall.mp4"):
        (work / name).write_bytes(b"0123456789")
      with server["screening"](work, DATA) as room:
        thread = threading.Thread(target=room.serve_forever)
        thread.start()
        origin = "http://" + room.address
        url = origin + room.prefix

        def post(path, obj, source=origin):
          req = Request(url + path, json.dumps(obj).encode(),
                        {"Content-Type": "application/json", "Origin": source})
          with urlopen(req, timeout=5) as r:
            return json.load(r)

        try:
          with self.assertRaises(HTTPError) as denied:
            post("start", {}, "https://example.org")
          self.assertEqual(denied.exception.code, 403)
          denied.exception.close()
          with self.assertRaises(HTTPError) as missing:
            urlopen(url + "../edit.json")
          missing.exception.close()
          req = Request(url + "wide.mp4", headers={"Range": "bytes=2-5"})
          with urlopen(req) as f:
            self.assertEqual((f.status, f.read()), (206, b"2345"))
          tag = post("start", {})["id"]
          folder = work / "feedback" / tag
          audio = bytes(range(96))
          chunk = dict(seq=0, offset=0, audio=b64encode(audio).decode(),
                       events=[event(0, 9)])
          self.assertEqual(post(tag, chunk)["samples"], 48)
          self.assertEqual(post(tag, chunk)["samples"], 48)
          with self.assertRaises(HTTPError) as offset:
            post(tag, dict(chunk, seq=1, offset=49))
          offset.exception.close()
          with wave.open(str(folder / "mic.wav")) as mic:
            self.assertEqual(mic.getframerate(), RATE)
            self.assertEqual(mic.readframes(100), audio)
          saved = (folder / "events.jsonl").read_text().splitlines()
          self.assertEqual(len(saved), 1)
          # A later edit may replace the old movie while we are talking.
          (work / "next").write_bytes(b"edited")
          (work / "next").replace(work / "wide.mp4")
          self.assertEqual((folder / "films/wide.mp4").read_bytes(),
                           b"0123456789")
        finally:
          room.shutdown()
          thread.join()
          for s in room.sessions.values():
            s.wav.close()
            s.file.close()
            s.events.close()

  @unittest.skipUnless(shutil.which("ffmpeg") and shutil.which("ffprobe"),
                       "needs FFmpeg and ffprobe")
  def test_export_uses_mic_duration_and_revisits_the_same_frame(self):
    with tempfile.TemporaryDirectory() as temp:
      folder = Path(temp)
      films = folder / "films"
      films.mkdir()
      dump(folder / "edit.json", DATA)
      events = [event(0, 2), event(.3, 22, "pause", False),
                event(.8, 2, "seek", False), event(.9, 22, mode="both")]
      (folder / "events.jsonl").write_text(
        "".join(json.dumps(e) + "\n" for e in events))
      with wave.open(str(folder / "mic.wav"), "wb") as w:
        w.setparams((1, 2, RATE, 0, "NONE", "not compressed"))
        w.writeframes(bytes(2 * RATE))
      subprocess.run([
        "ffmpeg", "-v", "error", "-f", "lavfi", "-i",
        "color=black:s=160x90:r=30:d=1",
        "-vf", "drawbox=c=white:t=fill:enable='gte(n,15)'",
        "-c:v", "libx264", films / "wide.mp4"], check=True)
      shutil.copy(films / "wide.mp4", films / "tall.mp4")
      replay(folder)
      movie = folder / "replay.mp4"
      pixels = subprocess.check_output([
        "ffmpeg", "-v", "error", "-i", movie, "-vf", "scale=1:1",
        "-pix_fmt", "gray", "-f", "rawvideo", "-"])
      self.assertEqual(len(pixels), 30)
      self.assertEqual([x > 128 for x in pixels],
                       [False]*9 + [True]*15 + [False]*3 + [True]*3)
      meta = json.loads(subprocess.check_output([
        "ffprobe", "-v", "error", "-show_streams", "-of", "json", movie]))
      video, audio = meta["streams"]
      self.assertEqual(audio["sample_rate"], "48000")
      self.assertAlmostEqual(float(video["duration"]), float(audio["duration"]),
                             delta=1/30)


if __name__ == "__main__":
  unittest.main()
