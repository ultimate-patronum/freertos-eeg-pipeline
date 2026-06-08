# EEG Sensor Acquisition Pipeline — FreeRTOS-Inspired Architecture in C

A real-time signal processing pipeline modeled on FreeRTOS task/queue architecture,
simulating the kind of embedded DSP pipelines used in neural signal acquisition systems.
Built as a portfolio project connecting embedded systems coursework to EEG lab experience.

---

## Architecture

    [sensor_read_task]  →  sensor_queue  →  [signal_process_task]  →  output_queue  →  [uart_output_task]
          HIGH priority                           MED priority                               LOW priority
               ↕
        [watchdog_task] — monitors heartbeat, triggers recovery on timeout

Three concurrent tasks pass data through thread-safe queues, mirroring how a
FreeRTOS-based embedded system would be structured on hardware like the RP2040.

### Tasks

| Task | Priority | Role |
|---|---|---|
| `sensor_read_task` | HIGH | Simulated ADC at 100 Hz, kicks watchdog each sample |
| `signal_process_task` | MED | 8-tap moving average filter |
| `uart_output_task` | LOW | Prints filtered samples to console (UART output) |
| `watchdog_task` | — | Monitors sensor heartbeat, fires if no kick within 500ms |

---

## Signal

Dual-frequency sine wave simulating raw EEG morphology:

    v(t) = 2048 + 2000·sin(t·0.05) + 200·sin(t·0.23)

- 12-bit ADC range (0–4095)
- 100 Hz sample rate
- Two overlapping frequency components mimicking alpha/beta band activity

---

## Fault Injection & Watchdog Recovery

At sample 200, the sensor task deliberately stalls for 600ms to simulate a sensor hang.
The watchdog thread monitors heartbeat kicks every 100ms — if no kick arrives within
500ms, it flags a timeout and triggers a forced recovery.

    sample= 199  filtered=1510
    [FAULT] Simulating sensor hang at sample 200...
    [WATCHDOG] Timeout detected — no heartbeat for >500ms!
    [RECOVERY] Watchdog-triggered reset — resuming pipeline.
    sample= 200  filtered=1435

This mirrors the behavior of a hardware watchdog timer on a microcontroller —
a standard fault-tolerance mechanism in medical and safety-critical embedded systems.

---

## Relevance to EEG Systems

This pipeline reflects the core architecture of real neural acquisition hardware:

- **Sensor task** — analog front-end digitizing electrode voltage
- **Filter task** — DSP stage removing noise (moving average approximates a low-pass filter)
- **Output task** — data transmission over UART to a host PC or BLE module
- **Watchdog** — fault tolerance required in any system recording from human subjects

---

## Build & Run

Requires GCC (MinGW on Windows, native on Linux/Mac).

```bash
gcc main.c -o eeg_pipeline -lm
./eeg_pipeline.exe   # Windows
./eeg_pipeline       # Linux/Mac
```

Expected output: 300 filtered samples scrolling at 100 Hz, with a fault/recovery
event at sample 200.

---

## Implementation Notes

- **No OS required** — Windows threads (`CreateThread`) stand in for FreeRTOS tasks;
  the architecture is identical (task creation, queue send/receive, priority assignment)
- **Thread-safe queues** built with mutex + semaphore signaling, matching
  `xQueueSend` / `xQueueReceive` semantics
- **Watchdog** uses atomic timestamp updates across threads
- Designed to be portable to a real FreeRTOS target (RP2040/Pico) with minimal changes —
  replace `CreateThread` with `xTaskCreate`, Windows queues with `xQueueCreate`

---

## Author

Built as a portfolio project bridging embedded systems and neuroscience instrumentation.