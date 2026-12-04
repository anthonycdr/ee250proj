/*
 * main.c
 * EE 250 Final Project: Phone Detector (ESP32-S3 node, ESP-IDF)
 *
 * Subscribes to focus/state from the laptop and escalates
 * LED -> active buzzer -> fan. Button publishes a session toggle.
 *
 * AI acknowledgment: first draft written with help from Claude (Anthropic).
 * Reviewed, wired, tested and tuned by the team.
 *
 * ESP-IDF components: esp_wifi, esp_netif, esp_event, nvs_flash, mqtt (esp-mqtt), driver (gpio)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "driver/gpio.h"
#include "mqtt_client.h"

/* ---------- CONFIG: change these ---------- */
#define WIFI_SSID   "YOUR_HOTSPOT_NAME"
#define WIFI_PASS   "YOUR_HOTSPOT_PASSWORD"
#define BROKER_URI  "mqtt://172.20.10.10:1883"   /* laptop IPv4 from ipconfig */

#define PIN_LED   GPIO_NUM_18   /* 330 ohm -> LED -> GND */
#define PIN_BUZZ  GPIO_NUM_16   /* 1k -> PN2222 base, buzzer on collector */
#define PIN_FAN   GPIO_NUM_17   /* 440 ohm -> PN2222 base, fan on collector */
#define PIN_BTN   GPIO_NUM_5    /* button to GND, internal pull-up. Check your Lab 6 pin */
/* ------------------------------------------ */

#define TOPIC_STATE "focus/state"   /* laptop -> ESP */
#define TOPIC_CMD   "focus/cmd"     /* ESP -> laptop (button) */
#define TOPIC_ESP   "focus/esp"     /* online / offline (last will) */

#define STALE_MS    6000            /* no message from laptop -> everything off */
#define DEBOUNCE_MS 50

static const char *TAG = "phone_det";

static esp_mqtt_client_handle_t mqtt = NULL;
static volatile bool mqtt_connected = false;
static volatile int level = 0;          /* 0 focused, 1 LED, 2 buzzer, 3 fan */
static volatile bool session_on = false;
static volatile int64_t last_msg_ms = -100000;
static volatile int64_t chirp_until_ms = 0;

static int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

/* Pull an int out of {"level":2,...} without a JSON library */
static int read_int(const char *buf, const char *key, int fallback)
{
    const char *p = strstr(buf, key);
    if (p == NULL) return fallback;
    return atoi(p + strlen(key));
}

/* ---------- MQTT ---------- */
static void handle_state(const char *data, int len)
{
    char buf[160];
    if (len > (int)sizeof(buf) - 1) len = sizeof(buf) - 1;
    memcpy(buf, data, len);
    buf[len] = '\0';           /* MQTT payload is not null-terminated */

    int new_level = read_int(buf, "\"level\":", level);
    if (new_level < 0) new_level = 0;
    if (new_level > 3) new_level = 3;
    bool new_session = read_int(buf, "\"session\":", session_on ? 1 : 0) == 1;

    if (new_session != session_on) chirp_until_ms = now_ms() + 120;   /* beep on start/stop */
    if (new_level != level) ESP_LOGI(TAG, "level %d -> %d", level, new_level);

    level = new_level;
    session_on = new_session;
    last_msg_ms = now_ms();
}

static void mqtt_event_handler(void *arg, esp_event_base_t base, int32_t id, void *event_data)
{
    esp_mqtt_event_handle_t e = event_data;
    switch ((esp_mqtt_event_id_t)id) {
    case MQTT_EVENT_CONNECTED:
        ESP_LOGI(TAG, "MQTT connected");
        mqtt_connected = true;
        esp_mqtt_client_publish(mqtt, TOPIC_ESP, "online", 0, 0, 1);
        esp_mqtt_client_subscribe(mqtt, TOPIC_STATE, 0);
        break;
    case MQTT_EVENT_DISCONNECTED:
        ESP_LOGW(TAG, "MQTT disconnected (auto-reconnects)");
        mqtt_connected = false;
        break;
    case MQTT_EVENT_DATA:
        if (e->topic_len == (int)strlen(TOPIC_STATE) &&
            strncmp(e->topic, TOPIC_STATE, e->topic_len) == 0) {
            handle_state(e->data, e->data_len);
        }
        break;
    default:
        break;
    }
}

