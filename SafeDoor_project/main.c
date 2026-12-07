#define _POSIX_C_SOURCE 200809L
#include "processes.h"
#include "config.h"

#include <stdio.h>
#include <errno.h>
#include <stddef.h>
#include <stdlib.h>
#include <signal.h>
#include <unistd.h>
#include <sys/msg.h>
#include <sys/wait.h>

static pid_t start_child(void (*entry)(int), int queue_id, const char *name)
{
    fflush(stdout); /* avoid children re-printing buffered output */
    pid_t pid = fork();
    if (pid < 0) {
        perror("fork");
        return -1;
    }
    if (pid == 0) {
        (void)name;
        entry(queue_id);
        _exit(0);
    }
    printf("[MAIN] Started %s process (PID %ld)\n", name, (long)pid);
    return pid;
}

static void stop_and_reap(pid_t *children, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        if (children[i] > 0)
            kill(children[i], SIGTERM);
    }
    for (size_t i = 0; i < count; i++) {
        if (children[i] > 0) {
            while (waitpid(children[i], NULL, 0) < 0) {
                if (errno == EINTR)
                    continue;
                break;
            }
            children[i] = -1;
        }
    }
}

int main(void)
{
    int queue_id;
    pid_t children[3] = {-1, -1, -1};

    printf("\n============================================\n");
    printf(" SafeDoor - Raspberry Pi 5 multi-process v1\n");
    printf("============================================\n");
    printf("P1 Vision: safedoor_camera.py (YOLO + face), camera on when someone is near\n");
    printf("P2 Sensor: ADXL345 x2 + HC-SR04 + button\n");
    printf("P3 Decision: this main process\n");
    printf("P4 Logger + Telegram: sensor_log.txt / Telegram Bot API\n\n");
    fflush(stdout);

    queue_id = msgget(IPC_PRIVATE, IPC_CREAT | SYSV_QUEUE_PERMISSIONS);
    if (queue_id < 0) {
        perror("Create System V message queue");
        return 1;
    }

    /* Start P4 first so logs can be consumed as soon as events arrive. */
    children[0] = start_child(run_logger_process, queue_id, "P4 logger");
    if (children[0] < 0)
        goto startup_fail;

    /* P1 runs the Python camera program and relays P3 events to it. */
    children[1] = start_child(run_vision_process, queue_id, "P1 vision");
    if (children[1] < 0)
        goto startup_fail;

    /* P2 owns the physical sensors and button in one process. */
    children[2] = start_child(run_sensor_process, queue_id, "P2 sensor");
    if (children[2] < 0)
        goto startup_fail;

    printf("\n[MAIN] P3 decision process is running in main.c. Press Ctrl+C to stop.\n\n");
    fflush(stdout);

    /* P3 decision loop runs in the parent: total project processes = P1..P4. */
    run_decision_process(queue_id);

    printf("\n[MAIN] Stopping child processes...\n");
    stop_and_reap(children, 3);

    if (msgctl(queue_id, IPC_RMID, NULL) < 0)
        perror("Remove message queue");

    printf("[MAIN] SafeDoor stopped. Log file: %s\n", LOG_FILE_PATH);
    return 0;

startup_fail:
    stop_and_reap(children, 3);
    (void)msgctl(queue_id, IPC_RMID, NULL);
    fprintf(stderr, "[MAIN] Startup failed; resources cleaned up.\n");
    return 1;
}
