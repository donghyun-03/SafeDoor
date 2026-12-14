#define _POSIX_C_SOURCE 200809L
#include "alert_workers.h"
#include "config.h"
#include "console.h"

#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <json-c/json.h>
#include <unistd.h>

#define JOB_QUEUE_SIZE 16

typedef struct {
    char kind[16];
    char text[1024];
    char photo[512];
    char speech[512];
} AlertJob;

/* Fixed-size ring buffer protected by its own mutex + condition variable. */
typedef struct {
    AlertJob jobs[JOB_QUEUE_SIZE];
    int head;
    int count;
    bool stop;
    pthread_mutex_t mutex;
    pthread_cond_t cond;
} JobQueue;

struct AlertWorkers {
    TelegramClient *telegram;
    JobQueue notify_queue; /* thread A */
    JobQueue speech_queue; /* thread B */
    pthread_t notify_thread;
    pthread_t speech_thread;
    int notify_started;
    int speech_started;
    int tts_missing_reported;
};

static int queue_init(JobQueue *q)
{
    memset(q, 0, sizeof(*q));
    if (pthread_mutex_init(&q->mutex, NULL) != 0)
        return -1;
    if (pthread_cond_init(&q->cond, NULL) != 0) {
        pthread_mutex_destroy(&q->mutex);
        return -1;
    }
    return 0;
}

static void queue_destroy(JobQueue *q)
{
    pthread_cond_destroy(&q->cond);
    pthread_mutex_destroy(&q->mutex);
}

/* Never blocks: when full, the oldest job is dropped. */
static void queue_push(JobQueue *q, const AlertJob *job, const char *name)
{
    pthread_mutex_lock(&q->mutex);
    if (q->count == JOB_QUEUE_SIZE) {
        q->head = (q->head + 1) % JOB_QUEUE_SIZE;
        q->count--;
        fprintf(stderr, "[P4 %s] Queue full; dropped oldest job\n", name);
    }
    q->jobs[(q->head + q->count) % JOB_QUEUE_SIZE] = *job;
    q->count++;
    pthread_cond_signal(&q->cond);
    pthread_mutex_unlock(&q->mutex);
}

/* Waits for a job. Returns false when stopping and the queue is empty. */
static bool queue_pop(JobQueue *q, AlertJob *job)
{
    pthread_mutex_lock(&q->mutex);
    while (q->count == 0 && !q->stop)
        pthread_cond_wait(&q->cond, &q->mutex);
    if (q->stop) { /* quit promptly on Ctrl+C; pending jobs are discarded */
        pthread_mutex_unlock(&q->mutex);
        return false;
    }
    *job = q->jobs[q->head];
    q->head = (q->head + 1) % JOB_QUEUE_SIZE;
    q->count--;
    pthread_mutex_unlock(&q->mutex); /* released before the slow work */
    return true;
}

static void queue_stop(JobQueue *q)
{
    pthread_mutex_lock(&q->mutex);
    q->stop = true;
    pthread_cond_broadcast(&q->cond);
    pthread_mutex_unlock(&q->mutex);
}

/* 측정용: 텔레그램 전송이 끝난 시각을 ~/safedoor/perf.log에 남김 (safedoor_camera.py의 notify 기록과 짝) */
static void perf_sent(const AlertJob *job, int ok, int is_video, double start)
{
    struct timespec ts;
    char path[512], title[160];
    const char *home = getenv("HOME");
    if (!home || clock_gettime(CLOCK_REALTIME, &ts) < 0)
        return;
    snprintf(path, sizeof(path), "%s/safedoor/perf.log", home);
    size_t n = strcspn(job->text, "\n");
    if (n >= sizeof(title))
        n = sizeof(title) - 1;
    memcpy(title, job->text, n);
    title[n] = '\0';
    json_object *o = json_object_new_object();
    json_object_object_add(o, "t", json_object_new_double((double)ts.tv_sec + ts.tv_nsec / 1e9));
    json_object_object_add(o, "ev", json_object_new_string("sent"));
    json_object_object_add(o, "title", json_object_new_string(title));
    json_object_object_add(o, "media", json_object_new_string(!job->photo[0] ? "text" : is_video ? "video" : "photo"));
    json_object_object_add(o, "ok", json_object_new_boolean(ok));
    json_object_object_add(o, "send_s", json_object_new_double((double)ts.tv_sec + ts.tv_nsec / 1e9 - start));
    FILE *f = fopen(path, "a");
    if (f) {
        fprintf(f, "%s\n", json_object_to_json_string_ext(o, JSON_C_TO_STRING_PLAIN | JSON_C_TO_STRING_NOSLASHESCAPE));
        fclose(f);
    }
    json_object_put(o);
}

