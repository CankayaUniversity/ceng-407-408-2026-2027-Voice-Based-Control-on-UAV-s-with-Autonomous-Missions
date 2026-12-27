# Voice UAV desktop theme

Voice UAV uses a single honey-yellow and charcoal-black theme and hides the
QGC Color Scheme selector in **Application Settings → General**. The theme uses
the existing QGC font scale, and keeps the QGroundControl executable,
application ID, settings location and telemetry paths.

To compare the same build with stock QGC, exit the application and launch it
with `QGC_STOCK_UI=1` in its environment. Omit the variable to restore Voice UAV.
For example, from the groundcontrol directory on Ubuntu with the local build,

```sh
QT_QPA_PLATFORM=xcb .cache/local/build/Release/QGroundControl
QGC_STOCK_UI=1 QT_QPA_PLATFORM=xcb .cache/local/build/Release/QGroundControl
```

## Maintenance

- Theme.h reads the launch switch once. ScreenToolsController exposes it to QML.
- Palette.h overrides selected roles after QGCPalette builds its standard map,
  starting from QGC Dark and mirroring the result to Light so the single theme
  is always active regardless of any stored color scheme preference. Its accent
  is honey yellow, with amber and red for alerts.
- QGCCorePlugin hides `indoorPalette` while the Voice UAV theme is enabled; a
  `QGC_STOCK_UI=1` launch restores the stock Color Scheme selector.
  Keep safety colors distinct and test new text and background combinations.
- Branding.h owns the display name, application icon and desktop startup banner.
  The logo and vehicle arrow SVGs are registered under `/voice-uav` in qgcresources.qrc.
- ScreenTools.qml provides spacing, radii, heading weight and logo URLs.
  Prefer existing palette roles and these font-relative dimensions in QML.
  Keep the original expression as the fallback for theme-specific changes.

Run `python3 test/VoiceUavTheme/test_palette.py` from the groundcontrol directory
to check role names and enabled/disabled foreground/background contrast. For UI
changes, also inspect Fly, Plan, the voice confirmation dialog, task list, and
Voice Command settings at compact widths.
