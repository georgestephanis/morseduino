# TODO

## Feature Ideas

- Add a configurable WPM setting and derive letter/word gap timing automatically from it.
- Add optional iambic keyer behavior (A/B) for users practicing paddle rhythm.
- Add sidetone audio with adjustable pitch/volume and optional headphone-friendly gating.
- Add an adaptive trainer mode that increases difficulty based on recent accuracy.
- Add practice sets (letters only, numbers only, mixed, punctuation).
- Add full-word drills with a built-in dictionary and per-word accuracy tracking.
- Add an on-device settings menu (touch) for timing, mode, and sound.
- Add touch calibration and a simple visual touch test screen.
- Add stats persistence in NVS/flash (sessions, streaks, error heatmap by character).
- Add export/import of stats over serial as JSON for offline analysis.
- Add a "copy practice" mode that flashes/sounds target Morse and asks user to repeat.
- Add a "receive practice" mode where the device sends Morse and user decodes text.
- Add support for active-low paddle inputs via a compile-time flag.
- Add support for using the documented PORT.A lines (G4/G5) as default input pins.
- Add a tiny event logger with timestamps for debugging debounce and timing behavior.

## Code Quality

- Split display, input, decoder, and trainer logic into separate modules for readability.
- Add host-side unit tests for decode/encode table and gap-boundary logic.
- Add compile-time checks for buffer sizes and table consistency.
- Add CI build checks for ESP32-C6 target and linting/format validation.

## Hardware Integration

- Verify and document exact Nesso N1 pin defaults from official examples.
- Add optional battery/charging status display if accessible through board APIs.
- Add LoRa practice sharing mode (send/receive practice prompts between devices).
