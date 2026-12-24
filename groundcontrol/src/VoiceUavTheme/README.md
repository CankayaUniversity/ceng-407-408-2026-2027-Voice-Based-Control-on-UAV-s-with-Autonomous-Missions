# Voice UAV desktop theme

Use **Application Settings → General → Color Scheme** to choose Indoor
(dark), Outdoor (light), or Cankaya (yellow and black). The theme uses the existing QGC preference and font
scale. The executable, application ID, settings location and telemetry paths
keep their QGroundControl names.

To compare the same build with stock QGC, exit the application and launch it
with `QGC_STOCK_UI=1` in its environment. Omit the variable to restore Voice UAV.
For example, from the groundcontrol directory on Ubuntu with the local build,

```sh
QT_QPA_PLATFORM=xcb .cache/local/build/Release/QGroundControl
QGC_STOCK_UI=1 QT_QPA_PLATFORM=xcb .cache/local/build/Release/QGroundControl
```

## Maintenance

- Theme.h reads the launch switch once. ScreenToolsController exposes it to QML.
- Palette.h overrides selected roles after QGCPalette builds its standard map.
  The base table contains light, dark, and optional disabled colors. Cankaya
  inherits Indoor and overrides individual roles with enabled and optional
  disabled colors. Its accent is honey yellow, with amber and red for alerts.
- The color scheme preference stores Outdoor as 0, Indoor as 1 and Cankaya as 2.
  QGCCorePlugin adds Cankaya to the selector only for Voice UAV. A stock launch
  uses the platform default if Cankaya was selected and preserves that preference.
  Keep safety colors distinct and test new text and background combinations.
- Branding.h owns the display name, application icon and desktop startup banner.
  The logo and vehicle arrow SVGs are registered under `/voice-uav` in qgcresources.qrc.
- ScreenTools.qml provides spacing, radii, heading weight and logo URLs.
  Prefer existing palette roles and these font-relative dimensions in QML.
  Keep the original expression as the fallback for theme-specific changes.

Run `python3 test/VoiceUavTheme/test_palette.py` from the groundcontrol directory
to check role names and enabled foreground/background contrast. For UI changes,
also inspect Fly, Plan, the voice confirmation dialog, task list, and Voice
Command settings in both schemes and at compact widths.
