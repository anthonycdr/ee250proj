"""
test_levels.py
Tests the ESP32 without the camera/YOLO. Type 0-3 to set a level,
"off" to end the session. Resends every 2 s like the real server.
Run while Mosquitto is up and server.py is NOT running.

AI acknowledgment: written with help from Claude (Anthropic).
"""
import json
import threading
import time

import paho.mqtt.client as mqtt

mq = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)
mq.connect("localhost", 1883)
mq.loop_start()

current = {"level": 0, "state": "idle", "session": 0, "pickups": 0}


def heartbeat():
    while True:
        mq.publish("focus/state", json.dumps(current), retain=True)
        time.sleep(2)


threading.Thread(target=heartbeat, daemon=True).start()

print("type 0 (focused), 1 (tick), 2 (beeps), 3 (fan), off, or q")
while True:
    s = input("> ").strip()
    if s == "q":
        break
    if s == "off":
        current = {"level": 0, "state": "idle", "session": 0, "pickups": 0}
    elif s in ("0", "1", "2", "3"):
        current = {"level": int(s), "state": "test", "session": 1, "pickups": 0}
    else:
        continue
    mq.publish("focus/state", json.dumps(current), retain=True)
    print("sent", current)

current = {"level": 0, "state": "idle", "session": 0, "pickups": 0}
mq.publish("focus/state", json.dumps(current), retain=True)
time.sleep(0.3)
mq.loop_stop()
