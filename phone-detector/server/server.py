"""
server.py
EE 250 Final Project: Phone Detector (laptop node)
Webcam -> YOLOv8n (person + cell phone) -> focus_logic -> MQTT to ESP32,
and logs to InfluxDB for Grafana.

Run on Windows Python (needs the webcam). Keys in the video window:
  s = start/stop session (same as ESP button), q = quit

AI acknowledgment: first draft written with help from Claude (Anthropic).
Reviewed, tested and tuned by the team.
Libraries: ultralytics, opencv-python, paho-mqtt, influxdb
"""
import json
import time

import cv2
import paho.mqtt.client as mqtt
from ultralytics import YOLO

from focus_logic import Focus, phone_in_hand, DESK_Y

BROKER = "localhost"
CAM_INDEX = 0
CONF = 0.4
PERSON, PHONE = 0, 67          # COCO class ids
USE_INFLUX = True

focus = Focus()

# ---------- InfluxDB (optional) ----------
influx = None
if USE_INFLUX:
    try:
        from influxdb import InfluxDBClient
        influx = InfluxDBClient("localhost", 8086, database="focus")
        influx.create_database("focus")
        print("InfluxDB OK")
    except Exception as e:
        print("InfluxDB off:", e)
        influx = None


def log(measurement, fields):
    if influx is None:
        return
    try:
        influx.write_points([{"measurement": measurement, "fields": fields}])
    except Exception as e:
        print("influx write failed:", e)


# ---------- MQTT ----------
def on_connect(client, userdata, flags, rc, props=None):
    print("MQTT connected")
    client.subscribe("focus/cmd")
    client.subscribe("focus/esp")


def on_message(client, userdata, msg):
    if msg.topic == "focus/cmd":
        focus.toggle(time.time())
        print("session", "ON" if focus.session else "OFF", "(button)")
    elif msg.topic == "focus/esp":
        print("ESP is", msg.payload.decode())


mq = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)
mq.on_connect = on_connect
mq.on_message = on_message
mq.connect(BROKER, 1883)
mq.loop_start()


def publish_state():
    msg = {"level": focus.level, "state": focus.state,
           "session": 1 if focus.session else 0, "pickups": focus.pickups}
    mq.publish("focus/state", json.dumps(msg), retain=True)


# ---------- main loop ----------
model = YOLO("yolov8n.pt")     # downloads on first run
cap = cv2.VideoCapture(CAM_INDEX)

last_t = time.time()
last_pub = 0
last_log = 0
last_level, last_session = -1, None

while True:
    ok, frame = cap.read()
    if not ok:
        print("camera read failed")
        break
    h = frame.shape[0]

    res = model(frame, classes=[PERSON, PHONE], conf=CONF, verbose=False)[0]
    boxes = res.boxes.xyxy.tolist()
    classes = [int(c) for c in res.boxes.cls.tolist()]
    persons = [b for b, c in zip(boxes, classes) if c == PERSON]
    phones = [b for b, c in zip(boxes, classes) if c == PHONE]
    in_hand = phone_in_hand(phones, persons, h)

    now = time.time()
    dt = now - last_t
    last_t = now
    focus.update(in_hand, len(persons) > 0, now, dt)

    # pickups that just ended
    for d in focus.events:
        print(f"pickup ended: {d}s")
        log("pickup", {"duration_s": float(d)})
    focus.events.clear()

    # publish on change, plus heartbeat every 2 s (ESP fails safe without it)
    if focus.level != last_level or focus.session != last_session or now - last_pub > 2:
        publish_state()
        last_level, last_session, last_pub = focus.level, focus.session, now

    if focus.session and now - last_log > 1:
        log("focus", {"level": focus.level, "phone": int(in_hand),
                      "person": int(len(persons) > 0),
                      "distracted_s": round(focus.distracted_s, 1),
                      "pickups": focus.pickups})
        last_log = now

    # overlay for the demo
    view = res.plot()
    cv2.line(view, (0, int(DESK_Y * h)), (view.shape[1], int(DESK_Y * h)), (0, 255, 255), 1)
    text = f"{focus.state.upper()}  lvl {focus.level}  pickups {focus.pickups}  distracted {focus.distracted_s:.0f}s"
    cv2.putText(view, text, (10, 30), cv2.FONT_HERSHEY_SIMPLEX, 0.7, (0, 0, 255), 2)
    cv2.imshow("phone detector", view)

    key = cv2.waitKey(1) & 0xFF
    if key == ord("q"):
        break
    if key == ord("s"):
        focus.toggle(time.time())
        print("session", "ON" if focus.session else "OFF", "(keyboard)")

if focus.session:
    focus.toggle(time.time())
publish_state()
time.sleep(0.3)
cap.release()
cv2.destroyAllWindows()
mq.loop_stop()