static void mqtt_start(void)
{
    esp_mqtt_client_config_t cfg = {
        .broker.address.uri = BROKER_URI,
        .credentials.client_id = "phone-detector-esp",
        .session.last_will = {
            .topic = TOPIC_ESP,
            .msg = "offline",
            .qos = 0,
            .retain = 1,
        },
    };
    mqtt = esp_mqtt_client_init(&cfg);
    esp_mqtt_client_register_event(mqtt, ESP_EVENT_ANY_ID, mqtt_event_handler, NULL);
    esp_mqtt_client_start(mqtt);
}

/* ---------- Wi-Fi ---------- */
static void wifi_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        ESP_LOGW(TAG, "WiFi lost, reconnecting");
        esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *ev = data;
        ESP_LOGI(TAG, "WiFi OK, IP " IPSTR, IP2STR(&ev->ip_info.ip));
        if (mqtt == NULL) mqtt_start();
    }
}

static void wifi_start(void)
{
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event_handler, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event_handler, NULL));

    wifi_config_t wc = { 0 };
    strncpy((char *)wc.sta.ssid, WIFI_SSID, sizeof(wc.sta.ssid));
    strncpy((char *)wc.sta.password, WIFI_PASS, sizeof(wc.sta.password));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wc));
    ESP_ERROR_CHECK(esp_wifi_start());
}

/* ---------- GPIO ---------- */
static void gpio_setup(void)
{
    gpio_config_t out = {
        .pin_bit_mask = (1ULL << PIN_LED) | (1ULL << PIN_BUZZ) | (1ULL << PIN_FAN),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&out);

    gpio_config_t in = {
        .pin_bit_mask = (1ULL << PIN_BTN),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&in);

    gpio_set_level(PIN_LED, 0);
    gpio_set_level(PIN_BUZZ, 0);
    gpio_set_level(PIN_FAN, 0);
}

/* Debounced button: publish a toggle on each press */
static void check_button(void)
{
    static int last_read = 1, stable = 1;
    static int64_t changed_ms = 0;

    int r = gpio_get_level(PIN_BTN);
    if (r != last_read) {
        changed_ms = now_ms();
        last_read = r;
    }
    if (now_ms() - changed_ms > DEBOUNCE_MS && r != stable) {
        stable = r;
        if (stable == 0) {   /* pressed (active low) */
            ESP_LOGI(TAG, "button -> toggle session");
            if (mqtt_connected) {
                esp_mqtt_client_publish(mqtt, TOPIC_CMD, "{\"cmd\":\"toggle\"}", 0, 0, 0);
            }
        }
    }
}

/* Non-blocking output patterns based on the current time */
static void drive_outputs(void)
{
    int64_t t = now_ms();
    bool stale = (t - last_msg_ms) > STALE_MS;   /* laptop went quiet -> fail safe */
    bool led = false, buzz = false, fan = false;

    if (session_on && !stale) {
        switch (level) {
        case 0: led = true; break;                                  /* solid: studying */
        case 1: led = (t / 500) % 2; break;                         /* slow blink */
        case 2: led = (t / 150) % 2; buzz = (t % 1000) < 200; break; /* beep every second */
        case 3: led = (t / 150) % 2; buzz = (t % 600) < 300;        /* faster beeps */
                fan = true; break;                                  /* fan on */
        }
    }
    if (t < chirp_until_ms) buzz = true;

    gpio_set_level(PIN_LED, led);
    gpio_set_level(PIN_BUZZ, buzz);
    gpio_set_level(PIN_FAN, fan);
}

/* ---------- main ---------- */
void app_main(void)
{
    esp_err_t err = nvs_flash_init();   /* Wi-Fi driver needs NVS */
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    gpio_setup();
    wifi_start();

    while (1) {
        check_button();
        drive_outputs();
        vTaskDelay(pdMS_TO_TICKS(10));   /* 10 ms loop */
    }
}
