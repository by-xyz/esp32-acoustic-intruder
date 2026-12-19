// Arduino IDE: ESP32 Dev Module, esp32 by Espressif Systems 4.0.0.
#include "Config.h"

#include <Arduino.h>
#include <SPI.h>
#include <SD.h>
#include <atomic>
#include "esp_adc/adc_continuous.h"
#include "soc/soc_caps.h"
#include "Detector.h"
#include "TempolongMQTT.h"

// Urutan status perangkat: stabilisasi awal, kalibrasi latar, siap, atau gangguan.
// Status READY dapat berlaku saat monitoring mati maupun aktif. Variabel armed membedakannya.
enum RunState { SETTLING, CALIBRATING, READY, FAULT };
// Pesan dari task ADC ke loop utama. Isinya hasil deteksi atau ringkasan kondisi mikrofon,
// agar operasi SD dan MQTT ditangani terpisah dari pengambilan sampel.
struct Message {
  uint8_t type;
  float ratio, threshold;
  uint32_t progress, clips, rawMin, rawMax, rawMean;
};
enum MessageType { TELEMETRY, CALIBRATED, DETECTED, ADC_FAILED };
QueueHandle_t messages;
adc_continuous_handle_t adcHandle = nullptr;
// Variabel atomik ini dipakai bersama oleh task ADC dan loop utama.
std::atomic<int> state{SETTLING};
std::atomic<bool> armed{false}, recalibrate{false};
std::atomic<uint32_t> muteUntil{0}, lostMessages{0};
// Eta adalah ambang rasio STA/LTA hasil kalibrasi. Kolom threshold pada CSV menyimpan nilai ini.
std::atomic<float> eta{0};
std::atomic<uint32_t> calibrationPercent{0};
std::atomic<uint32_t> diagnosticMin{0}, diagnosticMax{0}, diagnosticMean{0};
bool sdOK = false, alarmActive = false;
bool buzzerReady = false, buzzerOutputOn = false;
bool acquisitionReady = false;
File logReader;
uint32_t logBytesRemaining = 0;
uint32_t alarmStarted = 0, lastReconnect = 0;
float latestRatio = 0;
// Mengatur keluaran buzzer aktif LOW melalui PWM dan menghindari penulisan ulang bila statusnya sama.
void setBuzzerOutput(bool on) {
  if (!buzzerReady || on == buzzerOutputOn) return;
  // Pada core ESP32 4.0.0, periode penuh adalah 256 hitungan untuk PWM 8 bit.
  // Duty penuh menahan pin HIGH agar modul aktif LOW diam.
  ledcWrite(PIN_BUZZER, on ? BUZZER_DUTY_OFF / 2 : BUZZER_DUTY_OFF);
  buzzerOutputOn = on;
}
// Mengubah status internal menjadi teks untuk Serial Monitor, log SD, dan dashboard.
const char *stateName(int s) {
  switch(s) {
    case SETTLING: return "SETTLING";
    case CALIBRATING: return "CALIBRATING";
    case READY: return "READY";
    default: return "FAULT";
  }
}
// Mengantrekan pesan tanpa menunggu. Jika antrean penuh, lostMessages mencatat pesan yang terlewat.
void sendMessage(uint8_t type, float ratio, uint32_t progress, uint32_t clips) {
  Message m{type, ratio, eta.load(), progress, clips,
            diagnosticMin.load(), diagnosticMax.load(), diagnosticMean.load()};
  if (xQueueSend(messages, &m, 0) != pdTRUE) ++lostMessages;
}
// Menyiapkan kartu microSD lewat SPI. Header CSV dibuat ketika file kosong.
bool initSD() {
  if (armed.load() || alarmActive || logReader) {
    Serial.println("SD: kirim d dan tunggu pembacaan log selesai sebelum inisialisasi ulang.");
    return false;
  }
  sdOK = false;
  SD.end();
  SPI.begin(PIN_SD_SCK, PIN_SD_MISO, PIN_SD_MOSI, PIN_SD_CS);
  if (!SD.begin(PIN_SD_CS, SPI, 4000000)) {
    Serial.println("SD GAGAL: kartu belum siap, pencatatan SD tidak tersedia");
    return false;
  }
  // APPEND mempertahankan log lama. Header hanya dibuat untuk file kosong.
  File f = SD.open("/events.csv", FILE_APPEND);
  if (!f) {
    Serial.println("SD: gagal membuka events.csv saat inisialisasi");
    SD.end();
    return false;
  }
  bool headerOK = true;
  if (f.size() == 0) {
    headerOK = f.println("uptime_ms,event,state,armed,ratio,threshold") > 0;
  }
  f.close();
  if (!headerOK) {
    Serial.println("SD: gagal menulis header events.csv");
    SD.end();
    return false;
  }
  sdOK = true;
  Serial.println("SD OK: kartu siap, log lama dipertahankan");
  return true;
}
// Menghentikan akses kartu setelah monitoring, alarm, dan pembacaan log selesai.
void ejectSD() {
  if (armed.load() || alarmActive || logReader) {
    Serial.println("SD: kirim d dan tunggu pembacaan log selesai sebelum eject.");
    return;
  }
  SD.end();
  sdOK = false;
  Serial.println("SD EJECT: akses kartu dihentikan. Setelah dipasang kembali, kirim s atau aktifkan Monitoring.");
}
// Menambah satu baris kejadian ke events.csv. Waktu menggunakan millis() sejak ESP32 menyala.
void logSD(const char *event, float ratio) {
  tempolong::event(event, ratio, eta.load());
  if (!sdOK) return;
  File f = SD.open("/events.csv", FILE_APPEND);
  if (!f) { sdOK = false; Serial.println("SD: gagal buka events.csv"); return; }
  const int currentState = state.load();
  const size_t written = f.printf("%lu,%s,%s,%d,%.4f,%.4f\n",
      (unsigned long)millis(), event, stateName(currentState), armed.load(), ratio, eta.load());
  f.close();
  if (!written) { sdOK = false; Serial.println("SD: gagal tulis"); }
}
// Menyiapkan pembacaan CSV ke Serial Monitor ketika perangkat READY dan monitoring dimatikan.
void startLogRead() {
  if (logReader) {
    Serial.println("Pembacaan log masih berjalan.");
    return;
  }
  if (!sdOK) {
    Serial.println("Log tidak tersedia: SD belum siap. Periksa pesan SD saat boot.");
    return;
  }
  if (state.load() != READY || armed.load() || alarmActive) {
    Serial.println("Tunggu READY, kirim d untuk disarm, lalu kirim l untuk membaca log.");
    return;
  }
  logReader = SD.open("/events.csv", FILE_READ);
  if (!logReader) {
    Serial.println("Gagal membaca /events.csv.");
    return;
  }
  // Batasi pada isi saat dibuka; log tidak dihapus atau diubah.
  logBytesRemaining = logReader.size();
  Serial.println("\n=== MULAI /events.csv ===");
}
// Mengirim potongan CSV sesuai ruang yang tersedia pada buffer Serial.
void serviceLogRead() {
  if (!logReader) return;
  if (logBytesRemaining == 0) {
    logReader.close();
    Serial.println("\n=== SELESAI /events.csv ===");
    return;
  }
  // Kirim sedikit per loop agar antrean sampling tetap diproses.
  const int space = Serial.availableForWrite();
  if (space <= 0) return;
  uint8_t buffer[64];
  size_t count = sizeof(buffer);
  if (count > size_t(space)) count = size_t(space);
  if (count > logBytesRemaining) count = logBytesRemaining;
  const int readCount = logReader.read(buffer, count);
  if (readCount <= 0) {
    logReader.close();
    logBytesRemaining = 0;
    Serial.println("\nPembacaan log berhenti sebelum akhir file.");
    return;
  }
  Serial.write(buffer, size_t(readCount));
  logBytesRemaining -= uint32_t(readCount);
}
// Mengaktifkan monitoring bila perangkat sudah READY. Saat dinonaktifkan, alarm lokal ikut dimatikan.
void setArmed(bool enabled) {
  if (enabled && logReader) {
    Serial.println("Tunggu pembacaan log selesai sebelum arm.");
    return;
  }
  if (enabled && (state.load() != READY || recalibrate.load())) {
    Serial.println("Belum READY. Tunggu kalibrasi / tekan c jika FAULT.");
    return;
  }
  if (enabled && !armed.load()) {
    // Coba kartu yang baru dipasang kembali sebelum mencatat ARM.
    // Deteksi lokal tetap dapat berjalan jika kartu tidak tersedia.
    initSD();
  }
  armed = enabled;
  if (!enabled) {
    setBuzzerOutput(false);
    digitalWrite(PIN_LED_RED, LOW);
    alarmActive = false;
  }
  Serial.println(enabled ? "ARMED: monitoring aktif" : "DISARMED");
  logSD(enabled ? "ARM" : "DISARM", latestRatio);
}
// Mematikan monitoring dan meminta task ADC mengulang pengukuran suara latar.
void requestCalibration() {
  if (!acquisitionReady || logReader || recalibrate.load()) {
    Serial.println("Kalibrasi ditolak: task ADC belum siap, log sedang dibaca, atau permintaan masih diproses.");
    return;
  }
  if (state.load() == SETTLING || state.load() == CALIBRATING) {
    Serial.println("Kalibrasi masih berjalan. Tunggu sampai selesai.");
    return;
  }
  setArmed(false);
  calibrationPercent = 0;
  // Blokir arm dan tes alarm segera, sebelum task ADC memproses permintaan.
  state = SETTLING;
  recalibrate = true;
  Serial.println("Kalibrasi ulang diminta. Diamkan ruangan sampai READY.");
}
void beginAlarm();
// Menguji LED dan buzzer secara manual. Jalur ini mencatat TEST_ALARM di kartu jika tersedia.
void requestAlarmTest() {
  if (state.load() != READY || recalibrate.load() || alarmActive) {
    Serial.println("Tes alarm ditolak: tunggu READY dan alarm sebelumnya selesai.");
    return;
  }
  beginAlarm();
  logSD("TEST_ALARM", latestRatio);
  Serial.println("Tes alarm lokal: bukan event deteksi, tidak mengirim notifikasi intruder.");
}


