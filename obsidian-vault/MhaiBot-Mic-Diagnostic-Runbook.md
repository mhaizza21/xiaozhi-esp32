# MhaiBot Mic Diagnostic Runbook

Date: 2026-08-23

## Goal

Check why MhaiBot sometimes transcribes speech incorrectly before replacing the microphone.

Analogy: this is like checking a phone call signal meter before buying a new phone. If the meter says the voice is too quiet, too loud, or full of noise, we know what to fix first.

## Firmware Slice

Status: implemented as log-only diagnostic.

Scope:

- Adds `MHAIBOT_MIC_LEVEL_DIAGNOSTIC`.
- Enabled by default for `BOARD_TYPE_Freenove_ESP32S3_DISPLAY_2_8_LCD`.
- Logs one microphone level line per second from the audio input path.
- Does not change gain, AFE, wake word, ASR, Wi-Fi, or MQTT behavior.
- Does not require the existing UDP `MIC_DIAGNOSTIC` receiver.

Expected monitor line:

```text
MIC_LEVEL_DIAG stage=resampled rate=16000 samples=960 peak=12345 peak_pct=37 avg_abs=1234 avg_pct=3 clipped=0
```

## How To Test

1. Build and flash the S3 firmware.
2. Open S3 serial monitor.
3. Keep the room quiet for 5 seconds and note `avg_abs` / `avg_pct`.
4. Speak normally from the normal robot position and note `peak_pct`, `avg_pct`, and `clipped`.
5. Speak the same phrase 3 times:

```text
Hi ESP, turn left.
Hi ESP, look up.
Hi ESP, nod.
```

## How To Read The Numbers

| Symptom | Likely meaning | First action |
|---|---|---|
| Quiet room `avg_pct` is high | Background noise or electrical noise | Move wires away from mic, check speaker echo, reduce vibration |
| Speaking `peak_pct` stays very low | Mic is too far, blocked, or too insensitive | Move mic hole closer/open, check enclosure, then consider better mic |
| `clipped` is not 0 while speaking | Audio is too loud or saturating | Increase mic distance, reduce gain if configurable, avoid shouting |
| Normal speech has clear levels but ASR is wrong | Not primarily a mic-level problem | Check language/ASR model/prompt/server path |

## Initial Decision Rule

- Do not replace the mic only from one bad transcription.
- Replace or relocate the mic if normal speech repeatedly shows weak levels or high noise.
- If levels look healthy but transcription is still wrong, investigate ASR language/model/config first.

## Stop Conditions

- Device resets while testing.
- Speaker feedback or echo causes the mic level to stay high while nobody speaks.
- `clipped` increases continuously.
- LCD, wake word, or servo behavior changes unexpectedly.
