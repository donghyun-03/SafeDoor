"""
SafeDoor 성능 측정 결과 정리 (~/safedoor/perf.log + sensor_log.txt)

  ../venv_py/bin/python perf_report.py --since 16:30 --expect jua

  1. 등록자 판별 정확도  : 방문마다 첫 판정(🏠 이름 / 👤 미확인)이 --expect 이름과 일치한 횟수
  2. 등록자 도착 알림    : 초음파 접근 확정(sensor_log, ms) -> 🏠 알림 생성 (카메라 켜는 시간 포함)
  3. 알림 도착          : 알림 생성 -> 텔레그램 서버 전송 완료 (텍스트 / 사진 / 영상)
  4. YOLO 추론 속도     : 판단 중 5초마다 기록한 실제 FPS
"""
import argparse
import datetime as dt
import json
import os
import re
import statistics as st

PERF = os.path.expanduser("~/safedoor/perf.log")
SENSOR_LOG = os.path.join(os.path.dirname(os.path.abspath(__file__)), "sensor_log.txt")
PRESENCE_RE = re.compile(r"^\[(\d{4}-\d\d-\d\d \d\d:\d\d:\d\d\.\d{3})\] HC-SR04 - 접근 체류 조건 충족")


def since_epoch(text):
    if not text:
        return 0.0
    today = dt.date.today()
    h, m = map(int, text.split(":"))
    return dt.datetime.combine(today, dt.time(h, m)).timestamp()


def stats(values, unit="초", digits=2):
    if not values:
        return "기록 없음"
    v = sorted(values)
    return (f"평균 {st.mean(v):.{digits}f}{unit} · 중앙값 {st.median(v):.{digits}f}{unit} · "
            f"최소 {v[0]:.{digits}f} · 최대 {v[-1]:.{digits}f} (n={len(v)})")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--since", help="이 시각(HH:MM, 오늘) 이후 기록만")
    ap.add_argument("--expect", help="시도한 등록자 이름 (정확도 계산용, 예: jua)")
    a = ap.parse_args()
    t0 = since_epoch(a.since)

    events = []
    if os.path.exists(PERF):
        with open(PERF, encoding="utf-8", errors="replace") as f:
            for line in f:
                try:
                    e = json.loads(line)
                except ValueError:
                    continue
                if e.get("t", 0) >= t0:
                    events.append(e)
    presences = []
    with open(SENSOR_LOG, encoding="utf-8", errors="replace") as f:
        for line in f:
            m = PRESENCE_RE.match(line)
            if m:
                t = dt.datetime.strptime(m.group(1), "%Y-%m-%d %H:%M:%S.%f").timestamp()
                if t >= t0:
                    presences.append(t)

    # 방문 = first_frame ~ 다음 first_frame
    visits = []
    for e in events:
        if e["ev"] == "first_frame":
            visits.append({"start": e["t"], "notes": []})
        elif e["ev"] == "notify" and visits:
            visits[-1]["notes"].append(e)

    print(f"측정 구간: {dt.datetime.fromtimestamp(t0).strftime('%H:%M') if t0 else '전체'} 이후 · "
          f"방문 {len(visits)}회 · 접근 확정 {len(presences)}회\n")

    # 1. 정확도 ---------------------------------------------------------
    print("1. 등록자 판별 정확도")
    tried = first_ok = final_ok = 0
    for v in visits:
        ident = [n["title"] for n in v["notes"] if n["title"].startswith(("🏠", "👤"))]
        if not ident:
            continue                       # 사람이 안 보인 방문은 제외
        tried += 1
        if a.expect:
            first_ok += ident[0].startswith("🏠") and a.expect in ident[0]
            final_ok += any(t.startswith("🏠") and a.expect in t for t in ident)
    if not a.expect:
        print("   --expect 이름 을 주면 계산합니다")
    elif tried:
        print(f"   첫 판정 일치: {first_ok}/{tried}회 ({first_ok / tried * 100:.0f}%)")
        print(f"   방문 중 결국 인식: {final_ok}/{tried}회 ({final_ok / tried * 100:.0f}%)")
    else:
        print("   판정된 방문 없음")

    # 2. 접근 확정 -> 도착 알림 ---------------------------------------
    print("\n2. 등록자 도착 알림 (접근 확정 -> 🏠 알림, 카메라 켜는 시간 포함)")
    greet, cam_on = [], []
    for v in visits:
        before = [p for p in presences if p <= v["start"] + 0.5]
        if not before:
            continue
        p = before[-1]
        cam_on.append(v["start"] - p)
        g = [n["t"] for n in v["notes"] if n["title"].startswith("🏠")]
        if g:
            greet.append(g[0] - p)
    print(f"   도착 알림까지: {stats(greet)}")
    print(f"   (그중 카메라 첫 화면까지: {stats(cam_on)})")

    # 3. 알림 생성 -> 텔레그램 전송 완료 --------------------------------
    print("\n3. 알림 도착 (알림 생성 -> 텔레그램 서버 전송 완료)")
    pending = [e for e in events if e["ev"] == "notify"]
    lat = {"text": [], "photo": [], "video": []}
    fails = 0
    for s in (e for e in events if e["ev"] == "sent"):
        for i, n in enumerate(pending):
            if n["title"][:20] == s["title"][:20] and n["t"] <= s["t"]:
                if s.get("ok"):
                    lat[s.get("media", "text")].append(s["t"] - n["t"])
                else:
                    fails += 1
                del pending[i]
                break
    for k, label in (("text", "텍스트"), ("photo", "사진"), ("video", "영상")):
        print(f"   {label}: {stats(lat[k])}")
    if fails:
        print(f"   전송 실패 {fails}회")
    print("   ※ 텔레그램 서버 -> 휴대폰 푸시는 포함 안 됨 (보통 1초 미만)")

    # 4. FPS ------------------------------------------------------------
    print("\n4. YOLO 추론 속도 (판단 중 실제 FPS, 5초 단위)")
    # 카메라가 막 켜진 첫 구간(프레임 1~2개)은 카메라 여는 시간이 섞여서 제외
    print(f"   {stats([e['fps'] for e in events if e['ev'] == 'fps' and e.get('frames', 0) > 2], unit=' FPS', digits=1)}")


if __name__ == "__main__":
    main()