// Mengatur ADC1 GPIO34 agar membaca MAX9814 pada 20 kHz dan menampung data secara kontinu.
bool startADC() {
  adc_continuous_handle_cfg_t handleCfg = {};
  handleCfg.max_store_buf_size = 32768;
  handleCfg.conv_frame_size = 1024;
  if (adc_continuous_new_handle(&handleCfg, &adcHandle) != ESP_OK) return false;
  adc_digi_pattern_config_t pattern = {};
  pattern.atten = ADC_ATTEN_DB_12;
  pattern.channel = ADC_CHANNEL_6; // GPIO34 / ADC1_CH6
  pattern.unit = ADC_UNIT_1;
  pattern.bit_width = SOC_ADC_DIGI_MAX_BITWIDTH;
  adc_continuous_config_t cfg = {};
  cfg.sample_freq_hz = SAMPLE_HZ;
  cfg.conv_mode = ADC_CONV_SINGLE_UNIT_1;
  cfg.format = ADC_DIGI_OUTPUT_FORMAT_TYPE1;
  cfg.pattern_num = 1;
  cfg.adc_pattern = &pattern;
  return adc_continuous_config(adcHandle, &cfg) == ESP_OK &&
         adc_continuous_start(adcHandle) == ESP_OK;
}

// Membaca blok sampel, mengkalibrasi ambang, dan mengevaluasi STA/LTA saat READY.
void acquisitionTask(void *) {
  static Detector detector;
  static Calibration calibration;
  alignas(4) uint8_t buffer[1024];
  uint32_t samples = 0, telemetrySamples = 0, clips = 0;
  uint32_t rawMin = 4095, rawMax = 0, rawSum = 0, badSeconds = 0;
  uint32_t lastDetection = 0;
  float observedRatio = 0;
  bool hasDetected = false, wasMuted = false;
  detector.reset(); calibration.reset();
  for (;;) {
    if (recalibrate.exchange(false)) {
      // Drain stale data before starting a new background measurement.
      adc_continuous_stop(adcHandle);
      adc_continuous_flush_pool(adcHandle);
      if (adc_continuous_start(adcHandle) != ESP_OK) state = FAULT;
      else state = SETTLING;
      armed = false; samples = telemetrySamples = clips = 0;
      calibrationPercent = 0;
      detector.reset(); calibration.reset();
      eta = 0; hasDetected = false; wasMuted = false;
      observedRatio = 0;
      rawMin = 4095; rawMax = rawSum = badSeconds = 0;
    }
    uint32_t bytes = 0;
    esp_err_t err = adc_continuous_read(adcHandle, buffer, sizeof(buffer), &bytes, 100);
    if (err == ESP_ERR_TIMEOUT) { vTaskDelay(1); continue; }
    if (err != ESP_OK) {
      if (state.exchange(FAULT) != FAULT) sendMessage(ADC_FAILED, 0, 0, 0);
      armed = false;
      vTaskDelay(pdMS_TO_TICKS(10)); continue;
    }
    for (uint32_t i = 0; i + SOC_ADC_DIGI_RESULT_BYTES <= bytes; i += SOC_ADC_DIGI_RESULT_BYTES) {
      auto *data = reinterpret_cast<adc_digi_output_data_t *>(&buffer[i]);
      if (data->type1.channel != ADC_CHANNEL_6) continue;
      const uint16_t raw = data->type1.data;
      const uint32_t now = millis();
      // Lewati sampel selama alarm dan masa redam agar bunyi buzzer tidak memicu deteksi lanjutan.
      const bool muted = int32_t(muteUntil.load() - now) > 0;
      if (muted) { wasMuted = true; continue; }
      if (wasMuted) { detector.reset(); wasMuted = false; }
      // Diagnostics continue even in FAULT, so wiring changes are observable.
      if (raw <= 5 || raw >= 4090) ++clips;
      rawMin = raw < rawMin ? raw : rawMin;
      rawMax = raw > rawMax ? raw : rawMax;
      rawSum += raw;
      if (++telemetrySamples >= SAMPLE_HZ) {
        diagnosticMin = rawMin; diagnosticMax = rawMax;
        diagnosticMean = rawSum / SAMPLE_HZ;
        const bool invalidSignal = clips > SAMPLE_HZ * 9 / 10 || rawMin == rawMax;
        badSeconds = invalidSignal ? badSeconds + 1 : 0;
        if (badSeconds >= 3 && state.exchange(FAULT) != FAULT) {
          armed = false;
          sendMessage(ADC_FAILED, observedRatio, 0, clips);
        }
        sendMessage(TELEMETRY, observedRatio,
          state.load() == CALIBRATING ? samples / SAMPLE_HZ : 0, clips);
        telemetrySamples = clips = rawSum = rawMax = 0; rawMin = 4095;
      }
      if (state.load() == FAULT) continue;
      ++samples;
      float ratio = 0;
      const bool decision = detector.push(raw, ratio);
      if (decision) observedRatio = ratio;
      // Setelah satu detik stabilisasi, mulai menghitung rasio latar dari awal.
      if (state.load() == SETTLING && samples >= SAMPLE_HZ) {
        state = CALIBRATING; samples = 0; detector.reset();
      } else if (state.load() == CALIBRATING) {
        // Kumpulkan rasio latar selama 100 detik dan hitung kemajuan dari jumlah sampel yang diproses.
        calibrationPercent = (samples * 100UL) / (SAMPLE_HZ * CALIBRATION_SECONDS);
        if (decision) calibration.add(ratio);
        if (samples >= SAMPLE_HZ * CALIBRATION_SECONDS) {
          if (!calibration.valid()) {
            calibrationPercent = 0;
            state = FAULT; sendMessage(ADC_FAILED, 0, 100, clips);
          } else {
            eta = calibration.threshold(); state = READY;
            calibrationPercent = 100;
            detector.reset(); sendMessage(CALIBRATED, 0, 100, clips);
          }
        }
      } else if (state.load() == READY && decision) {
        // Periksa 10 evaluasi berturut-turut di atas eta. Cooldown membatasi deteksi berulang.
        const bool positive = detector.positive(armed.load() ? ratio : 0, eta.load());
        if (armed.load() && positive && (!hasDetected || uint32_t(now - lastDetection) >= COOLDOWN_MS)) {
          hasDetected = true; lastDetection = now;
          muteUntil = now + ALARM_MS + SETTLE_MS;
          sendMessage(DETECTED, ratio, 100, clips);
        }
      }
    }
    vTaskDelay(1);
  }
}

