EE 250 Final Project: Phone Detector
====================================
Team: Anthony Chandra, Siddarth [last name]

The laptop webcam runs YOLOv8n. If you pick up your phone during a study session,
an ESP32 escalates: LED blinks (3 s), active buzzer beeps (10 s), fan turns on
(20 s). A button on the ESP32 starts and stops the session. Every pickup is
logged to InfluxDB and shown in Grafana.

Nodes
-----
  1. Laptop (Windows): webcam + YOLOv8n + focus logic, Mosquitto broker, InfluxDB
  2. ESP32: subscribes to focus/state, drives LED / buzzer / fan, publishes button

MQTT topics
-----------
  focus/state  laptop -> ESP  {"level":0-3,"state":"...","session":0|1,"pickups":n}
                              retained, re-sent every 2 s (ESP turns off if silent 6 s)
  focus/cmd    ESP -> laptop  {"cmd":"toggle"}  (button)
  focus/esp    ESP -> laptop  "online" / "offline" (last will)

Wiring (ESP32)
--------------
  LED:    GPIO18 -> 330 ohm -> LED long leg; LED short leg -> GND
  Button: GPIO5 -> button -> GND   (uses internal pull-up)

  PN2222 pins: flat side facing you, legs down = E  B  C (left to right)

  Buzzer: 5V -> buzzer (+, longer leg) ; buzzer (-) -> PN2222 #1 collector
          PN2222 #1 emitter -> GND ; base -> 1k -> GPIO16
  Fan:    5V -> fan red ; fan black -> PN2222 #2 collector
          PN2222 #2 emitter -> GND ; base -> 440 ohm -> GPIO17
          Diode across the fan if you have one (stripe side to 5V)

  5V = the ESP's 5V/VBUS pin while it is powered over USB. All grounds shared.

How to run
----------
  1. Everything on one network (phone hotspot).
  2. Laptop (Windows, admin PowerShell), open port 1883 once:
       New-NetFirewallRule -DisplayName "MQTT 1883" -Direction Inbound -Protocol TCP -LocalPort 1883 -Action Allow
  3. Start broker:  mosquitto -c server\mosquitto.conf -v
  4. pip install -r server\requirements.txt
  5. (Optional) start InfluxDB + Grafana from Lab 9.
  6. ESP32-S3 (ESP-IDF terminal):
       Set WIFI_SSID, WIFI_PASS, BROKER_URI (laptop IPv4 from ipconfig)
       at the top of esp_node\main\main.c, then:
       cd esp_node
       idf.py set-target esp32s3      (first time only)
       idf.py build
       idf.py -p COM5 flash monitor
  7. Test ESP without camera:  python server\test_levels.py   (type 1, 2, 3, off)
  8. Real run:  cd server ; python server.py
     Press the ESP button (or 's' in the video window) to start a session.
     Pick up your phone and hold it. 'q' quits.

  Offline logic test (no camera): python server\test_logic.py

Grafana panels (database "focus")
---------------------------------
  - focus.level over time (step graph)
  - focus.distracted_s and focus.pickups (stat panels)
  - pickup.duration_s (bar chart, one bar per pickup)

External libraries
------------------
  ESP32: ESP-IDF (esp_wifi, esp_netif, esp-mqtt, gpio driver, FreeRTOS)
  Python: ultralytics (YOLOv8n, COCO weights), opencv-python, paho-mqtt, influxdb
  Services: Mosquitto, InfluxDB 1.x, Grafana

AI acknowledgment
-----------------
  Claude (Anthropic) was used to help draft the firmware, server code and this
  README. All code was reviewed, wired, tested and tuned by the team, and is
  marked with comments at the top of each file.
