# Tempolong

Aplikasi Android untuk memantau perubahan energi suara dari ESP32 dan MAX9814. ESP32 mengambil keputusan deteksi, menjalankan LED dan buzzer, lalu menyimpan metadata ke microSD jika tersedia. Ponsel menampilkan status, mengirim perintah, dan membuat notifikasi Android saat menerima kejadian deteksi. Firmware dan aplikasi ini bisa dipakai tanpa Blynk.

## Persiapan dari ZIP atau GitHub

Pasang Node.js 24, Arduino IDE dengan paket esp32 4.0.0 dan aplikasi [Tempolong.apk](https://github.com/alfifadhilahmad/esp32-acoustic-intruder/raw/main/pengumpulan/Tempolong.apk). Jika menggunakan ZIP kode, unduh APK secara terpisah dari folder pengumpulan. Jalankan launcher di Windows dari folder yang sudah diekstrak. Akses internet diperlukan saat npm pertama kali memasang pustaka.

## Menjalankan di meja praktikum

1. Nyalakan **Mobile hotspot** laptop pada pita 2,4 GHz. Sambungkan HP ke hotspot yang sama dengan ESP32. Gunakan jaringan pribadi.
2. Klik dua kali **Mulai Tempolong.cmd**. Biarkan jendela terbuka selama pengujian. Broker memakai akun terpisah untuk sensor dan ponsel. Sandi ponsel muncul di jendela broker. Jangan perlihatkan jendela tersebut di video. Jika ada permintaan firewall, batasi akses ke jaringan pribadi yang digunakan.
3. Buka **firmware/TempolongESP32/TempolongESP32.ino** di Arduino IDE. Masukkan nama dan sandi hotspot sendiri di **Secrets.h** yang dibuat pada langkah 2. Host bawaan 192.168.137.1, port 1885, ID kamar01. Jika alamat hotspot berbeda, samakan host di **broker/local.private.json**, **Secrets.h**, dan aplikasi, lalu buka ulang broker. Jangan pakai 127.0.0.1 pada HP.
4. Pilih **ESP32 Dev Module**, core Espressif **4.0.0** dan port board. Unggah sekali. Buka Serial Monitor pada **115200 baud**. Amati status wifi=CONNECTED dan mqtt=ONLINE. Diamkan ruangan selama stabilisasi 1 detik dan kalibrasi 100 detik. Setelah boot ulang, ulangi masa tunggu dan aktifkan pemantauan lagi.
5. Pindahkan [Tempolong.apk](https://github.com/alfifadhilahmad/esp32-acoustic-intruder/raw/main/pengumpulan/Tempolong.apk) ke HP Android 8 atau lebih baru, pasang, lalu buka. Ini APK debug untuk pengujian. Ketuk **Hubungkan ESP32**, isi sandi pengguna **ponsel** dari langkah 2, lalu ketuk **Hubungkan**. Izinkan notifikasi. Jangan mengaktifkan TLS pada broker lokal bawaan.
6. Tunggu **Siap**. Ketuk **Mulai pemantauan** dan tunggu status **Memantau**. Tekan Home di HP, lalu coba bunyikan sakelar atau tutup pintu. Jika rasio melampaui ambang sesuai syarat detektor, perangkat memberi alarm dan HP menerima peringatan. Cek tab **Riwayat** dan gunakan **Ekspor CSV** untuk menyimpan kejadian yang diterima HP.

### Jika menggunakan salinan kode di laptop lain

Pasang Node.js 24 dan jalankan **Mulai Tempolong.cmd**. Pada pemakaian pertama, launcher memasang dependensi dari npm jika diperlukan, membuat akun acak di broker/local.private.json, dan membuat firmware/TempolongESP32/Secrets.h jika belum tersedia. Isi Wi-Fi sendiri. Jangan unggah kedua berkas pribadi itu, folder build, atau firmware biner ke GitHub. Jika membuat ulang kredensial, samakan MQTT_PASS dengan nilai sensor pada konfigurasi privat, lalu unggah ulang.

## Tiga pengujian berbeda

| Pengujian | Yang diperiksa | Hasil yang diharapkan |
|---|---|---|
| Ikon lonceng → Tes notifikasi | Izin dan kanal Android | Peringatan uji pada HP, tanpa menyalakan buzzer |
| Tes alarm → Bunyikan | Jalur perintah dan keluaran fisik | LED merah dan buzzer selama 1,5 detik, entri TEST_ALARM, tanpa notifikasi deteksi |
| Pemantauan aktif + bunyi mendadak | Seluruh jalur dari mikrofon | Bila detektor memicu DETECTED, LED, buzzer, log SD jika siap, riwayat dan notifikasi jika terhubung |

Mematikan pemantauan mematikan deteksi. Memutuskan koneksi ponsel hanya menghentikan penerimaan data dan kendali dari HP. Perintah kalibrasi ulang mematikan pemantauan sampai pengguna mengaktifkannya kembali.

## Cara kerja dan batasan

- Grafik merangkum rasio selama 60 detik. Ambang η berasal dari kalibrasi. Detektor membandingkan STA 43 ms dengan LTA 215 ms sebelumnya. Evaluasi dilakukan tiap 3 ms. Alarm memerlukan 10 hasil berturut-turut di atas η. Tampilan satu detik tidak mewakili semua sampel ADC. Riwayat deteksi menyimpan rasio saat keputusan diambil.
- Angka RSSI adalah kekuatan sinyal Wi-Fi ESP32. Jika tidak ada status baru selama 7 detik, data lama disembunyikan dan kendali dinonaktifkan.
- Layanan Android mempertahankan koneksi MQTT selama berjalan. Notifikasi Android dibuat di HP ketika pesan diterima. Layanan memerlukan jaringan, izin notifikasi dan broker yang hidup. Jika HP menghentikan aplikasi, koneksi terputus, atau HP baru saja dihidupkan ulang, buka kembali Tempolong dan hubungkan. Periksa pengaturan baterai dan kanal Alarm akustik jika pemberitahuan tertunda.
- Aplikasi menyimpan hingga 200 kejadian yang diterima per alamat broker, port dan ID perangkat. Kejadian saat ponsel terputus tidak diambil ulang dari microSD. Kolom received_unix_ms menggunakan waktu penerimaan di HP. Kolom uptime_ms dihitung sejak ESP32 menyala. File /events.csv di kartu tetap memakai format lama. Tidak ada rekaman audio yang dikirim.
- Broker bawaan menggunakan MQTT TCP tanpa enkripsi pada satu alamat LAN. Jangan buka port ini ke internet. Port berbeda dari broker UAS. Tidak perlu menyalakan VirtualBox.
- Untuk jaringan berbeda, gunakan broker MQTT dengan sertifikat TLS tepercaya. Set MQTT_TLS menjadi true, MQTT_HOST ke nama domain, MQTT_PORT sesuai broker (biasanya 8883), dan isi akun perangkat. ESP32 perlu sinkronisasi waktu internet. Gunakan host, port dan ID yang sama di HP, aktifkan TLS, masukkan akun ponsel. Broker internet belum disiapkan dalam paket ini.

## Protokol MQTT 3.1.1

| Topik contoh | Penerbit → penerima | Isi |
|---|---|---|
| tempolong/kamar01/status | sensor → ponsel | JSON status perangkat tiap detik dan setelah perintah, QoS 0 |
| tempolong/kamar01/event | sensor → ponsel | JSON dengan id, type, ms, ratio dan eta, QoS 1 |
| tempolong/kamar01/cmd | ponsel → sensor | boot:ms:aksi, QoS 1, tanpa retain |

Aksi yang diterima ialah ARM, DISARM, CALIBRATE, dan TEST. Nilai boot dan ms berasal dari status terbaru ESP32. Firmware mengabaikan perintah yang tersimpan sebagai retained, berbeda sesi atau lebih tua dari 10 detik. Gunakan kebijakan broker yang hanya mengizinkan masing-masing akun menerbitkan dan membaca sesuai tabel.

## Pengembangan

- Buka folder **android** di Android Studio. Sumber Java ada di app/src/main/java/id/tempolong/monitor. Tampilan HTML, CSS, JS, dan ilustrasi SVG dibundel di app/src/main/assets. Tidak ada halaman web eksternal yang dimuat. Gunakan SDK 36 dan JDK Android Studio. Jalankan gradlew.bat :app:assembleDebug dari folder android.
- Untuk menguji broker, dari folder **broker** jalankan npm ci --ignore-scripts lalu node test.mjs. Uji simulator dengan node simulate.mjs pada laptop, host 10.0.2.2 port 1885 di emulator, pengguna ponsel, sandi testPhoneOnly. Simulator hanya mendengarkan di loopback. Ketika Memantau, buat berkas kosong trigger.test di folder broker untuk memicu deteksi simulasi. Hentikan dengan Ctrl+C. Data simulasi tidak boleh dianggap pengukuran alat fisik.
- Referensi Android untuk [layanan perangkat terhubung](https://developer.android.com/develop/background-work/services/fgs/service-types#connected-device) dan [izin notifikasi](https://developer.android.com/develop/ui/views/notifications/notification-permission).
