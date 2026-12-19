# Komponen sumber terbuka

- Android memakai [Eclipse Paho Java 1.2.5](https://repo.maven.apache.org/maven2/org/eclipse/paho/org.eclipse.paho.client.mqttv3/1.2.5/) dari Maven Central. Berlaku lisensi yang disertakan dalam JAR (EPL/EDL). SHA-256 dari paho-1.2.5.jar adalah 59914287adac506a28d5e8172eed262a22605f3df4d426b9d92f41dae2448185.
- Broker menggunakan [Aedes](https://github.com/moscajs/aedes) dengan lisensi MIT. Simulator dan pengujian memakai [MQTT.js](https://github.com/mqttjs/MQTT.js). Versi dan lisensi masing-masing dependensi ada di broker/package-lock.json.
- Firmware menggunakan Arduino-ESP32 dan ESP-MQTT bawaan paket board Espressif. Tidak memerlukan pustaka Blynk.
- Gradle wrapper disertakan untuk Android Studio. UI, ilustrasi rumah, ikon, dan integrasi dibuat untuk Tempolong.
