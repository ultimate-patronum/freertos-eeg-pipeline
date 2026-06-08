#include <stdio.h>
#include <stdint.h>
#include <math.h>
#include <windows.h>

/* Configuration */
#define SAMPLE_QUEUE_DEPTH  32
#define OUTPUT_QUEUE_DEPTH  16
#define FILTER_WINDOW        8
#define SAMPLE_RATE_MS      10   /* 100 Hz */
#define FAULT_AT_SAMPLE    200
#define TOTAL_SAMPLES      300

/* Simple thread-safe queue*/
typedef struct {
    uint16_t  buf[64];
    int       head, tail, count, cap;
    HANDLE    mutex;
    HANDLE    semaphore;
} Queue;

/* Watchdog  */
static volatile LONG watchdog_kick_time = 0;  /* timestamp of last kick */
static volatile int  watchdog_fired     = 0;  /* flag set by watchdog   */
#define WATCHDOG_TIMEOUT_MS 500
static volatile int pipeline_done = 0;

void queue_init(Queue *q, int cap) {
    q->head = q->tail = q->count = 0;
    q->cap  = cap;
    q->mutex     = CreateMutex(NULL, FALSE, NULL);
    q->semaphore = CreateSemaphore(NULL, 0, cap, NULL);
}

void queue_send(Queue *q, uint16_t val) {
    WaitForSingleObject(q->mutex, INFINITE);
    q->buf[q->tail] = val;
    q->tail = (q->tail + 1) % q->cap;
    q->count++;
    ReleaseMutex(q->mutex);
    ReleaseSemaphore(q->semaphore, 1, NULL);
}

uint16_t queue_receive(Queue *q) {
    WaitForSingleObject(q->semaphore, INFINITE);
    WaitForSingleObject(q->mutex, INFINITE);
    uint16_t val = q->buf[q->head];
    q->head = (q->head + 1) % q->cap;
    q->count--;
    ReleaseMutex(q->mutex);
    return val;
}

static void watchdog_kick(void) {
    InterlockedExchange(&watchdog_kick_time, (LONG)GetTickCount());
}

/* Shared queues  */
static Queue sensor_queue;
static Queue output_queue;

/* Simulated ADC: dual sine, mimics raw EEG */
static uint16_t simulated_adc_read(uint32_t t) {
    float v = 2048.0f
              + 2000.0f * sinf(t * 0.05f)
              +  200.0f * sinf(t * 0.23f);
    if (v < 0)    v = 0;
    if (v > 4095) v = 4095;
    return (uint16_t)v;
}

DWORD WINAPI watchdog_task(LPVOID arg) {
    /* give the pipeline a moment to boot */
    Sleep(200);
    printf("[WATCHDOG] Started — timeout threshold: %dms\n", WATCHDOG_TIMEOUT_MS);
    fflush(stdout);

    while (!pipeline_done) {
        Sleep(100);  /* check every 100ms */
        LONG now  = (LONG)GetTickCount();
        LONG last = watchdog_kick_time;
        if ((now - last) > WATCHDOG_TIMEOUT_MS && !watchdog_fired) {
            watchdog_fired = 1;
            printf("[WATCHDOG] Timeout detected — no heartbeat for >%dms!\n",
                   WATCHDOG_TIMEOUT_MS);
            fflush(stdout);
        }
    }
    return 0;
}

/* Task 1: sensor_read_task (HIGH priority) */
DWORD WINAPI sensor_read_task(LPVOID arg) {
    uint32_t t = 0;
    watchdog_kick();  /* initial kick on boot */

    while (t < TOTAL_SAMPLES) {
        if (t == FAULT_AT_SAMPLE) {
            printf("[FAULT] Simulating sensor hang at sample %u...\n", t);
            fflush(stdout);
            Sleep(600);  /* stall - watchdog fires here */
            if (watchdog_fired) {
                printf("[RECOVERY] Watchdog-triggered reset — resuming pipeline.\n");
                fflush(stdout);
                watchdog_fired = 0;
            }
        }

        uint16_t raw = simulated_adc_read(t);
        queue_send(&sensor_queue, raw);
        watchdog_kick();  /* heartbeat - keeps watchdog happy */
        t++;
        Sleep(SAMPLE_RATE_MS);
    }
    pipeline_done = 1;
    return 0;
}

/* Task 2: signal_process_task (MED priority) */
DWORD WINAPI signal_process_task(LPVOID arg) {
    uint16_t buf[FILTER_WINDOW] = {0};
    uint8_t  idx = 0;
    uint32_t sum = 0;
    for (int i = 0; i < TOTAL_SAMPLES; i++) {
        uint16_t sample = queue_receive(&sensor_queue);
        sum     -= buf[idx];
        buf[idx] = sample;
        sum     += sample;
        idx      = (idx + 1) % FILTER_WINDOW;
        uint16_t filtered = (uint16_t)(sum / FILTER_WINDOW);
        queue_send(&output_queue, filtered);
    }
    return 0;
}

/* Task 3: uart_output_task (LOW priority) */
DWORD WINAPI uart_output_task(LPVOID arg) {
    for (int i = 0; i < TOTAL_SAMPLES; i++) {
        uint16_t value = queue_receive(&output_queue);
        printf("sample=%4d  filtered=%4u\n", i, value);
        fflush(stdout);
    }
    return 0;
}



int main(void) {
    printf("[BOOT] EEG pipeline starting — Windows thread simulation\n");
    printf("       Architecture: sensor -> 8-tap moving average -> UART output\n");
    printf("       Fault injection at sample %d\n\n", FAULT_AT_SAMPLE);
    fflush(stdout);

    queue_init(&sensor_queue, SAMPLE_QUEUE_DEPTH);
    queue_init(&output_queue, OUTPUT_QUEUE_DEPTH);

    HANDLE tasks[3];
    tasks[0] = CreateThread(NULL, 0, sensor_read_task,    NULL, 0, NULL);
    tasks[1] = CreateThread(NULL, 0, signal_process_task, NULL, 0, NULL);
    tasks[2] = CreateThread(NULL, 0, uart_output_task,    NULL, 0, NULL);
    tasks[3] = CreateThread(NULL, 0, watchdog_task,       NULL, 0, NULL);

    WaitForMultipleObjects(4, tasks, TRUE, INFINITE);

    printf("\n[DONE] Pipeline complete.\n");
    return 0;
}