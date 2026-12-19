#pragma once
#include <math.h>
#include <stdint.h>
#include "Config.h"

// Perhitungan STA/LTA pada 20.000 sampel per detik:
// 1. Bias DC diperbarui: dc_baru = dc_lama + 0,001 * (raw - dc_lama).
//    Energi tiap sampel = (raw - dc_baru)^2.
// 2. STA = jumlah energi 860 sampel terbaru / 860 (43 ms).
//    LTA = jumlah energi 4.300 sampel sebelum jendela STA / 4.300 (215 ms).
// 3. Rasio = max(STA, 0) / max(LTA, 1), dihitung setiap 60 sampel (3 ms).
//    Contoh: STA = 600 dan LTA = 60 menghasilkan rasio 10.
// 4. Jika eta = 7,75, rasio 10 dihitung sebagai satu evaluasi positif.
//    Deteksi mensyaratkan 10 evaluasi positif berturut-turut saat monitoring aktif.
class Detector {
 public:
  // Kosongkan riwayat energi, posisi buffer, penghitung, dan estimasi bias mikrofon.
  void reset() {
    for (float &x : energy_) x = 0;
    pos_ = count_ = step_ = positive_ = 0;
    sta_ = lta_ = 0;
    dc_ = 0;
    dcReady_ = false;
  }
  // Masukkan sampel ADC. Hasil true berarti rasio baru tersedia untuk dievaluasi.
  bool push(uint16_t raw, float &ratio) {
    // Perkirakan bias DC secara bertahap, lalu kuadratkan sinyal yang sudah dikurangi bias.
    if (!dcReady_) { dc_ = raw; dcReady_ = true; }
    dc_ += 0.001f * (float(raw) - dc_);
    const float ac = float(raw) - dc_;
    const float e = ac * ac;
    // pos_: data tertua LTA. transfer: data tertua STA.
    // Geser satu sampel dari STA ke LTA. Jumlah energi diperbarui tanpa menghitung ulang seluruh jendela.
    const uint32_t transfer = (pos_ + LTA_SAMPLES) % TOTAL;
    const float moved = energy_[transfer];
    lta_ += double(moved) - energy_[pos_];
    sta_ += double(e) - moved;
    energy_[pos_] = e;
    pos_ = (pos_ + 1) % TOTAL;
    if (count_ < TOTAL) ++count_;
    // Evaluasi tiap 60 sampel (3 ms), setelah kedua jendela terisi.
    if (++step_ < STEP_SAMPLES) return false;
    step_ = 0;
    if (count_ < TOTAL) return false;
    // Batasi penyebut minimal 1 agar suara latar yang sangat kecil tidak menyebabkan pembagian dengan nol.
    const double background = fmax(lta_ / LTA_SAMPLES, 1.0);
    ratio = float(fmax(sta_ / STA_SAMPLES, 0.0) / background);
    return true;
  }
  // Hitung evaluasi yang melewati ambang secara berturut-turut. Hitungan kembali ke nol saat syarat gagal.
  bool positive(float ratio, float threshold) {
    positive_ = ratio > threshold ? positive_ + 1 : 0;
    return positive_ >= POSITIVE_COUNT;
  }
 private:
  // Satu buffer melingkar menampung kedua jendela energi.
  static constexpr uint32_t TOTAL = STA_SAMPLES + LTA_SAMPLES;
  float energy_[TOTAL] = {};
  double sta_ = 0, lta_ = 0;
  float dc_ = 0;
  uint32_t pos_ = 0, count_ = 0, step_ = 0, positive_ = 0;
  bool dcReady_ = false;
};

// Histogram rasio untuk estimasi persentil 99.9% noise latar.
// Ini estimasi kuantisasi, bukan jaminan false alarm ruangan sebenarnya.
class Calibration {
 public:
  // Kosongkan semua bin rasio serta penghitung kalibrasi sebelum mengukur latar baru.
  void reset() {
    for (auto &x : bins_) x = 0;
    total_ = clipped_ = 0;
  }
  // Catat rasio latar dalam bin histogram, termasuk hitungan rasio yang mencapai batas histogram.
  void add(float ratio) {
    uint32_t bin = ratio >= RANGE ? BINS - 1 : uint32_t(fmaxf(ratio, 0) * BINS / RANGE);
    if (ratio >= RANGE) ++clipped_;
    ++bins_[bin]; ++total_;
  }
  // Terima hasil hanya bila ada data latar dan jumlah rasio di luar rentang masih dalam batas.
  bool valid() const { return total_ > 0 && clipped_ <= total_ * FALSE_ALARM_TARGET; }
  // Ambil batas atas bin yang mencapai perkiraan persentil 99,9 persen, dengan ambang minimum 1,05.
  float threshold() const {
    const uint32_t target = uint32_t(ceil(double(total_) * (1.0 - FALSE_ALARM_TARGET)));
    uint32_t sum = 0;
    for (uint32_t i = 0; i < BINS; ++i) {
      sum += bins_[i];
      if (sum >= target) return fmaxf(1.05f, (i + 1) * RANGE / BINS);
    }
    return RANGE;
  }
 private:
  static constexpr uint32_t BINS = 4096;
  static constexpr float RANGE = 32.0f;
  uint32_t bins_[BINS] = {}, total_ = 0, clipped_ = 0;
};
