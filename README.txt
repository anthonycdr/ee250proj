EE 250 Final Project: Phone Detector
====================================
Team: Anthony Chandra, Siddharth Goyal

The laptop webcam runs YOLOv8n. If you pick up your phone during a study session,
an ESP32 escalates: the buzzer ticks (3 s), the buzzer beeps (10 s), the fan
turns on (20 s). A button on the ESP32 starts and stops the session. The
laptop's video window shows the detections, the current state, the pickup count
and the distracted time live.

Nodes
-----
  1. Laptop (macOS): webcam + YOLOv8n + focus logic, Mosquitto broker, live display
  2. ESP32: subscribes to focus/state, drives buzzer / fan, publishes button

MQTT topics
-----------
  focus/state  laptop -> ESP  {"level":0-3,"state":"...","session":0|1,"pickups":n}
                              retained, re-sent every 2 s (ESP turns off if silent 6 s)
  focus/cmd    ESP -> laptop  {"cmd":"toggle"}  (button)
  focus/esp    ESP -> laptop  "online" / "offline" (last will)

Wiring (ESP32)
--------------
  Button: GPIO5 -> button -> GND   (uses internal pull-up)

  PN2222 pins: flat side facing you, legs down = E  B  C (left to right)

  Buzzer: 5V -> buzzer (+, longer leg) ; buzzer (-) -> PN2222 #1 collector
          PN2222 #1 emitter -> GND ; base -> 1k -> GPIO16
  Fan:    5V -> fan red ; fan black -> PN2222 #2 collector
          PN2222 #2 emitter -> GND ; base -> 440 ohm -> GPIO17
          Diode across the fan if you have one (stripe side to 5V)

  5V = the ESP's 5V/VBUS pin while it is powered over USB. All grounds shared.

How to run (macOS, Apple Silicon)
---------------------------------
  One-time setup
  1. Broker:  brew install mosquitto
  2. Python 3.11 or newer, from the project folder:
       python3 -m venv .venv
       source .venv/bin/activate
       pip install --prefer-binary -r server/requirements.txt
  3. ESP-IDF v6.0.2, installed with the Espressif Installation Manager.
     ESP-IDF 6 no longer bundles MQTT. It is the managed component
     espressif/mqtt, listed in esp_node/main/idf_component.yml and downloaded
     on the first build. If that file is missing, run once inside esp_node:
       idf.py add-dependency espressif/mqtt

  Every run
  1. Phone hotspot on (iPhone: "Maximize Compatibility" on, the ESP32 is
     2.4 GHz only). The laptop and the ESP32 both join it.
  2. Give the laptop a fixed address on the hotspot. The ESP32 connects to
     this address (BROKER_URI in main.c):
       sudo networksetup -setmanual "Wi-Fi" 172.20.10.12 255.255.255.240 172.20.10.1
     Undo afterwards:
       sudo networksetup -setdhcp "Wi-Fi"
  3. Start the broker from the project folder:
       /opt/homebrew/opt/mosquitto/sbin/mosquitto -c server/mosquitto.conf -v
  4. ESP32-S3: WIFI_SSID, WIFI_PASS and BROKER_URI are at the top of
     esp_node/main/main.c. Build and flash:
       source ~/.espressif/tools/activate_idf_v6.0.2.sh
       cd esp_node
       idf.py set-target esp32s3      (first time only)
       idf.py build
       ls /dev/cu.usb*                (shows the port)
       idf.py -p /dev/cu.usbmodem101 flash monitor
  5. Test the ESP32 without the camera (in the .venv terminal):
       python server/test_levels.py   (type 1, 2, 3, off)
  6. Real run:
       cd server
       python server.py
     Press the ESP32 button (or 's' in the video window) to start a session.
     Pick up your phone and hold it. 'q' quits.

  Offline logic test (no camera): python server/test_logic.py

  Notes
  - macOS asks once to let Terminal use the camera. Allow it and run again.
  - If the video shows the iPhone's camera, turn off Continuity Camera on the
    phone or set CAM_INDEX = 1 in server/server.py.

How to run (Windows 10/11, PowerShell)
--------------------------------------
  One-time setup
  1. Broker: install Mosquitto from https://mosquitto.org/download
  2. Python 3.11 or newer, from the project folder:
       python -m venv .venv
       .venv\Scripts\python -m pip install -r server\requirements.txt
  3. ESP-IDF v6, installed with the Espressif Installation Manager.
     MQTT is a separate component in ESP-IDF 6. If
     esp_node\main\idf_component.yml is missing, run once inside esp_node
     (in the ESP-IDF terminal):
       idf.py add-dependency espressif/mqtt
  4. Let the ESP32 reach the broker (PowerShell as administrator):
       New-NetFirewallRule -DisplayName "MQTT 1883" -Direction Inbound -Protocol TCP -LocalPort 1883 -Action Allow

  Every run
  1. Phone hotspot on (iPhone: "Maximize Compatibility" on, the ESP32 is
     2.4 GHz only). The laptop and the ESP32 both join it.
  2. Find the laptop's address on the hotspot:
       ipconfig                       (IPv4 Address under Wi-Fi)
  3. At the top of esp_node\main\main.c, set WIFI_SSID and WIFI_PASS to the
     hotspot, and BROKER_URI to mqtt://<laptop IPv4>:1883
     If the laptop's address changes later, update it and flash again.
  4. Start the broker from the project folder:
       & "C:\Program Files\mosquitto\mosquitto.exe" -c server\mosquitto.conf -v
     If it says the port is already in use, stop the background service first
     (PowerShell as administrator):
       net stop mosquitto
  5. Build and flash the ESP32-S3 from the ESP-IDF terminal:
       cd esp_node
       idf.py set-target esp32s3      (first time only)
       idf.py build
       idf.py -p COM5 flash monitor   (use your port, see Device Manager > Ports)
  6. Test the ESP32 without the camera, from the project folder:
       .venv\Scripts\python server\test_levels.py   (type 1, 2, 3, off, then q)
  7. Real run, from the project folder:
       .venv\Scripts\python server\server.py
     Press the ESP32 button (or 's' in the video window) to start a session.
     Pick up your phone and hold it. 'q' quits.

  Offline logic test (no camera): .venv\Scripts\python server\test_logic.py

  Notes
  - If the camera does not open, allow desktop apps under Settings >
    Privacy & security > Camera, or set CAM_INDEX = 1 in server\server.py.

External libraries
------------------
  ESP32: ESP-IDF v6.0.2 (esp_wifi, esp_netif, esp_event, nvs_flash, gpio driver,
         FreeRTOS) and the espressif/mqtt managed component (esp-mqtt)
  Python: ultralytics (YOLOv8n, COCO weights), opencv-python, paho-mqtt
  Services: Mosquitto

AI acknowledgment
-----------------
  Claude was used to help troubleshoot and debug. All code was written, reviewed, wired, tested and tuned by the team, and is
  marked with comments at the top of each file.
