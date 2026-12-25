#!/usr/bin/env python3
"""Send a moving test picture as H.264 video over UDP, for trying object detection by hand.

Needs Pillow and the GStreamer command line tools. In QGroundControl, select the video source
"UDP h.264 Video Stream" with port 5600. Stop with Ctrl+C.
"""

from __future__ import annotations

import argparse
import math
import subprocess
import sys
import time

from PIL import Image

WIDTH = 1280
HEIGHT = 720
FRAME_RATE = 30
BACKGROUND = (96, 104, 112)

MODES = {
    "slow": "the picture moves slowly from side to side",
    "fast": "a small picture moves faster than the width of a person per detection",
    "cross": "two parts of the picture cross each other, one hides the other",
    "short-loss": "the picture disappears for 1.5 of every 7 seconds, objects must keep their numbers",
    "long-loss": "the picture disappears for 5 of every 11 seconds, objects must get new numbers",
}

# Parts of the picture used by the mode "cross", relative to its size. They fit the people in bus.jpg.
LEFT_PART = (0.05, 0.35, 0.28, 0.86)
RIGHT_PART = (0.27, 0.36, 0.43, 0.82)


def swing(seconds: float, period: float) -> float:
    """Move from 0 to 1 and back with constant speed."""
    phase = (seconds / period) % 1.0
    return 2.0 * phase if phase < 0.5 else 2.0 - 2.0 * phase


def is_hidden(mode: str, seconds: float) -> bool:
    """Tell whether the picture is missing at this time."""
    if mode == "short-loss":
        return seconds % 7.0 >= 5.5
    if mode == "long-loss":
        return seconds % 11.0 >= 6.0
    return False


class Scene:
    """Draws the frames of one mode."""

    def __init__(self, picture: Image.Image, mode: str) -> None:
        self._mode = mode
        picture = picture.convert("RGB")
        if mode == "cross":
            self._sprites = [self._scaled(self._part(picture, part), 420) for part in (LEFT_PART, RIGHT_PART)]
        else:
            self._sprites = [self._scaled(picture, 300 if mode == "fast" else 620)]

    @staticmethod
    def _part(picture: Image.Image, part: tuple[float, float, float, float]) -> Image.Image:
        left, top, right, bottom = part
        return picture.crop(
            (
                round(left * picture.width),
                round(top * picture.height),
                round(right * picture.width),
                round(bottom * picture.height),
            )
        )

    @staticmethod
    def _scaled(picture: Image.Image, height: int) -> Image.Image:
        return picture.resize((round(picture.width * height / picture.height), height), Image.Resampling.LANCZOS)

    def frame(self, seconds: float) -> Image.Image:
        """Draw the frame shown at the given time."""
        canvas = Image.new("RGB", (WIDTH, HEIGHT), BACKGROUND)
        if is_hidden(self._mode, seconds):
            return canvas
        if self._mode == "cross":
            first, second = self._sprites
            position = swing(seconds, 16.0)
            canvas.paste(first, (round(position * (WIDTH - first.width)), 130))
            canvas.paste(second, (round((1.0 - position) * (WIDTH - second.width)), 170))
            return canvas
        sprite = self._sprites[0]
        period = 4.0 if self._mode == "fast" else 24.0
        x = swing(seconds, period) * (WIDTH - sprite.width)
        y = (HEIGHT - sprite.height) / 2 * (1.0 + 0.5 * math.sin(seconds))
        canvas.paste(sprite, (round(x), round(y)))
        return canvas


def sender_command(host: str, port: int) -> list[str]:
    """Build the GStreamer pipeline that reads raw frames from its standard input."""
    return [
        *("gst-launch-1.0", "-q", "fdsrc", "fd=0", "!"),
        *("rawvideoparse", "format=rgb", f"width={WIDTH}", f"height={HEIGHT}", f"framerate={FRAME_RATE}/1", "!"),
        *("videoconvert", "!", "video/x-raw,format=I420", "!"),
        *("x264enc", "tune=zerolatency", "speed-preset=ultrafast", "bitrate=6000", f"key-int-max={FRAME_RATE}", "!"),
        *("rtph264pay", "config-interval=1", "pt=96", "!"),
        *("udpsink", f"host={host}", f"port={port}", "sync=false"),
    ]


def main() -> int:
    """Send frames in real time until the duration is over or the user stops."""
    parser = argparse.ArgumentParser(
        description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog="modes:\n" + "\n".join(f"  {name:<11} {text}" for name, text in MODES.items()),
    )
    parser.add_argument("image", help="picture with people or vehicles, e.g. bus.jpg from Ultralytics")
    parser.add_argument("--mode", choices=MODES, default="slow")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=5600)
    parser.add_argument("--duration", type=float, default=math.inf, help="seconds, unlimited by default")
    arguments = parser.parse_args()

    with Image.open(arguments.image) as picture:
        scene = Scene(picture, arguments.mode)
    print(f"Sending '{arguments.mode}' to {arguments.host}:{arguments.port}: {MODES[arguments.mode]}")

    sender = subprocess.Popen(sender_command(arguments.host, arguments.port), stdin=subprocess.PIPE)
    start = time.monotonic()
    frame_number = 0
    try:
        while frame_number < arguments.duration * FRAME_RATE:
            sender.stdin.write(scene.frame(frame_number / FRAME_RATE).tobytes())
            sender.stdin.flush()
            frame_number += 1
            time.sleep(max(0.0, start + frame_number / FRAME_RATE - time.monotonic()))
    except KeyboardInterrupt:
        pass
    except BrokenPipeError:
        print("GStreamer stopped unexpectedly", file=sys.stderr)
        return 1
    finally:
        try:
            sender.stdin.close()
        except BrokenPipeError:
            pass
        sender.wait()
    return 0


if __name__ == "__main__":
    sys.exit(main())
