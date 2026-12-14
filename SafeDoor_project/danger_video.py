"""
SafeDoor - 위험물 영상 전송 (safedoor_camera.py에서 사용)

위험물(커터칼·식칼·가위)이 확정되면 YOLO 박스가 그려진 화면을
CLIP_S초짜리 MP4로 잘라 텔레그램으로 계속 보냅니다.
(텔레그램 봇은 실시간 스트림을 받을 수 없어서 짧은 영상을 이어서 보냄)

  - 미확인 인물 방문에서 위험물이 확정되면 녹화 시작
    (등록자가 확인된 방문은 보내지 않음. 녹화 중 등록자로 확인되면 그 영상은 버리고 멈춤)
  - CLIP_S초마다 영상 1개 전송, 위험물이 STOP_AFTER_S초 동안 안 보이면 멈춤
  - 한 방문에 최대 MAX_CLIPS개 (데이터·CPU 보호). 방문이 끝나면 멈춤
  - 인코딩(ffmpeg H.264)은 작업 스레드 1개가 차례대로 해서 카메라 판단 루프가 멈추지 않고, 영상 순서도 지켜짐
  - 영상은 ~/safedoor/video/<날짜>/ 에 보관 (증거)
"""
import os
import queue
import subprocess
import threading
import time

CLIP_S = 5.0          # 영상 1개 길이 (초)
STOP_AFTER_S = 5.0    # 위험물이 이 시간 동안 안 보이면 녹화 멈춤
MAX_CLIPS = 12        # 방문당 최대 영상 수 (5초 x 12 = 1분)
MIN_FRAMES = 5        # 이보다 프레임이 적으면 보내지 않음
VIDEO_DIR = os.path.expanduser("~/safedoor/video")


class DangerVideo:
    def __init__(self, notify, danger_names):
        self.notify = notify                  # notify(text, path, kind)
        self.names = danger_names             # {"cutter": "커터칼", ...}
        self.jobs = queue.Queue()             # 메인 루프(넣기) -> 인코딩 스레드(꺼내기)
        threading.Thread(target=self._worker, daemon=True).start()
        self.reset()

    def reset(self):
        self.recording = False
        self.frames = []
        self.clip_start = 0.0
        self.last_danger = 0.0
        self.clips = 0
        self.kinds = set()
        self.first_start = None        # 이번 방문 첫 영상 시작 시각 (요약용)

    # 매 프레임 호출 -------------------------------------------------
    def update(self, now, img, active, confirmed, visible, allowed=True):
        """active: 방문 판단 중 / confirmed: 이번 방문에서 확정된 위험물 키 집합
        visible: 이 프레임에서 보인 위험물 키 집합
        allowed: 영상을 보내도 되는 방문인지 (미확인 인물만, 등록자 방문이면 False)"""
        if active and not allowed:
            if self.recording:
                print("[영상] 등록자 방문으로 확인 -> 녹화 중인 영상 버리고 멈춤")
                self.recording = False
                self.frames = []
            if visible:
                self.last_danger = now
            return
        if not active:
            if self.recording:
                self._flush(now, reason="방문 종료")
            self.reset()
            return
        if visible:
            self.last_danger = now
            self.kinds |= set(visible)
        if not self.recording:
            if confirmed and self.clips < MAX_CLIPS and now - self.last_danger < STOP_AFTER_S:
                self.recording = True
                self.kinds |= set(confirmed)
                self.frames, self.clip_start = [], now
                if self.first_start is None:
                    self.first_start = now
                print("[영상] 위험물 확정 -> 텔레그램으로 영상 전송 시작")
            else:
                return
        self.frames.append(img.copy())
        if now - self.clip_start >= CLIP_S:
            self._flush(now)
            if now - self.last_danger >= STOP_AFTER_S:
                self.recording = False
                print("[영상] 위험물이 안 보임 -> 영상 전송 멈춤")
            elif self.clips >= MAX_CLIPS:
                self.recording = False
                print(f"[영상] 방문당 최대 {MAX_CLIPS}개 전송 -> 멈춤")
            else:
                self.frames, self.clip_start = [], now

    def summary(self):
        """이번 방문 영상 요약 (방문 알림의 누적 정리용). 영상이 없으면 None.
        떠날 때 녹화 중인 마지막 영상도 곧 보내지므로 개수에 포함."""
        n = self.clips + (1 if self.recording and len(self.frames) >= MIN_FRAMES else 0)
        if not n:
            return None
        return {"count": n, "recording": self.recording, "start": self.first_start,
                "kinds": ", ".join(self.names.get(k, k) for k in sorted(self.kinds)),
                "folder": time.strftime("%Y%m%d", time.localtime(self.first_start or time.time()))}

    def close(self):
        if self.recording:
            self._flush(time.time(), reason="종료")
        self.reset()

    # 영상 만들기 + 전송 (스레드) ---------------------------------------
    def _flush(self, now, reason=""):
        frames, start = self.frames, self.clip_start
        self.frames = []
        if len(frames) < MIN_FRAMES:
            return
        self.clips += 1
        fps = max(1.0, len(frames) / max(now - start, 0.1))
        kinds = ", ".join(self.names.get(k, k) for k in sorted(self.kinds))
        caption = (f"🎥 위험물 영상 {self.clips} · {kinds}\n"
                   f"⏱ {time.strftime('%H:%M:%S', time.localtime(start))} ~ "
                   f"{time.strftime('%H:%M:%S', time.localtime(now))}"
                   + (f" ({reason})" if reason else ""))
        folder = os.path.join(VIDEO_DIR, time.strftime("%Y%m%d", time.localtime(start)))
        path = os.path.join(folder, time.strftime("%H%M%S", time.localtime(start)) + f"_{self.clips:02d}.mp4")
        self.jobs.put((frames, fps, path, caption))

    def _worker(self):
        while True:
            self._encode_and_send(*self.jobs.get())

    def _encode_and_send(self, frames, fps, path, caption):
        os.makedirs(os.path.dirname(path), exist_ok=True)
        h, w = frames[0].shape[:2]
        cmd = ["ffmpeg", "-loglevel", "error", "-y",
               "-f", "rawvideo", "-pix_fmt", "bgr24", "-s", f"{w}x{h}", "-r", f"{fps:.2f}", "-i", "-",
               "-c:v", "libx264", "-preset", "ultrafast", "-crf", "28",
               "-pix_fmt", "yuv420p", "-movflags", "+faststart", path]
        try:
            p = subprocess.Popen(cmd, stdin=subprocess.PIPE, stderr=subprocess.PIPE)
            for f in frames:
                if f.shape[:2] == (h, w):
                    p.stdin.write(f.tobytes())
            p.stdin.close()
            err = p.stderr.read().decode(errors="replace").strip()
            if p.wait(timeout=60) != 0:
                print("[영상] 인코딩 실패:", err[-200:])
                return
        except (OSError, subprocess.SubprocessError) as e:
            print("[영상] ffmpeg 실행 실패:", e)
            return
        self.notify(caption, path, kind="video")