/* ───────────── Thread A: 알림/증거 (휴대폰) ───────────── */
static void *notify_thread_main(void *argument)
{
    AlertWorkers *w = argument;
    AlertJob job;

    VLOG("[P4 NOTIFY] Thread A started (alert text + evidence photo -> phone)\n");
    fflush(stdout);
    while (queue_pop(&w->notify_queue, &job)) {
        int rc;
        struct timespec ts0;
        clock_gettime(CLOCK_REALTIME, &ts0);
        double start = (double)ts0.tv_sec + ts0.tv_nsec / 1e9;
        size_t len = strlen(job.photo);
        int is_video = len > 4 && strcmp(job.photo + len - 4, ".mp4") == 0;
        if (job.photo[0] && access(job.photo, R_OK) == 0)
            rc = is_video ? telegram_client_send_video(w->telegram, job.photo, job.text)
                          : telegram_client_send_photo(w->telegram, job.photo, job.text);
        else
            rc = telegram_client_send_text(w->telegram, job.text);
        perf_sent(&job, rc == 0, is_video, start);
        /* Bluetooth delivery to the phone can be added here. */
        if (rc == 0)
            printf("[텔레그램] 전송 완료%s\n", !job.photo[0] ? "" : is_video ? " (영상)" : " (사진 포함)");
        else
            printf("[텔레그램] 전송 실패 (인터넷 연결 확인)\n");
        fflush(stdout);
    }
    VLOG("[P4 NOTIFY] Thread A stopped\n");
    return NULL;
}

/* ───────────── Thread B: 음성 (스피커) ───────────── */
static int speak(AlertWorkers *w, const char *sentence)
{
    int status = 0;
    pid_t pid;

    fflush(stdout);
    pid = fork();
    if (pid < 0)
        return -1;
    if (pid == 0) {
        execlp(TTS_PROGRAM, TTS_PROGRAM, TTS_ARGS, sentence, (char *)NULL);
        _exit(127); /* not installed */
    }
    for (int waited_ms = 0;; waited_ms += 100) {
        pid_t r = waitpid(pid, &status, WNOHANG);
        if (r == pid)
            break;
        if (r < 0 && errno != EINTR)
            return -1;
        if (waited_ms >= TTS_TIMEOUT_SEC * 1000) {
            kill(pid, SIGKILL);
            waitpid(pid, &status, 0);
            return -1;
        }
        struct timespec ts = {.tv_sec = 0, .tv_nsec = 100000000L};
        nanosleep(&ts, NULL);
    }
    if (WIFEXITED(status) && WEXITSTATUS(status) == 127) {
        if (!w->tts_missing_reported) {
            fprintf(stderr, "[P4 SPEECH] '%s' not installed: sudo apt install -y espeak-ng\n",
                    TTS_PROGRAM);
            w->tts_missing_reported = 1;
        }
        return -1;
    }
    return (WIFEXITED(status) && WEXITSTATUS(status) == 0) ? 0 : -1;
}

static void *speech_thread_main(void *argument)
{
    AlertWorkers *w = argument;
    AlertJob job;

    VLOG("[P4 SPEECH] Thread B started (warning sentences -> speaker)\n");
    fflush(stdout);
    while (queue_pop(&w->speech_queue, &job)) {
        printf("[스피커] \"%s\"\n", job.speech);
        fflush(stdout);
        if (speak(w, job.speech) < 0)
            printf("[스피커] 재생 실패 (블루투스 연결 확인)\n");
    }
    VLOG("[P4 SPEECH] Thread B stopped\n");
    return NULL;
}

int alert_workers_start(AlertWorkers **out, TelegramClient *telegram)
{
    AlertWorkers *w = calloc(1, sizeof(*w));
    if (!w)
        return -1;
    w->telegram = telegram;
    if (queue_init(&w->notify_queue) < 0) {
        free(w);
        return -1;
    }
    if (queue_init(&w->speech_queue) < 0) {
        queue_destroy(&w->notify_queue);
        free(w);
        return -1;
    }
    w->notify_started = pthread_create(&w->notify_thread, NULL, notify_thread_main, w) == 0;
    w->speech_started = pthread_create(&w->speech_thread, NULL, speech_thread_main, w) == 0;
    if (!w->notify_started || !w->speech_started)
        fprintf(stderr, "[P4] Could not start alert worker thread(s)\n");
    *out = w;
    return 0;
}

static void copy_field(char *dst, size_t size, const char *src)
{
    snprintf(dst, size, "%s", src ? src : "");
}

void alert_workers_submit(AlertWorkers *w, const char *kind,
                          const char *text, const char *photo, const char *speech)
{
    AlertJob job;
    if (!w)
        return;
    copy_field(job.kind, sizeof(job.kind), kind);
    copy_field(job.text, sizeof(job.text), text);
    copy_field(job.photo, sizeof(job.photo), photo);
    copy_field(job.speech, sizeof(job.speech), speech);

    if (w->notify_started && job.text[0])
        queue_push(&w->notify_queue, &job, "NOTIFY");
    if (w->speech_started && job.speech[0])
        queue_push(&w->speech_queue, &job, "SPEECH");
}

void alert_workers_stop(AlertWorkers *w)
{
    if (!w)
        return;
    queue_stop(&w->notify_queue);
    queue_stop(&w->speech_queue);
    if (w->notify_started)
        pthread_join(w->notify_thread, NULL);
    if (w->speech_started)
        pthread_join(w->speech_thread, NULL);
    queue_destroy(&w->notify_queue);
    queue_destroy(&w->speech_queue);
    free(w);
}
