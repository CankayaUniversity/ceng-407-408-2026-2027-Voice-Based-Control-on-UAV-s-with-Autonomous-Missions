"""Check the Voice UAV palette without requiring a Qt installation."""

from pathlib import Path
import re
import unittest


SOURCE = Path(__file__).resolve().parents[2] / "src"
SWATCHES = [
    re.findall(r'"([^"]+)"', line)
    for line in (SOURCE / "VoiceUavTheme/Palette.h").read_text().splitlines()
    if line.lstrip().startswith('{"')
]


def luminance(rgb):
    channels = [int(rgb[i:i+2], 16) / 255 for i in (1, 3, 5)]
    linear = [c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4 for c in channels]
    return sum(c * weight for c, weight in zip(linear, (0.2126, 0.7152, 0.0722)))


class ThemeTest(unittest.TestCase):
    def test_roles(self):
        source = (SOURCE / "QmlControls/QGCPalette.cc").read_text()
        roles = re.findall(r"DECLARE_QGC_\w*COLOR\((\w+),", source)
        self.assertEqual(len(SWATCHES), len({name for name, *_ in SWATCHES}))
        for name, *_ in SWATCHES:
            self.assertIn(name, roles)

    def test_outdoor_controls(self):
        light = {row[0]: row[1] for row in SWATCHES}
        disabled = {row[0]: row[3] if len(row) == 5 else row[1] for row in SWATCHES}
        for palette, fg, bg, minimum in [
            (light, "buttonBorder", "button", 3),
            (light, "buttonBorder", "windowShade", 3),
            (disabled, "text", "windowShade", 4.5),
            (disabled, "buttonText", "button", 4.5),
            (disabled, "primaryButtonText", "primaryButton", 4.5),
            (disabled, "textFieldText", "textField", 4.5),
        ]:
            with self.subTest(foreground=fg, background=bg):
                low, high = sorted(luminance(palette[key]) for key in (fg, bg))
                self.assertGreaterEqual((high + 0.05) / (low + 0.05), minimum)

    def test_contrast(self):
        pairs = [
            ("buttonText", "button"), ("buttonHighlightText", "buttonHighlight"),
            ("primaryButtonText", "primaryButton"), ("textFieldText", "textField"),
            ("colorGrey", "textField"), ("buttonHighlight", "textField"),
            ("text", "windowShadeDark"), ("text", "brandingPurple"),
            ("text", "missionItemEditor"), ("text", "toolStripHoverColor"),
        ]
        for background in ("window", "windowShade"):
            for role in ("text", "colorGrey", "warningText", "brandingBlue", "buttonHighlight",
                         "colorRed", "colorYellow", "colorGreen", "colorOrange", "colorBlue", "colorYellowGreen"):
                pairs.append((role, background))
        for index, mode in enumerate(("light", "dark"), 1):
            palette = {row[0]: row[index] for row in SWATCHES}
            for fg, bg in pairs:
                with self.subTest(mode=mode, foreground=fg, background=bg):
                    low, high = sorted(luminance(palette[key]) for key in (fg, bg))
                    self.assertGreaterEqual((high + 0.05) / (low + 0.05), 4.5)


if __name__ == "__main__":
    unittest.main()
