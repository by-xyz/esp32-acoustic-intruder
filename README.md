# Tempolong

Detektor aktivitas akustik berbasis ESP32 dan MAX9814 dengan aplikasi Android buatan Kelompok 1 Tempolong, IK-2C, Politeknik Negeri Semarang.

[Poster hasil (PDF)](pengumpulan/09%20Poster%20Hasil%20Tempolong.pdf) · [Panduan pemasangan](Tempolong/README.md) · [APK Android 1.0](pengumpulan/Tempolong.apk) · [Seluruh berkas pengumpulan](pengumpulan/README.md)

## Cara kerja

Setelah kalibrasi 100 detik, ESP32 membandingkan energi selama 43 ms terakhir dengan energi 215 ms sebelumnya. Sepuluh rasio berturut-turut di atas ambang dapat memicu alarm saat pemantauan aktif. ESP32 menyalakan LED dan buzzer, menambahkan metadata kejadian ke microSD jika siap dan mengirim pesan ke aplikasi melalui MQTT ketika terhubung. Aplikasi menampilkan grafik, notifikasi dan riwayat yang dapat diekspor ke CSV.

| Bagian | Berkas utama |
| --- | --- |
| Firmware untuk Arduino IDE | [TempolongESP32.ino](Tempolong/firmware/TempolongESP32/TempolongESP32.ino) |
| Android Studio | [Proyek Android](Tempolong/android/), [kode Java](Tempolong/android/app/src/main/java/id/tempolong/monitor/), [antarmuka](Tempolong/android/app/src/main/assets/) |
| MQTT di laptop | [Broker Aedes](Tempolong/broker/) dan [launcher Windows](Tempolong/Mulai%20Tempolong.cmd) |
| Validasi terpisah | [MATLAB dan sketch akuisisi](pengumpulan/Validasi%20MATLAB/) |

## Hasil dan batasan

Pada prototipe awal, penutupan pintu dan sakelar memicu alarm 5/5 kali pada setiap jarak (1 m dan 2 m). Langkah pelan tanpa alas kaki luput di kedua jarak. Dalam lima uji kunci pada rekaman identik, ESP32 dan MATLAB mencapai sampel deteksi pertama yang sama. Pengamatan aplikasi versi MQTT menunjukkan notifikasi pada rasio 6,99 dan ambang 2,45. Waktu tunda jaringan belum diukur.

Gunakan broker bawaan hanya di jaringan lokal pribadi. Simpan sandi di perangkat masing-masing. Berkas konfigurasi privat dan rekaman audio mentah tidak disertakan.

## Rangkaian dan rujukan

| Komponen | Pin komponen | ESP32 |
|---|---|---|
| MAX9814 | VCC, GND, OUT, GAIN | 3V3, GND, D34, 3V3 |
| MAX9814 | A/R | Tidak dihubungkan |
| MicroSD | VCC | Sesuai spesifikasi modul. Gunakan VIN 5 V hanya untuk modul yang mendukungnya. |
| MicroSD | GND, SCK, MISO, MOSI, CS | GND, D18, D19, D23, D21 |
| LED hijau | Anoda (+) | D22 lewat resistor 330 ohm |
| LED merah | Anoda (+) | D17 lewat resistor 330 ohm |
| Kedua LED | Katoda (-) | GND |
| Modul buzzer aktif LOW | VCC, GND, I/O | 3V3, GND, D16 |


Metode diadaptasi dari [Al-Khalli dkk., Sensors 23(13), 5792 (2023)](https://doi.org/10.3390/s23135792). Implementasi awal dengan Blynk disimpan di [arsip](arsip/esp32-acoustic-intruder/). Gunakan folder Tempolong untuk versi Android dan MQTT.
