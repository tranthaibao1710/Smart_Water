# ESP32 Smart Water Quality Controller

Đồ án điều khiển bể nước dùng ESP32, cảm biến siêu âm HC-SR04, cảm biến pH PH-4502C, LCD I2C 16x2, 2 relay bơm xả/cấp và Blynk Cloud qua MQTT TLS.

## Tính năng chính

- Đo mực nước bằng HC-SR04 với bộ lọc median 5 mẫu để giảm nhiễu.
- Đo pH bằng ADC oneshot, lấy trung bình nhiều mẫu và quy đổi bằng hệ số hiệu chuẩn.
- Điều khiển tự động 2 bơm theo ngưỡng mực nước, hysteresis và dải pH an toàn.
- Chế độ manual qua Blynk để bật/tắt bơm từ xa.
- Wi-Fi provisioning: nếu chưa có cấu hình, ESP32 phát AP `ESP32-WATER-SETUP` và mở web portal cấu hình tại `192.168.4.1`.
- Kết nối Blynk Cloud bằng MQTT TLS, publish telemetry và nhận downlink điều khiển.
- LCD 16x2 hiển thị mực nước, pH, chế độ vận hành và trạng thái bơm.
- Fail-safe: tắt bơm khi lỗi cảm biến mực nước, kiểm tra pH hợp lệ, chống bật đồng thời bơm xả và bơm cấp.
- Telemetry mở rộng: `Status`, `Alarm`, `UptimeSec`, `WaterLevel`, `pH`, `PumpDrain`, `PumpFill`, `Mode`.

## Kiến trúc

```mermaid
flowchart LR
    HC[HC-SR04] --> ESP[ESP32 Firmware]
    PH[PH-4502C] --> ESP
    ESP --> LCD[LCD I2C 16x2]
    ESP --> R1[Relay bơm xả]
    ESP --> R2[Relay bơm cấp]
    ESP -->|MQTT TLS| Blynk[Blynk Cloud]
    Phone[Mobile Dashboard] --> Blynk
    Blynk -->|Downlink| ESP
    Web[Wi-Fi Portal] --> ESP
```

## Luồng điều khiển

1. ESP32 khởi động, đọc Wi-Fi credentials trong NVS.
2. Nếu chưa có Wi-Fi, thiết bị phát AP cấu hình; nếu có Wi-Fi, chuyển sang STA mode.
3. Firmware đọc pH và khoảng cách định kỳ mỗi 1 giây.
4. Mực nước được tính từ khoảng cách đã lọc và clamp trong chiều cao bể.
5. Auto mode dùng state machine `IDLE`, `FILLING`, `DRAINING`.
6. Manual mode nhận lệnh từ Blynk nhưng vẫn đi qua pump interlock để tránh bật 2 bơm cùng lúc.
7. Nếu đọc cảm biến lỗi, hệ thống publish alarm và chuyển fail-safe, tắt relay.

## Blynk Datastreams

| Datastream | Hướng | Ý nghĩa |
| --- | --- | --- |
| `WaterLevel` | ESP32 -> Blynk | Mực nước hiện tại, đơn vị cm |
| `pH` | ESP32 -> Blynk | Giá trị pH sau lọc/hiệu chuẩn |
| `PumpDrain` | ESP32 -> Blynk | Trạng thái bơm xả |
| `PumpFill` | ESP32 -> Blynk | Trạng thái bơm cấp |
| `Mode` | ESP32 -> Blynk | `IDLE`, `FILLING`, `DRAINING`, `MANUAL`, `FAILSAFE` |
| `Status` | ESP32 -> Blynk | `OK`, `MANUAL`, `SENSOR_WARN`, `FAILSAFE` |
| `Alarm` | ESP32 -> Blynk | Mã cảnh báo hiện tại |
| `UptimeSec` | ESP32 -> Blynk | Thời gian chạy tính bằng giây |
| `AutoManual` | Blynk -> ESP32 | `0`: Auto, `1`: Manual |
| `ManualDrain` | Blynk -> ESP32 | Lệnh bơm xả trong Manual mode |
| `ManualFill` | Blynk -> ESP32 | Lệnh bơm cấp trong Manual mode |

## Phần cứng tham chiếu

| Thiết bị | GPIO |
| --- | --- |
| HC-SR04 Trig | GPIO32 |
| HC-SR04 Echo | GPIO33 |
| Relay bơm xả | GPIO16 |
| Relay bơm cấp | GPIO17 |
| LCD SDA | GPIO21 |
| LCD SCL | GPIO22 |
| Nút reset Wi-Fi | GPIO0 / BOOT |
| pH ADC | ADC1 CH0 |

## Build

```powershell
idf.py build
```

Flash và monitor:

```powershell
idf.py -p COMx flash monitor
```

## Ghi chú hiệu chuẩn

- `EMPTY_DISTANCE_CM`, `TANK_HEIGHT_CM`, `HIGH_LEVEL_CM`, `LOW_LEVEL_CM` cần chỉnh theo bể thật.
- Các hằng số `PH_VOLTAGE_AT_PH7` và `PH_SLOPE_V_PER_PH` trong `compenent/ph/ph.h` nên được hiệu chuẩn bằng dung dịch pH chuẩn 4.01, 7.00 và 10.01.
- Token Blynk trong `main/iot.c` nên thay bằng token riêng khi demo hoặc đưa repo public.
"# Smart_Water" 