// Mulai alarm lokal dan tentukan sampai kapan sampel perlu diabaikan.
void beginAlarm() {
  alarmStarted = millis(); alarmActive = true;
  muteUntil = alarmStarted + ALARM_MS + SETTLE_MS;
  digitalWrite(PIN_LED_RED, HIGH);
  setBuzzerOutput(true);
}
// Menjalankan pola bunyi dan jeda buzzer berdasarkan waktu, tanpa menahan loop dengan delay tambahan.
void updateAlarm() {
  if (!alarmActive) return;
  // Ambil waktu setelah beginAlarm(), termasuk saat perintah t baru diterima.
  const uint32_t elapsed = uint32_t(millis() - alarmStarted);
  if (state.load() == FAULT || elapsed >= ALARM_MS) {
    setBuzzerOutput(false);
    digitalWrite(PIN_LED_RED, LOW);
    alarmActive = false;
    return;
  }
  const bool buzzerOn = (elapsed % BUZZER_PERIOD_MS) < BUZZER_ON_MS;
  setBuzzerOutput(buzzerOn);
}
// Menyiapkan pin, Serial, PWM buzzer, microSD, task ADC, dan konfigurasi koneksi MQTT.
void setup() {
  // Set OFF before configuring output to reduce startup chirp.
  digitalWrite(PIN_BUZZER, HIGH); pinMode(PIN_BUZZER, OUTPUT);
  pinMode(PIN_LED_GREEN, OUTPUT); pinMode(PIN_LED_RED, OUTPUT);
  Serial.begin(115200);
  delay(300);
  buzzerReady = ledcAttach(PIN_BUZZER, BUZZER_TONE_HZ, BUZZER_PWM_BITS);
  if (!buzzerReady) {
    state = FAULT;
    Serial.println("BUZZER PWM GAGAL. Cek board/core, lalu reset.");
    return;
  }
  ledcWrite(PIN_BUZZER, BUZZER_DUTY_OFF);
  Serial.printf("Buzzer: nada %lu Hz, irama 2 bunyi/detik\n",
                (unsigned long)BUZZER_TONE_HZ);
  Serial.println("\nTempolong ESP32 | a arm, d disarm, c calibrate, t test alarm, l baca log SD, s init SD, e eject SD");
  initSD();
  logSD("BOOT", 0);
  messages = xQueueCreate(32, sizeof(Message));
  if (!messages || !startADC()) {
    state = FAULT;
    Serial.println("ADC INIT GAGAL. Cek board/core, lalu reset.");
    return;
  }
  if (xTaskCreatePinnedToCore(acquisitionTask, "AcousticADC", 6144, nullptr, 2, nullptr, 1) != pdPASS) {
    state = FAULT; Serial.println("Gagal membuat task ADC"); return;
  }
  acquisitionReady = true;
  tempolong::start();
  Serial.println("Diamkan ruangan selama settling 1 s + kalibrasi 100 s. Setelah READY, tekan a.");
}
// Menangani perintah pengguna, memperbarui alarm, memproses antrean ADC, dan menjaga koneksi MQTT.
void loop() {
  const uint32_t now = millis();
  // Perintah Serial harus berupa satu huruf. Daftar perintah tampil saat boot.
  if (Serial.available()) {
    switch (Serial.read()) {
      case 's': initSD(); break;
      case 'e': ejectSD(); break;
      case 'l': startLogRead(); break;
      case 'a': setArmed(true); break;
      case 'd': setArmed(false); break;
      case 'c': requestCalibration(); break;
      case 't': requestAlarmTest(); break;
    }
  }
  updateAlarm();
  digitalWrite(PIN_LED_GREEN, state.load() == READY ? (armed.load() ? HIGH : LOW) : ((now / 300) % 2));
  Message m;
  while (messages && xQueueReceive(messages, &m, 0) == pdTRUE) {
    // Tiga keluaran deteksi: alarm lokal, log microSD jika siap, dan event MQTT jika terhubung.
    if (m.type == DETECTED) {
      if (!armed.load() || state.load() != READY) continue;
      beginAlarm();
      Serial.printf("EVENT: aktivitas akustik mencurigakan, ratio %.3f\n", m.ratio);
      logSD("DETECTED", m.ratio);
      latestRatio = m.ratio;
    // Kalibrasi selesai dan nilai eta siap dipakai. Monitoring dapat diaktifkan oleh pengguna.
    } else if (m.type == CALIBRATED) {
      Serial.printf("READY, eta=%.4f. Tekan a untuk monitoring.\n", m.threshold);
      logSD("CALIBRATED", 0);
    // Laporkan gangguan ADC atau kalibrasi dan simpan status FAULT jika kartu tersedia.
    } else if (m.type == ADC_FAILED) {
      Serial.println("FAULT: sinyal mikrofon mentok/datar, ADC kehilangan data, atau kalibrasi tidak valid. Cek rawMin/rawMax, OUT->D34, VCC->3V3, GND. Sesudah diperbaiki tekan c.");
      logSD("FAULT", 0);
    } else {
      // Ringkasan pembacaan ADC untuk Serial. Kirim rasio dan eta ke dashboard.
      latestRatio = m.ratio;
      if (!logReader) Serial.printf("%s arm=%d cal=%lu/%lu ratio=%.3f eta=%.3f clip=%lu rawMin=%lu rawMax=%lu rawMean=%lu lost=%lu\n",
          stateName(state.load()), armed.load(), (unsigned long)m.progress,
          (unsigned long)CALIBRATION_SECONDS, m.ratio, eta.load(),
          (unsigned long)m.clips, (unsigned long)m.rawMin, (unsigned long)m.rawMax,
          (unsigned long)m.rawMean, (unsigned long)lostMessages.load());

    }
  }
  serviceLogRead();
  // Jalankan kontrol di loop utama. Callback MQTT hanya memasukkan perintah ke antrean.
  static uint32_t lastStatus = 0, lastInfo = 0, lastIssued = 0;
  static bool sentAlarm = false;
  bool changed = false;
  tempolong::Command cmd;
  if (tempolong::commands && xQueueReceive(tempolong::commands, &cmd, 0) == pdTRUE &&
      uint32_t(millis() - cmd.issued) <= 10000 && cmd.issued != lastIssued) {
    lastIssued = cmd.issued;
    if (!strcmp(cmd.action, "ARM") && !armed.load()) setArmed(true);
    else if (!strcmp(cmd.action, "DISARM") && armed.load()) setArmed(false);
    else if (!strcmp(cmd.action, "TEST")) requestAlarmTest();
    else if (!strcmp(cmd.action, "CALIBRATE")) requestCalibration();
    changed = true;
  }
  if (changed || sentAlarm != alarmActive || uint32_t(now - lastStatus) >= 1000) {
    lastStatus = now;
    sentAlarm = alarmActive;
    tempolong::status(stateName(state.load()), armed.load(), alarmActive, sdOK,
        calibrationPercent.load(), latestRatio, eta.load(), lostMessages.load());
  }
  if (!logReader && uint32_t(now - lastInfo) >= 5000) {
    lastInfo = now;
    Serial.printf("NET: wifi=%s ip=%s mqtt=%s\n", WiFi.isConnected() ? "CONNECTED":"DISCONNECTED",
      WiFi.localIP().toString().c_str(), tempolong::online.load() ? "ONLINE":"OFFLINE");
  }
  delay(1);
}
