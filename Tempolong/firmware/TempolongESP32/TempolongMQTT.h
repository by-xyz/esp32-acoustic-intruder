#pragma once
#include <WiFi.h>
#include <mqtt_client.h>
#include <esp_crt_bundle.h>
#include <esp_random.h>
#include "Secrets.h"

// Transport MQTT berjalan di task ESP-IDF. Callback tidak pernah mengakses SD atau pin.
namespace tempolong {
constexpr char statusTopic[] = "tempolong/" DEVICE_ID "/status";
constexpr char eventTopic[]  = "tempolong/" DEVICE_ID "/event";
constexpr char cmdTopic[]    = "tempolong/" DEVICE_ID "/cmd";
esp_mqtt_client_handle_t client = nullptr;
std::atomic<bool> online{false};
struct Command { uint32_t issued; char action[16]; };
QueueHandle_t commands = nullptr;
uint32_t boot, sequence = 0;
char clientName[24];

void onMQTT(void *, esp_event_base_t, int32_t id, void *arg) {
  auto e = static_cast<esp_mqtt_event_handle_t>(arg);
  if (id == MQTT_EVENT_CONNECTED) {
    esp_mqtt_client_subscribe(client, cmdTopic, 1);
    Serial.println("TEMPOLONG: broker tersambung");
  } else if (id == MQTT_EVENT_SUBSCRIBED) {
    online = true;
  } else if (id == MQTT_EVENT_DISCONNECTED) {
    online = false;
  } else if (id == MQTT_EVENT_ERROR) {
    Serial.println("TEMPOLONG: koneksi MQTT gagal. Periksa alamat, TLS, broker dan akun.");
  } else if (id == MQTT_EVENT_DATA) {
    if (e->retain || !e->topic || e->topic_len != sizeof(cmdTopic)-1 ||
        memcmp(e->topic, cmdTopic, e->topic_len) || e->data_len != e->total_data_len ||
        e->data_len <= 0 || e->data_len >= 64) return;
    char raw[64] = {};
    memcpy(raw, e->data, e->data_len);
    // Abaikan perintah lama, termasuk yang terkirim sebelum ESP32 di-reset.
    unsigned long session, issued;
    Command c = {};
    char extra;
    if (sscanf(raw, "%lu:%lu:%15[A-Z_]%c", &session, &issued, c.action, &extra) != 3 ||
        session != boot || uint32_t(millis() - issued) > 10000) return;
    c.issued = issued;
    xQueueSend(commands, &c, 0);
  }
}

void start() {
  commands = xQueueCreate(6, sizeof(Command));
  if (!commands) return;
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  if (MQTT_TLS) configTime(0, 0, "pool.ntp.org", "time.google.com");
  boot = esp_random();
  snprintf(clientName, sizeof(clientName), "tmp-esp-%08lx", (unsigned long)boot);
  esp_mqtt_client_config_t conf = {};
  conf.broker.address.hostname = MQTT_HOST;
  conf.broker.address.port = MQTT_PORT;
  conf.broker.address.transport = MQTT_TLS ? MQTT_TRANSPORT_OVER_SSL : MQTT_TRANSPORT_OVER_TCP;
  if (MQTT_TLS) conf.broker.verification.crt_bundle_attach = esp_crt_bundle_attach;
  conf.credentials.client_id = clientName;
  conf.credentials.username = MQTT_USER;
  conf.credentials.authentication.password = MQTT_PASS;
  conf.session.keepalive = 15;
  conf.session.last_will.topic = statusTopic;
  conf.session.last_will.msg = "{\"state\":\"OFFLINE\"}";
  conf.session.last_will.qos = 1;
  conf.network.reconnect_timeout_ms = 4000;
  conf.outbox.limit = 8192;
  client = esp_mqtt_client_init(&conf);
  if (!client || esp_mqtt_client_register_event(client, MQTT_EVENT_ANY, onMQTT, nullptr) != ESP_OK ||
      esp_mqtt_client_start(client) != ESP_OK) Serial.println("TEMPOLONG: MQTT gagal dimulai");
}

void event(const char *kind, float ratio, float threshold) {
  if (!online.load()) return; // Log lokal tetap diproses jika koneksi terputus.
  char data[220];
  snprintf(data, sizeof(data),
    R"({"id":"%lu-%lu","type":"%s","ratio":%.4f,"eta":%.4f,"ms":%lu})",
    (unsigned long)boot, (unsigned long)++sequence, kind, ratio, threshold, (unsigned long)millis());
  if (esp_mqtt_client_enqueue(client, eventTopic, data, 0, 1, 0, true) < 0)
    Serial.println("TEMPOLONG: event gagal masuk antrean MQTT");
}
void status(const char *state, bool armed, bool alarm, bool sd, uint32_t progress,
            float ratio, float threshold, uint32_t lost) {
  if (!online.load()) return;
  char data[320];
  snprintf(data, sizeof(data),
    R"({"boot":%lu,"ms":%lu,"state":"%s","armed":%d,"alarm":%d,"sd":%d,"progress":%lu,"ratio":%.4f,"eta":%.4f,"rssi":%d,"lost":%lu})",
    (unsigned long)boot, (unsigned long)millis(), state, armed, alarm, sd, (unsigned long)progress,
    ratio, threshold, WiFi.RSSI(), (unsigned long)lost);
  esp_mqtt_client_enqueue(client, statusTopic, data, 0, 0, 0, true);
}
} // namespace tempolong

