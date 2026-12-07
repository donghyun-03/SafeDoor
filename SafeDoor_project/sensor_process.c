#define _POSIX_C_SOURCE 200809L
#include "processes.h"
#include "sensor.h"
#include "button.h"
#include "ipc.h"
#include "config.h"

#include <stdio.h>
#include <signal.h>
#include <stdint.h>
#include <time.h>
#include <unistd.h>
#include <errno.h>

static volatile sig_atomic_t sensor_running = 1;

static void stop_sensor(int signo)
{
    (void)signo;
    sensor_running = 0;
}

static uint64_t now_monotonic_ns(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) < 0)
        return 0;
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static void sleep_until(uint64_t deadline_ns)
{
    struct timespec deadline;
    deadline.tv_sec = (time_t)(deadline_ns / 1000000000ULL);
    deadline.tv_nsec = (long)(deadline_ns % 1000000000ULL);
    int rc;
    do {
        rc = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME,
                             &deadline, NULL);
    } while (rc == EINTR && sensor_running);
}

static void send_sensor_event(const EventMessage *event, void *user_data)
{
    int queue_id = *(int *)user_data;
    if (ipc_send_event(queue_id, SENSOR_TO_DECISION_MTYPE, event) < 0)
        fprintf(stderr, "[SENSOR] Failed to send event to decision process\n");
}

void run_sensor_process(int queue_id)
{
    SensorSystem *sensors = NULL;
    ButtonInput *button = NULL;

    signal(SIGINT, stop_sensor);
    signal(SIGTERM, stop_sensor);

    printf("[P2 SENSOR] Starting sensor process (ADXL345 x2 + HC-SR04 + button)\n");
    fflush(stdout);

    if (sensor_system_init(&sensors) < 0) {
        fprintf(stderr, "[P2 SENSOR] Sensor initialization failed\n");
        _exit(2);
    }

    if (button_input_init(&button) < 0) {
        fprintf(stderr, "[P2 SENSOR] Button initialization failed\n");
        sensor_system_close(sensors);
        _exit(3);
    }

    uint64_t next_tick = now_monotonic_ns();
    while (sensor_running) {
        uint64_t now = now_monotonic_ns();
        if (now == 0)
            break;

        if (sensor_system_poll(sensors, send_sensor_event, &queue_id) < 0) {
            fprintf(stderr, "[P2 SENSOR] Sensor read error; stopping process\n");
            break;
        }

        int button_result = button_input_poll_press(button, now_monotonic_ns());
        if (button_result < 0) {
            fprintf(stderr, "[P2 SENSOR] Button read error\n");
            break;
        }
        if (button_result == 1) {
            EventMessage event;
            event_message_init(&event, EVENT_BUTTON_PRESS, SOURCE_BUTTON,
                               1.0, 0.0, 0.0, "Button pressed (debounced)");
            ipc_send_event(queue_id, SENSOR_TO_DECISION_MTYPE, &event);
            printf("[BUTTON] Press detected\n");
        }

        next_tick += SENSOR_LOOP_PERIOD_NS;
        now = now_monotonic_ns();
        if (next_tick <= now)
            next_tick = now + SENSOR_LOOP_PERIOD_NS;
        sleep_until(next_tick);
    }

    printf("[P2 SENSOR] Releasing sensor resources\n");
    button_input_close(button);
    sensor_system_close(sensors);
    fflush(stdout);
}
