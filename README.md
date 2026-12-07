# SafeDoor — 1인 가구 현관 방범 시스템

> 문 앞에 온 사람을 라즈베리파이 5의 온디바이스 AI(YOLO + 얼굴 인식)로 확인하고, 모르는 사람이 수상한 행동을 하면 사진과 상황 설명을 텔레그램으로 보내 증거로 남기고 스피커로 경고하는 현관 방범 시스템

<!-- 🚧 = 아직 채우지 못한 부분 (측정값, 영상 링크, 역할 분담) -->

---

## 목차

1. [프로젝트 개요](#1-프로젝트-개요)
2. [시스템 구성](#2-시스템-구성)
3. [온디바이스 AI 구현 [필수]](#3-온디바이스-ai-구현-필수)
4. [멀티태스킹·동기화 구현 [필수]](#4-멀티태스킹동기화-구현-필수)
5. [빌드 및 실행 방법](#5-빌드-및-실행-방법)
6. [데모 소개](#6-데모-소개)
7. [문제점·해결 방안·한계](#7-문제점해결-방안한계)
8. [팀원 및 역할](#8-팀원-및-역할)

---

## 1. 프로젝트 개요

### 프로젝트 이름

**SafeDoor**

### 한 줄 요약

누가 왔는지 알고, 수상하면 바로 알려 주는 현관

### 개발 배경

- 1인 가구는 804.5만 가구로 전체의 36.1%입니다. (2024 보건복지부 사회보장 통계)
- 스토킹 신고는 2024년 31,947건에서 2025년 44,687건으로 약 40% 늘었고, 주거침입은 2018년 13,512건에서 2020년 18,210건으로 약 35% 늘었습니다. (경찰청)
- 1인 가구의 42.8%가 범죄가 불안하다고 답했고, 가장 두려운 범죄 1위는 주거침입입니다.
- 그런데 침입이 의심돼 신고해도 증거가 부족해 "단순 배회"로 끝나는 경우가 많습니다.

SafeDoor는 **문 앞 상황을 자동으로 판단하고, 방범 상황일 때만 사진과 설명을 증거로 남기는 것**을 목표로 합니다.

### 주요 기능

**1. 방문자 확인**
- 초음파 센서로 문 앞 1m 안에 5초 이상 머무는 사람을 감지하면 카메라를 켭니다. 평소에는 카메라를 꺼 둡니다.
- YOLO로 사람을 찾고, 사람 영역 안에서 얼굴을 찾아 등록된 사람(가족·지인)인지 비교합니다.
- 등록된 사람이면 "OOO님이 도착했습니다" 알림을 보내고 스피커로 인사합니다.

**2. 위험 상황 판단**
- 모르는 사람이 아래 행동을 하면 방범 상황으로 판단합니다.
  - 위험물(식칼, 커터칼, 가위, 야구방망이)을 들고 있음
  - 문고리를 돌림 (가속도 센서)
  - 비밀번호 키패드를 누름 (버튼)
  - 문을 10초 안에 3번 이상 두드림 (가속도 센서)
  - 30초 넘게 문 앞에서 서성임
- 여러 명이 함께 오면 인원수와 등록자·미확인 인원을 나눠 판단합니다.

**3. 증거 수집과 휴대폰 알림 (텔레그램)**
- 모르는 사람이 있으면 3초마다 사진을 임시 저장하고, 방범 상황이 되면 증거 폴더로 옮겨 보관합니다.
- 첫 경고는 사진과 상황 설명을 함께 보내고, 이후에는 5초마다 새로 생긴 일만 추가로 보냅니다. 방문자가 떠나면 체류 시간, 행동 횟수, 사진 수를 요약해 보냅니다.
- 아무 일 없이 떠나면 임시 사진을 바로 지웁니다.

**4. 스피커 음성 경고**
- 방범 상황이 되면 문 앞 스피커가 "경고합니다. 지금 녹화 중이며, 집주인에게 알림을 보냈습니다."라고 말합니다.
- 휴대폰에서 `/say 문장`을 보내면 스피커가 그 문장을 남성 목소리로 읽습니다.

**5. 휴대폰 원격 기능**
- `/live`: 같은 와이파이에서 휴대폰 브라우저로 카메라 실시간 화면 보기 (5분 뒤 자동 종료)
- 얼굴 등록: 사진을 이름과 함께 보내고 `/register 이름`을 보내면 프로그램을 다시 시작하지 않고 등록자가 추가됩니다. `/faces`로 등록 현황을 봅니다.

**6. 기록**
- 모든 센서 이벤트와 알림을 `sensor_log.txt`에 시간과 함께 남깁니다. 인터넷이 끊겨도 기록은 계속됩니다.

---

## 2. 시스템 구성

### 2-1. 전체 시스템 구조도

![전체 시스템 구조도](docs/images/system_architecture.png)

<!-- 🚧 회로 사진이나 모형 문 사진이 있으면 docs/images/ 에 넣고 여기에 첨부
![시제품 사진](docs/images/prototype.jpg) -->

### 2-2. 하드웨어 구성

| 구분 | 부품 | 연결 방식 | 연결 핀 / 설정 | 용도 |
|---|---|---|---|---|
| 보드 | Raspberry Pi 5 Model B | - | - | 전체 처리 |
| 센서 | 초음파 센서 HC-SR04 | **GPIO** (libgpiod 에지 이벤트) | TRIG = GPIO23 (16번 핀), ECHO = GPIO24 (18번 핀, 전압 분배), VCC = 5V (2번 핀), GND = 14번 핀 | 접근 거리·체류 시간 |
| 센서 | 가속도 센서 ADXL345 ① | **I2C** (`/dev/i2c-1`) | 주소 0x53 (SDO = GND) | 문고리 회전 (기울기 변화) |
| 센서 | 가속도 센서 ADXL345 ② | **I2C** (`/dev/i2c-1`) | 주소 0x1D (SDO = 3.3V) | 문 두드림·강한 충격 |
| 입력 | 택트 스위치 | **GPIO** | GPIO17 (11번 핀), 외부 10kΩ 풀업 + 내부 풀업, 누르면 LOW | 비밀번호 키패드 누름 대용 |
| 센서 | 카메라 | CSI (Picamera2) 또는 USB | 640×480 | 사람·위험물·얼굴 인식 |
| 액추에이터 | 블루투스 스피커 | Bluetooth (기본 오디오 출력) | - | 경고·인사 음성 |
| 통신 | 휴대폰 | Wi-Fi → Telegram Bot API (HTTPS) | - | 알림·사진 수신, 원격 명령 |

**ADXL345 2개를 한 I2C 버스에 연결**

| Pi 5 물리 핀 | 연결 |
|---|---|
| 1번 (3.3V) | 두 센서 VCC, 두 센서 CS (I2C 모드), 0x1D 센서 SDO |
| 6번 (GND) | 공통 GND, 0x53 센서 SDO |
| 3번 (GPIO2 / SDA1) | 두 센서 SDA |
| 5번 (GPIO3 / SCL1) | 두 센서 SCL |

SDO 핀을 GND와 3.3V로 다르게 연결해 두 센서의 주소를 0x53, 0x1D로 나눴습니다.

**초음파 ECHO 전압 분배**

HC-SR04의 ECHO는 5V 신호이고 Pi 5의 GPIO는 3.3V이므로 저항으로 전압을 낮춰 연결했습니다.

```
ECHO --[1kΩ]--+-- GPIO24
              |
           [1.5kΩ]
              |
             GND          5V × 1.5k / (1k + 1.5k) = 3.0V
```

### 2-3. 소프트웨어 구성

C 프로그램 하나(`./safedoor`)가 실행되면 `fork()`로 4개의 프로세스를 만들고, P1이 Python 카메라 프로그램을 자식 프로세스로 실행합니다.

| 프로세스 | 파일 | 언어 | 역할 |
|---|---|---|---|
| P3 판단 (부모) | `main.c`, `decision_process.c` | C | 나머지 프로세스 시작·종료, 센서 이벤트 걸러서 P1·P4로 전달 |
| P2 센서 | `sensor_process.c`, `sensor.c`, `button.c` | C | 100Hz로 ADXL345 2개, HC-SR04, 버튼 읽기 → 이벤트 생성 |
| P1 비전 중계 | `vision_process.c` | C | Python 카메라 프로그램 실행·감시(죽으면 5초 뒤 재시작), P3 이벤트를 UDP로 전달 |
| └ 카메라 | `safedoor_camera.py`, `SafedoorVision.py`, `SafeDoor_OpenCV/recognize_face.py`, `live_stream.py` | Python | YOLO + 얼굴 인식, 방문 상태 머신, 사진 저장, 알림 문장 생성 |
| P4 기록·알림 | `logger_process.c`, `logger.c`, `telegram.c`, `alert_workers.c`, `face_register.c`, `phone_commands.c` | C | 로그 기록, 텔레그램 송수신, 스피커 음성, 얼굴 등록 |

프로세스 간 통신과 스레드 구성은 [4장](#4-멀티태스킹동기화-구현-필수)에 정리했습니다.

### 2-4. 개발 환경

| 항목 | 내용 |
|---|---|
| 보드 | Raspberry Pi 5 Model B Rev 1.0 |
| OS | Debian GNU/Linux 13 (Trixie) 기반 Raspberry Pi OS |
| 언어 | C11 (센서·판단·통신), Python 3.13.5 (AI·카메라) |
| 컴파일러 / 빌드 | GCC 14, GNU Make (`-std=c11 -Wall -Wextra -Wpedantic -O2 -pthread`) |
| C 라이브러리 | libgpiod 2.x (GPIO), Linux i2c-dev (I2C), libcurl (텔레그램 HTTPS), json-c (JSON), pthread, System V IPC |
| Python 라이브러리 | ultralytics 8.4.x (YOLO), ncnn (추론 엔진), opencv-python ≥ 4.8 (YuNet·SFace), numpy, picamera2, edge-tts |
| 음성 | edge-tts `ko-KR-InJoonNeural` + ffplay, 실패 시 espeak-ng |
| Python 가상환경 | `venv_py` (`--system-site-packages`로 만들어 시스템의 picamera2를 함께 사용) |
| AI 모델 | YOLO26n (COCO), YOLO11n 파인튜닝 모델, YuNet 2023mar, SFace 2021dec |
| 형상 관리 | Git / GitHub |

---

## 3. 온디바이스 AI 구현 [필수]

모든 추론은 인터넷 없이 라즈베리파이 5 CPU에서 실행합니다.

### 3-1. 적용 기능과 사용 모델

| 기능 | 모델 | 입력 크기 | 신뢰도 기준 | 담당 클래스 |
|---|---|---|---|---|
| 사람 탐지 + 일반 위험물 | **YOLO26n** (COCO 사전학습, NCNN 변환) `yolo26n_ncnn_model/` | 320 | 사람 0.40, 위험물 0.10 | person, knife(식칼), scissors(가위), baseball bat(야구방망이) |
| 커터칼·가위 탐지 | **YOLO11n 파인튜닝 모델** (NCNN 변환) `SafeDoor_project/pi_deploy/best_ncnn_model/` | 320 | 0.75 | cutter(커터칼), scissors(가위) |
| 얼굴 찾기 | **YuNet** (`face_detection_yunet_2023mar.onnx`, OpenCV `FaceDetectorYN`) | 최대 640 | 0.8 | 얼굴 위치 + 특징점 5개 |
| 얼굴 비교 | **SFace** (`face_recognition_sface_2021dec.onnx`, OpenCV `FaceRecognizerSF`) | 정렬된 얼굴 | 코사인 유사도 0.5 | 128차원 특징값 비교 |

### 3-2. 모델을 고른 이유

**YOLO (객체 탐지)**
- 한 번의 추론으로 사람과 위험물을 함께 찾을 수 있어 모델 하나로 두 가지 판단을 합니다.
- GPU가 없는 Pi 5 CPU에서 돌려야 해서 가장 작은 **n(nano)** 모델을 골랐습니다.
- ARM CPU에서 빠르게 돌도록 PyTorch 모델을 **NCNN 형식으로 변환**했고, 입력 크기도 320으로 줄였습니다.
- COCO에는 커터칼 클래스가 없어서, 커터칼·가위 데이터셋으로 YOLO11n을 학습한 **파인튜닝 모델을 하나 더** 씁니다. (클래스: cutter, scissors, person / 입력 320) 파인튜닝 모델은 사람 인식이 약해서 사람은 기본 모델 결과만 쓰고, 가위는 두 모델 결과를 모두 씁니다.

**YuNet + SFace (얼굴 인식)**
- YuNet이 얼굴을 찾고 SFace가 등록된 얼굴과 비교하는 구조라, **사진 5장만 등록하면 되고 다시 학습할 필요가 없습니다.**
- OpenCV에 내장된 기능이라 PyTorch 없이 가볍게 돌아갑니다.
- 얼굴 사진 대신 **128차원 특징값(`face_db/<이름>.npy`)만 저장**해 개인정보 부담을 줄였습니다.

### 3-3. 추론 결과를 안정적으로 쓰기 위한 처리

| 처리 | 내용 | 이유 |
|---|---|---|
| 사람 확정 | 최근 5프레임 중 3번 이상 | 한 프레임 오탐 제거 |
| 사람 수 | 최근 5프레임 중 3번 이상 보인 인원, 방문 중 최대 인원 기억 | 사람이 겹쳐서 1명으로 보이는 순간에 판정이 바뀌지 않게 |
| 얼굴 확인 범위 | YOLO 사람 박스를 15% 넓혀 그 안에서만 얼굴 찾기, 0.3초 간격 | 연산량 절약, 배경 얼굴(포스터 등) 오인식 방지 |
| 등록자 확정 | 같은 등록자가 2번 이상 인식 | |
| 미확인 확정 | 모르는 얼굴이 5초 안에 3번 이상, 또는 사람은 있는데 5초 동안 얼굴 판정 불가 | 얼굴을 가리거나 돌린 사람도 미확인으로 처리 |
| 너무 작은 얼굴 | 40px 미만은 판정하지 않음 | 멀리 있는 흐린 얼굴로 잘못 판단하지 않게 |
| 위험물 확정 | 최근 6프레임 중 3번 이상 | 한두 프레임 놓쳐도 유지, 순간 오탐 제거 |
| 카메라 켜진 직후 | 2초 동안 위험물 무시 | 노출 조정 중 흐린 화면을 커터칼로 오탐 |

### 3-4. 추론 결과에 따른 동작 규칙

**① 카메라 켜기 (센서 → AI)**

| 조건 | 동작 |
|---|---|
| 초음파 100cm 안에 5초 이상 머묾 (110cm 넘으면 해제) | 카메라를 켜고 판단 시작 |
| 대기 중 버튼(키패드) 입력 | 카메라를 켜고 판단 시작 (버튼은 체류 조건과 관계없이 항상 감지) |
| 문고리 회전·두드림 | 1m·5초 체류 조건이 충족된 뒤에만 판정 (문 앞에 사람이 있을 때만 의미 있는 신호) |
| 대기 상태가 3초 이어짐 | 카메라 끔 |
| 카메라를 켜고 10초 동안 사람이 안 보임 | 대기로 돌아감 (센서가 반응했으면 "📟 문 앞 활동 감지" 요약 전송) |

**② 방문자 판정 (AI 추론 결과 → 동작)**

![방문자 판정 상태도](docs/images/visitor_states.png)

| 추론 결과 / 신호 | 판단 | 휴대폰 (텔레그램) | 스피커 | 사진 |
|---|---|---|---|---|
| 인원 전원이 등록된 얼굴 | 등록자 방문 | 🏠 "OOO님이 도착했습니다" | "OOO님, 어서 오세요." | 저장 안 함 |
| 등록자 + 위험물 | 경보 안 함 | 떠날 때 방문 기록에 포함 | - | 안내 사진 1장 (`notice/`) |
| 모르는 얼굴 또는 얼굴 미확인 | 감시 | - | - | 3초마다 임시 저장 (`tmp/`) |
| 감시 중 위험물 탐지 | **방범 상황** | 🚨 첫 경고 (사진 + 인원·체류 시간·감지 내용) | "경고합니다. 지금 녹화 중이며, 집주인에게 알림을 보냈습니다." | 증거 폴더로 이동 (`evidence/`) |
| 감시 중 문고리 회전 | **방범 상황** | 〃 | 〃 | 〃 |
| 감시 중 키패드(버튼) 입력 | **방범 상황** | 〃 | 〃 | 〃 |
| 감시 중 10초 안에 3번 이상 두드림 | **방범 상황** | 〃 | 〃 | 〃 |
| 감시 30초 이상 서성임 | **방범 상황** | 〃 | 〃 | 〃 |
| 방범 상황에서 새 행동 발생 | 추가 알림 | 🔔 5초 간격, 새로 생긴 일만 | - | 계속 저장 |
| 방범 상황 뒤 3초 동안 전원 등록자로 확인 | 정정 (방문당 1번) | ℹ️ "확인 결과 등록자 OOO님이었습니다" | - | 보관 유지 |
| 방범 상황에서 8초 동안 사람 없음 | 떠남 | ✅ 체류 시간, 누적 행동, 사진 수 요약 | - | 보관 |
| 경고 없이 떠남 | 정상 방문 | - | - | 임시 사진 삭제 |

**실제 알림 예시** (`sensor_log.txt`에서 발췌, 등록자 1명 + 모르는 사람 1명)

```
🔔 방문자 활동 추가 · 50초째
👥 2명 · 등록자 jua · 미확인 1명
🆕 최근 5초
  • 키패드 +2
📊 누적: 키패드 8회

✅ 방문자가 떠났습니다
👥 최대 2명 · 등록자 jua · 미확인 1명
⏱ 16:04:05 ~ 16:05:02 (57초)
📊 누적: 키패드 8회
📁 증거 사진 22장 보관 (20261207_160405)
```

### 3-5. 라즈베리파이 측정 성능

| 항목 | 목표 | 측정값 | 측정 방법 |
|---|---|---|---|
| YOLO 추론 속도 (기본 + 파인튜닝 모델 2개, 얼굴 인식 포함) | 5 FPS 이상 | 🚧 | 카메라 화면 왼쪽 위 `FPS` 표시 |
| 접근 확정 → 등록자 도착 알림 | 3초 이내 | **약 4.5~5초** | `sensor_log.txt`의 초음파 접근 시각과 알림 시각 차이 (2026-12-06 14:50:24.5 → 14:50:29, 2026-12-07 16:04:05.1 → 16:04:10). 카메라를 켜는 시간이 포함됨 |
| 경고 발생 → 휴대폰 텍스트 도착 | 3초 이내 | 🚧 | |
| 경고 발생 → 휴대폰 사진 도착 | 5초 이내 | 🚧 | |

<!-- 🚧 FPS: ./safedoor 실행 후 모니터 화면의 FPS 값을 사람 있을 때/없을 때 각각 적기 -->

---

## 4. 멀티태스킹·동기화 구현 [필수]

### 4-1. 프로세스·스레드 구성

![프로세스·스레드 구성도](docs/images/process_threads.png)

**멀티프로세스를 쓴 곳과 이유**

| 프로세스 | 나눈 이유 |
|---|---|
| P2 센서 | 노크는 수십~수백 ms 동안의 진동이라 100Hz로 끊김 없이 읽어야 합니다. YOLO가 한 프레임을 오래 계산해도 센서 읽기가 멈추지 않도록 분리했습니다. |
| P1 비전 | 가장 무거운 AI 추론을 따로 돌려 Pi 5의 다른 코어를 쓰게 했습니다. Python 프로그램이 오류로 죽어도 센서·알림은 계속 동작하고, P1이 5초 뒤 다시 실행합니다. |
| P3 판단 | 센서 이벤트를 체류 조건에 따라 걸러 필요한 곳(P1, P4)에만 보냅니다. 부모 프로세스로서 나머지를 시작하고 종료 시 정리합니다. |
| P4 기록·알림 | 텔레그램 HTTPS 전송은 인터넷 상태에 따라 수 초가 걸릴 수 있어서, 네트워크가 느려도 판단·센서가 밀리지 않도록 분리했습니다. |

**멀티스레드를 쓴 곳과 이유**

| 위치 | 스레드 | 이유 |
|---|---|---|
| P4 | 텔레그램 수신 | 휴대폰 명령을 long polling으로 계속 기다려야 해서 별도 스레드로 둠 |
| P4 | 스레드 A (알림·증거) | 사진 업로드가 오래 걸려도 음성 경고가 바로 나오도록 전송과 재생을 분리 |
| P4 | 스레드 B (음성) | 스피커를 이 스레드만 사용해 경고 문장이 겹치지 않고 차례대로 재생 |
| Python | UDP 수신 | 메인 루프가 YOLO 계산 중이어도 센서 이벤트를 놓치지 않도록 받아서 큐에 쌓음 |
| Python | 실시간 보기 HTTP 서버 | 휴대폰이 영상을 받는 동안에도 판단 루프가 계속 돌도록 분리 |

### 4-2. 프로세스 간 통신 (IPC)

| 방식 | 방향 | 목적 | 위치 |
|---|---|---|---|
| **System V 메시지 큐** (`msgget`/`msgsnd`/`msgrcv`) | P2 → P3 (mtype 1) | 센서 이벤트 전달 (접근, 노크, 강한 충격, 문고리, 버튼) | `ipc.c`, `sensor_process.c` |
| 〃 | P3 → P4 (mtype 2) | 기록할 이벤트 전달 | `decision_process.c`, `logger_process.c` |
| 〃 | P3 → P1 (mtype 3) | 카메라 켜기/끄기, 문 이벤트 전달 | `decision_process.c`, `vision_process.c` |
| **UDP 소켓** `127.0.0.1:5005` | P1 → Python | C 이벤트를 JSON으로 Python에 전달 (`presence`, `handle`, `knock`, `keypad`, `live`, `reload_faces`) | `vision_process.c`, `phone_commands.c`, `face_register.c` → `SafedoorVision.py` |
| **UDP 소켓** `127.0.0.1:5006` | Python → P4 | 경고 문장, 사진 경로, 스피커 문장 전달 | `safedoor_camera.py` → `logger_process.c` |
| **fork + exec** | P1 → Python | Python 카메라 프로그램 실행, 종료 감시 (`waitpid`) | `vision_process.c` |
| **시그널** (SIGTERM, SIGINT) | P3 → 자식들, P1 → Python | 정상 종료 (카메라 정리 후 종료) | `main.c`, `vision_process.c` |

메시지 큐 하나에 **mtype으로 받는 쪽을 구분**해서, 각 프로세스는 자기 mtype만 꺼내 갑니다. C와 Python 사이는 언어가 달라 메시지 큐 대신 **같은 Pi 안의 UDP + JSON 한 줄**을 썼습니다. 받는 쪽이 꺼져 있어도 보내는 쪽은 멈추지 않습니다.

**메시지 구조 (`event.h`)**

```c
typedef struct {
    long mtype;              /* 1: 센서→판단, 2: 판단→기록, 3: 판단→비전 */
    int32_t code;            /* EVENT_PRESENCE_ON, EVENT_KNOCK, EVENT_HANDLE_ROTATION ... */
    int32_t source;          /* 초음파, 문고리 ADXL345, 문 ADXL345, 버튼 */
    int64_t realtime_sec;
    int32_t realtime_nsec;
    uint64_t monotonic_ns;   /* 반복 노크 간격 계산용 */
    double value1, value2, value3;
    char detail[128];
} EventMessage;
```

**P3 판단 → 목적지 분기 (`decision_process.c` 일부)**

```c
case EVENT_HANDLE_ROTATION:
    if (presence_active) {                    /* 1m·5초 체류 중일 때만 의미 있음 */
        forward_to_logger(queue_id, &event);  /* mtype 2 */
        forward_to_vision(queue_id, &event);  /* mtype 3 */
    }
    break;
case EVENT_BUTTON_PRESS:                      /* 버튼은 체류 조건과 관계없이 항상 */
    forward_to_logger(queue_id, &event);
    forward_to_vision(queue_id, &event);
    break;
```

### 4-3. 동기화 (공유 자원 보호)

| 공유 자원 | 누가 같이 쓰나 | 기법 | 위치 |
|---|---|---|---|
| 알림 작업 큐 / 음성 작업 큐 | P4 메인 스레드(넣기) ↔ 스레드 A·B(꺼내기) | **pthread mutex + 조건 변수** (생산자-소비자) | `alert_workers.c` |
| 텔레그램 전송 | 스레드 A, 수신 스레드(답장) | **pthread mutex** (`send_mutex`)로 한 번에 하나만 전송, 최소 1.1초 간격 | `telegram.c` |
| 등록 얼굴 (`registration_photos/`, `face_db/`) — P4 안 | 사진 저장, 등록 실행 | **pthread mutex** (`face_mutex`) | `face_register.c` |
| 등록 얼굴 — 프로세스 사이 | P4(등록) ↔ Python(읽기) | **파일 잠금 `flock`**: 등록할 때 배타 잠금, Python이 읽을 때 공유 잠금 | `face_register.c`, `safedoor_camera.py` |
| 스피커 | 경고 문장, 인사 문장, `/say` 문장 | 스레드 B 한 곳에서만 재생 (단일 소유) | `alert_workers.c` |
| 증거·안내 사진 | Python(저장) ↔ 스레드 A(전송) | 저장을 끝낸 뒤 경로만 전달하고 이 폴더는 지우지 않음 → 잠금 불필요 | `safedoor_camera.py` |

**작업 큐: 꺼낼 때만 잠그고, 느린 작업은 잠금 밖에서 (`alert_workers.c` 일부)**

```c
static bool queue_pop(JobQueue *q, AlertJob *job)
{
    pthread_mutex_lock(&q->mutex);
    while (q->count == 0 && !q->stop)
        pthread_cond_wait(&q->cond, &q->mutex);   /* 일이 없으면 잠들어 기다림 (CPU 0%) */
    if (q->stop) {
        pthread_mutex_unlock(&q->mutex);
        return false;
    }
    *job = q->jobs[q->head];
    q->head = (q->head + 1) % JOB_QUEUE_SIZE;
    q->count--;
    pthread_mutex_unlock(&q->mutex);              /* 전송·재생 전에 잠금 해제 */
    return true;
}
```

- 큐가 가득 차면 넣는 쪽이 기다리지 않고 **가장 오래된 작업을 버립니다.** 메인 스레드가 막히면 로그 기록까지 멈추기 때문입니다.

**얼굴 DB: 프로세스 간 파일 잠금 (`safedoor_camera.py` 일부)**

```python
with open(os.path.join(d, "face_db", ".lock"), "a") as lock:
    fcntl.flock(lock, fcntl.LOCK_SH)        # P4가 등록 중(LOCK_EX)이면 끝날 때까지 기다림
    face = FaceRecognition(FACE_THRESHOLD)  # face_db/*.npy 읽기
```

- **교착상태 방지:** 잠금 순서를 `face_mutex` → `flock`으로 고정했고, 사진 다운로드·텔레그램 답장 같은 네트워크 작업은 잠금 밖에서 합니다.

---

## 5. 빌드 및 실행 방법

### 5-1. 저장소 구조

```
SafeDoor/
├── README.md
├── docs/images/                   # README 구조도 이미지
├── SafedoorVision.py              # 카메라·YOLO·센서 이벤트 수신·기본 상태 머신
├── yolo26n.pt                     # 기본 YOLO 모델 (COCO)
├── yolo26n_ncnn_model/            # 기본 YOLO 모델 NCNN 변환본
├── SafeDoor_OpenCV/               # 얼굴 인식
│   ├── recognize_face.py          #   YuNet + SFace 등록자 비교
│   ├── register_faces.py          #   등록 사진 → face_db/<이름>.npy
│   ├── detect_face.py             #   얼굴 탐지 단독 테스트
│   ├── models/                    #   YuNet, SFace ONNX 모델
│   └── face_db/                   #   등록 얼굴 특징값 (저장소에는 올리지 않음)
└── SafeDoor_project/              # 메인 프로그램 (여기서 실행)
    ├── Makefile
    ├── main.c                     #   P3 판단 + 프로세스 시작
    ├── sensor_process.c, sensor.c, button.c       # P2 센서
    ├── decision_process.c                         # P3 판단
    ├── vision_process.c                           # P1 비전 중계
    ├── logger_process.c, logger.c, telegram.c,    # P4 기록·알림
    │   alert_workers.c, face_register.c, phone_commands.c
    ├── ipc.c, ipc.h, event.h, config.h            # IPC, 이벤트 구조, 설정값
    ├── safedoor_camera.py         #   카메라 통합 (YOLO 2개 + 얼굴 + 알림)
    ├── live_stream.py             #   휴대폰 실시간 보기
    ├── tts_say.sh                 #   스피커 음성
    ├── pi_deploy/best_ncnn_model/ #   커터칼·가위 파인튜닝 모델
    └── .env                       #   텔레그램 토큰 (저장소에는 올리지 않음)
```

`venv_py/`(Python 가상환경)는 용량이 커서 저장소에 올리지 않았습니다. 아래 순서대로 다시 만들면 됩니다. 폴더 위치가 정해져 있어서(`config.h`의 `../venv_py/bin/python`, `../SafeDoor_OpenCV`) **위 구조를 그대로 유지해야 합니다.**

### 5-2. 실행 전 설정

**① 시스템 패키지**

```bash
sudo apt update
sudo apt install -y build-essential pkg-config i2c-tools gpiod libgpiod-dev \
                    libcurl4-openssl-dev libjson-c-dev python3-picamera2 ffmpeg espeak-ng
```

**② I2C 켜기, 권한**

```bash
sudo raspi-config nonint do_i2c 0      # 또는 raspi-config > Interface Options > I2C
sudo usermod -aG i2c,gpio "$USER"      # 적용하려면 로그아웃 후 다시 로그인
i2cdetect -y 1                         # 0x1d, 0x53 두 개가 보이면 정상
```

**③ Python 가상환경** (저장소 최상위 폴더에서)

```bash
python3 -m venv --system-site-packages venv_py   # 시스템 picamera2를 같이 쓰기 위해 옵션 필요
venv_py/bin/pip install ultralytics ncnn "opencv-python>=4.8" numpy edge-tts
```

**④ 텔레그램 설정** — `SafeDoor_project/.env`

```dotenv
TELEGRAM_TOKEN=BotFather에서_받은_토큰
TELEGRAM_CHAT_ID=알림받을_채팅_ID
```

```bash
chmod 600 SafeDoor_project/.env
```

- 휴대폰에서 봇에게 먼저 `/start`를 보내야 메시지를 주고받을 수 있습니다.
- `.env`가 없거나 인터넷이 끊겨도 센서 감지와 로그 기록은 동작합니다.

**⑤ 블루투스 스피커** — Pi의 기본 오디오 출력으로 지정합니다. (스피커가 없으면 Pi 기본 출력으로 재생됩니다.)

**사용 포트** (모두 Pi 내부 `127.0.0.1`, 8080만 같은 와이파이에 열림)

| 포트 | 용도 |
|---|---|
| UDP 5005 | C → Python 이벤트 |
| UDP 5006 | Python → C 경고, `/say` |
| TCP 8080 | `/live` 실시간 화면 (요청마다 새 key 발급) |

### 5-3. AI 모델 준비

| 모델 | 위치 | 준비 방법 |
|---|---|---|
| YOLO26n NCNN | `yolo26n_ncnn_model/` | 저장소에 포함. 다시 만들려면 `venv_py/bin/yolo export model=yolo26n.pt format=ncnn imgsz=320` |
| 커터칼·가위 YOLO11n NCNN | `SafeDoor_project/pi_deploy/best_ncnn_model/` | 저장소에 포함 |
| YuNet, SFace | `SafeDoor_OpenCV/models/` | 아래 명령으로 다운로드 |

```bash
cd SafeDoor_OpenCV/models
wget https://media.githubusercontent.com/media/opencv/opencv_zoo/main/models/face_detection_yunet/face_detection_yunet_2023mar.onnx
wget https://media.githubusercontent.com/media/opencv/opencv_zoo/main/models/face_recognition_sface/face_recognition_sface_2021dec.onnx
```

**등록자 얼굴 준비** (둘 중 하나)

- 텔레그램: 얼굴 사진에 캡션으로 이름(예: `jua`)을 달아 5장 이상 보내고 `/register jua`
- 직접: `SafeDoor_OpenCV/registration_photos/jua/`에 얼굴이 1명만 나온 사진 5장 이상을 넣고
  ```bash
  cd SafeDoor_OpenCV
  ../venv_py/bin/python register_faces.py --name jua
  ```

### 5-4. 빌드

```bash
cd SafeDoor_project
make clean
make            # 실행 파일 safedoor 생성
make check      # GCC, libgpiod, libcurl, json-c 버전 확인
```

### 5-5. 하드웨어 연결 및 실행 순서

1. 전원을 끈 상태에서 [2-2 하드웨어 구성](#2-2-하드웨어-구성)대로 센서를 연결합니다. **초음파 ECHO는 반드시 전압 분배 저항을 거칩니다.**
2. 카메라를 연결하고 인식을 확인합니다: `rpicam-hello --list-cameras`
3. Pi를 켜고 I2C 센서를 확인합니다: `i2cdetect -y 1`
4. 블루투스 스피커를 연결하고 기본 출력으로 지정합니다.
5. 실행합니다. **반드시 `SafeDoor_project` 폴더에서 실행해야 합니다.**
   ```bash
   cd SafeDoor_project
   ./safedoor
   ```
   - P4 → P1(Python 카메라 자동 실행) → P2 순서로 시작되고, P3는 부모 프로세스에서 돕니다.
   - 모니터가 연결돼 있으면 카메라 화면이 뜨고, SSH 접속처럼 화면이 없으면 자동으로 화면 없이 실행됩니다.
   - 종료: `Ctrl+C` (자식 프로세스와 카메라를 정리한 뒤 종료)
6. 결과 확인
   - 로그: `SafeDoor_project/sensor_log.txt`
   - 증거 사진: `~/safedoor/evidence/<날짜_시각>/`, 등록자 + 위험물 안내 사진: `~/safedoor/notice/`

**단독 테스트**

```bash
# 카메라 프로그램만 (센서 없이, 노트북 웹캠)
cd SafeDoor_project
../venv_py/bin/python safedoor_camera.py --usb 0 --always-near

# 센서 이벤트를 손으로 보내기 (다른 터미널)
echo '{"type":"presence","value":1}' | nc -u -w0 127.0.0.1 5005
echo '{"type":"handle"}'             | nc -u -w0 127.0.0.1 5005

# 얼굴 인식만
cd SafeDoor_OpenCV
../venv_py/bin/python recognize_face.py
```

| `safedoor_camera.py` 옵션 | 설명 |
|---|---|
| `--usb 0` | Pi 카메라 대신 USB 웹캠 |
| `--always-near` | 초음파 없이 항상 가까이 있다고 가정 |
| `--headless` | 화면 없이 실행 |
| `--danger-model none` | 파인튜닝 위험물 모델 끄고 기본 모델만 사용 |

※ `./safedoor` 실행 중에는 `safedoor_camera.py`를 따로 실행하지 마세요. UDP 5005 포트가 겹칩니다.

**휴대폰 명령 (텔레그램)**

| 명령 | 동작 |
|---|---|
| `/say 문장` | 문 앞 스피커로 문장을 남성 목소리로 읽음 |
| `/live` / `/live off` | 실시간 카메라 링크 받기 (같은 와이파이, 5분) / 종료 |
| 사진 + 캡션 `이름` | 등록용 얼굴 사진 저장 |
| `/register 이름` (`overwrite`) | 얼굴 등록 (덮어쓰기) |
| `/faces`, `/help` | 등록 현황, 사용법 |

### 5-6. 주요 설정값

임계값은 한 곳에서 바꿀 수 있게 모아 두었습니다.

| 파일 | 설정 | 값 |
|---|---|---|
| `config.h` | 초음파 접근 / 해제 / 체류 | 100cm / 110cm / 5초 |
| `config.h` | 노크 / 강한 충격 / 해제 | 0.25g / 0.70g / 0.10g |
| `config.h` | 문고리 기울기 변화 / 재무장 | 15° / 7° |
| `config.h` | 버튼 디바운스 | 50ms |
| `SafedoorVision.py` | 서성임 / 떠남 판단 / 사진 간격 | 30초 / 8초 / 3초 |
| `safedoor_camera.py` | 얼굴 유사도 / 위험물 기준 / 추가 알림 간격 | 0.5 / 0.10·0.75 / 5초 |

---

## 6. 데모 소개

🚧 *시연 영상 촬영 후 링크 추가*

- 데모 영상: <!-- YouTube 링크 또는 demo/ 폴더 -->

**시나리오**

1. **등록자 방문:** 등록된 팀원이 문 앞 1m 안에 5초 이상 서 있으면 카메라가 켜지고, 휴대폰에 "🏠 jua님이 도착했습니다" 알림이 오며 스피커가 "jua님, 어서 오세요."라고 말합니다.
2. **모르는 사람의 수상한 행동:** 등록되지 않은 사람이 문 앞에서 문고리를 돌리거나 키패드 버튼을 누르면, 휴대폰에 사진과 함께 "🚨 확인되지 않은 방문자" 경고가 오고 스피커가 "경고합니다. 지금 녹화 중이며, 집주인에게 알림을 보냈습니다."라고 말합니다.
3. **위험물 탐지:** 모르는 사람이 커터칼이나 가위를 들고 있으면 위험물 탐지 경고가 옵니다.
4. **추가 알림과 떠남 요약:** 계속 행동하면 5초마다 새로 생긴 일만 알림이 오고, 떠나면 체류 시간·행동 횟수·증거 사진 수가 정리된 요약이 옵니다.
5. **원격 경고:** 휴대폰에서 `/say 집 앞에 계신 거 압니다. 위협하실 경우 신고하겠습니다.`를 보내면 스피커가 읽습니다.
6. **실시간 보기:** 휴대폰에서 `/live`를 보내고 받은 링크를 열면 문 앞 화면이 보입니다.

---

## 7. 문제점·해결 방안·한계

### 7-1. 개발 중 겪은 문제와 해결

**AI**

| 문제 | 원인 | 해결 |
|---|---|---|
| COCO 모델로 커터칼을 찾을 수 없음 | COCO 80개 클래스에 커터칼이 없음 | 커터칼·가위 데이터셋으로 파인튜닝한 YOLO11n 모델을 추가로 사용 |
| 파인튜닝 모델이 사람을 잘 못 찾음 | 위험물 위주로 학습 | 사람은 기본 COCO 모델, 커터칼·가위만 파인튜닝 모델에서 가져와 두 모델 결과를 합침 |
| 파인튜닝 모델이 맨손·흐린 화면을 커터칼로 오탐 | 신뢰도 0.5~0.65에서 오탐 발생 | 기준을 0.75로 올리고, 6프레임 중 3번 규칙 적용 |
| 카메라 켜진 직후 커터칼 오탐 | 노출이 맞춰지는 동안 흐린 화면 | 카메라를 켠 뒤 2초 동안 위험물 무시 |
| COCO 모델이 식칼·야구방망이를 거의 못 잡음 | 기준 0.2에서도 점수가 낮게 나옴 | 위험물 기준만 0.10으로 낮추고 여러 프레임 투표로 오탐을 거름 |
| 여러 명이 겹치면 인원이 1명으로 바뀌어 판정이 흔들림 | 프레임마다 사람 박스 수가 달라짐 | 5프레임 중 3번 이상 보인 인원을 쓰고, 방문 중 최대 인원을 기억 |
| 경고를 보냈다가 등록자로 바뀌고 다시 경고하는 반복 | 얼굴이 순간적으로 다르게 인식됨 | 미확인 → 등록자 전환은 3초 동안 전원 확인될 때만, 경고 뒤에는 방문당 1번만 |
| 알림이 너무 많이 옴 | 이벤트마다 전송 | 방문 단위로 묶어 첫 경고 1번 + 5초 간격 추가 알림(새로 생긴 일만) + 떠날 때 요약 1번 |

**센서·하드웨어**

| 문제 | 원인 | 해결 |
|---|---|---|
| HC-SR04 ECHO(5V)를 Pi GPIO(3.3V)에 바로 연결하면 위험 | 전압 차이 | 저항 전압 분배로 약 3.0V로 낮춤 |
| ADXL345 2개의 주소가 겹침 | 같은 센서 2개를 한 I2C 버스에 연결 | SDO를 GND·3.3V로 나눠 0x53, 0x1D로 구분 |
| 버튼이 누르지 않아도 눌린 것으로 감지 | 외부 풀업 접촉 불량으로 입력이 떠 있음 | 내부 풀업도 함께 켜고 50ms 디바운스 |
| 1m 경계에서 접근/해제가 계속 반복 | 측정값 흔들림 | 접근 100cm, 해제 110cm로 히스테리시스 적용 |
| 물체가 계속 1m 안에 있으면 카메라가 반복해서 켜짐 | 접근 상태가 유지됨 | 새 접근(0→1)이나 문 이벤트가 있을 때만 카메라 켜기 |
| Python이 재시작되면 현재 접근 상태를 모름 | UDP 이벤트를 놓침 | P1이 접근 상태를 1초마다 다시 보냄 |

**시스템**

| 문제 | 원인 | 해결 |
|---|---|---|
| YOLO 계산 중 센서 이벤트 누락 우려 | 한 프로그램에서 순서대로 처리 | 센서·비전·알림을 프로세스로 분리, Python 안에서도 수신 스레드 + 큐 사용 |
| 사진 전송 중 음성 경고가 늦게 나옴 | 전송과 재생을 한 흐름에서 처리 | P4 안에서 전송(스레드 A)과 음성(스레드 B)을 분리 |
| 카메라를 껐다 켜면 "사용 중" 오류 | Picamera2를 stop만 하고 close하지 않음 | 끌 때 `picam.close()`까지 호출 |
| 텔레그램 등록 중 카메라 프로그램이 얼굴 DB를 읽으면 깨진 파일을 읽을 수 있음 | 두 프로세스가 같은 파일 사용 | `flock` 배타/공유 잠금, 등록 후 재시작 없이 다시 읽기 |
| 텔레그램 전송 제한 | 같은 채팅방에 너무 빠르게 보냄 | 전송 사이 최소 1.1초 간격 |
| 실행 전 쌓인 옛 텔레그램 명령이 실행됨 | 시작 시 이전 메시지를 읽음 | 시작할 때 이전 메시지를 비우고 새 메시지만 처리 |
| 화면에 한글 표시가 깨짐 | `cv2.putText`가 한글을 못 그림 | 화면 표시는 영어(IDLE, WATCH, ALERT, FPS 등) |

### 7-2. 현재 한계

- **ADXL345로는 일부 회전을 감지하지 못합니다.** 기울기 변화를 중력 방향으로 추정하기 때문에, 중력 방향과 나란한 축을 중심으로 도는 회전은 놓칠 수 있습니다.
- **센서 임계값은 우드락 모형 문 기준입니다.** 실제 문은 재질·두께·센서 고정 방식이 달라 다시 측정해 맞춰야 합니다.
- **HC-SR04는 사람과 물체를 구분하지 못합니다.** 그래서 카메라로 사람을 다시 확인하지만, 택배 상자 같은 물체가 놓이면 카메라가 한 번 켜집니다.
- **위험물 탐지가 데이터에 의존합니다.** 커터칼을 대각선으로 세워 들거나 손에 대부분 가려지면 놓칠 수 있고, COCO 모델의 식칼·야구방망이 탐지율은 낮습니다.
- **얼굴 인식은 조명과 각도에 약합니다.** 역광·마스크·모자로 얼굴이 가려지면 5초 뒤 미확인으로 처리됩니다. 가족이 얼굴을 가리면 경고가 갈 수 있습니다.
- **알림과 음성은 인터넷이 필요합니다.** 인터넷이 끊기면 텔레그램 전송이 안 되고, 음성은 품질이 낮은 espeak-ng로 바뀝니다. 로그와 사진 저장은 계속됩니다.
- **실시간 보기는 같은 와이파이에서만 됩니다.**
- Linux 사용자 공간 프로그램이라 센서 100Hz는 목표값이며, 부하에 따라 간격이 달라질 수 있습니다.

### 7-3. 시간이 더 있었다면 해 보고 싶은 개선

- 실제 문 앞 조명·거리에서 위험물 사진을 더 모아 다시 학습하고, 식칼·야구방망이도 파인튜닝 모델에 추가
- 얼굴 인식 실패 시 등록자가 휴대폰에서 "아는 사람" 버튼을 눌러 경고를 해제하는 기능
- 휴대폰과 블루투스로 직접 연결해 인터넷 없이도 알림 받기
- 오프라인 한국어 TTS 모델로 바꿔 인터넷 없이도 자연스러운 음성 경고
- 실제 문에 장착해 센서 임계값 재측정
- 시스템을 `systemd` 서비스로 등록해 Pi를 켜면 자동 실행

---

## 8. 팀원 및 역할

🚧 *최종 역할 분담 확인 후 작성*

| 이름 | 담당 파트 |
|---|---|
| 신주아 (팀장) | |
| 김동현 | |
| 노재혁 | |
| 이성재 | |
