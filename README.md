# LED PingPong dan melodi STM32F401CCU6

Target utama proyek ini adalah **STM32F401CCU6** (Cortex-M4). `main.c` memakai logika lengkap dari proyek Wokwi dengan register GPIO, ADC, dan timer untuk F401. Program mulai dari LED 1 dan berjalan satu arah. Di mode normal, potensiometer mengatur jeda antarlangkah dari **100 hingga 1000 ms** dan duty cycle LED secara linear dari **2% hingga 100%**. OLED 128×64 menampilkan duty cycle, jeda, dan status mode.

| Komponen | Pin | Fungsi |
| --- | --- | --- |
| LED 1–8 | PA1–PA8 | LED aktif-tinggi |
| Tombol 1 | PB0 | Mulai ulang dari LED 1 di mode normal |
| Tombol 2 | PB1 | Semua LED menyala selama 5 detik |
| Tombol 3 | PB10 | Mainkan Do–Re–Mi–Fa–Sol–La–Si–Do |
| Tombol 4 | PB15 | Mainkan cuplikan lagu HIVI! |
| Buzzer piezo pasif | PB6 | Nada melalui TIM4 CH1 pada AF2 |
| Kaki tengah potensiometer | PA0 | Pengatur laju dan kecerahan LED |
| OLED SCL | PA10 | Clock I²C |
| OLED SDA | PA11 | Data I²C |

Sambungkan tiap LED melalui resistor pembatas arus dan tiap tombol ke GND saat ditekan. Sambungkan kaki luar potensiometer ke 3,3 V dan GND. PB6 menggerakkan piezo pasif atau masukan sinyal modul buzzer pasif. Untuk modul tiga pin, gunakan catu yang sesuai spesifikasi modul, satukan GND dengan board, dan pastikan masukan sinyal menerima logika 3,3 V.

## Build dan flash

Dengan STM32F401 dan ST-LINK tersambung melalui SWD, jalankan dari folder proyek:

```sh
make flash
```

Target ini membangun `Debug/LED_PingPong_F401.elf` dan `Debug/LED_PingPong_F401.bin`, memeriksa Device ID STM32F401 melalui ST-LINK, lalu mengunggah, memverifikasi, dan me-restart firmware. Untuk build saja, jalankan `make`. Alamat pemuatan BIN adalah `0x08000000`.

Pemetaan PB6 mengikuti [datasheet STM32F401CC dari ST](https://www.st.com/resource/en/datasheet/stm32f401cc.pdf).

## STM32CubeMonitor

1. Pasang firmware F401 dengan `make flash`. Gunakan ELF dari build yang sama, `Debug/LED_PingPong_F401.elf`, untuk memantau alamat variabelnya.
2. Buka STM32CubeMonitor dan impor `cubemonitor-led-pingpong-flow.json` sebagai flow baru melalui menu **Import**.
3. Pilih probe pada **ST-LINK In** dan **ST-LINK Out**. Di konfigurasi variabel **LED PingPong F401**, pilih ELF dari langkah 1 dan perbarui alamat simbol.
4. Klik **Deploy**, buka dashboard **LED PingPong F401**, lalu klik **START Acquisition**.

Grafik menampilkan ADC potensiometer, PWM dalam permil (1000 = 100%), jeda LED, status koneksi OLED (1 = respons I²C diterima), dan jumlah frame OLED yang selesai dikirim. Penghitung frame bertambah selama tampilan terus diperbarui. Jika alamat variabel berubah setelah build ulang, muat ulang ELF pada node **LED PingPong F401** sebelum memulai akuisisi.

## Cuplikan lagu HIVI!

Tekan **PB15** untuk memainkan 11 birama verse dan 6 birama reff dari tabel pengguna. Cuplikan berdurasi **40,8 detik** pada **100 BPM**. Firmware menyelesaikan mode khusus dahulu sebelum menerima tekanan tombol baru. **PB10** memainkan tangga nada dalam firmware yang sama. [Proyek Wokwi](https://wokwi.com/projects/482363435479400449)

`make flash-melody-test` juga memasang firmware utama. Jika ada cadangan lokal `Backups/DoReMi/LED_PingPong_F401.elf`, `make flash-do-re-mi-backup` memasang kembali firmware Do–Re–Mi dari cadangan tersebut.

## Build lain

Kode pingpong F401 sebelum fitur melodi ada di `main_f401.c` dan bisa dipasang dengan `make flash-f401-legacy`.

Versi melodi untuk STM32F103C8 ada di `main_f103.c`. Gunakan `make f103` untuk build dan `make flash-f103` untuk mengunggah ke STM32F103. Dependensinya tersimpan bersama lisensi masing-masing di `Drivers/CMSIS`. [CMSIS STM32F1 v4.3.5 dari ST](https://github.com/STMicroelectronics/cmsis-device-f1/tree/v4.3.5) · [CMSIS-Core 5.9.0 dari Arm](https://github.com/ARM-software/CMSIS_5/tree/5.9.0)

`make adc-probe` menghasilkan `Debug/ADC_PA0_Probe.elf` dan `Debug/ADC_PA0_Probe.bin` untuk STM32F401. Program uji menyalin `ADC1->DR` ke `adc_dr_raw` segera setelah EOC dan memperbarui `adc_sample_count` tanpa PWM atau tombol. Gunakan `make flash-adc-probe` untuk memasangnya dan `make flash` untuk memasang kembali firmware utama.
