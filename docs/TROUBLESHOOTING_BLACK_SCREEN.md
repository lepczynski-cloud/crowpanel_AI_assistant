# Troubleshooting a black screen

The default display target uses the RGB timing profile from the original working project:

```text
pixel clock: 16 MHz
horizontal:  40 / 48 / 13
vertical:    1 / 31 / 13
backlight:   command 0x10 sent five times
```

Do not replace this with generic 800x480 timing values unless you are testing a different physical panel revision.

## First check

Upload the display-only target:

```bash
pio run -e crowpanel_v12_display_test -t upload
pio device monitor -b 115200
```

The test should show color blocks and touch coordinates.

## If the screen is still black

Check Serial Monitor at `115200` baud. Useful lines include:

```text
PSRAM detected: yes
Applying known-working V1.2-compatible backlight sequence...
GT911 reset waveform applied.
Initializing RGB display with original repository timings...
Display initialization sequence finished.
```

If the display works but touch does not, try the alternate touch address:

```bash
pio run -e crowpanel_v12_display_test_touch_0x14 -t upload
```

## After a successful display test

Upload the full assistant:

```bash
pio run -e crowpanel_v12_local_ai -t upload
```
