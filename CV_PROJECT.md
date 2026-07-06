# CV / Portfolio Notes

## Tên project gợi ý

ESP32 Smart Water Quality Controller - hệ thống IoT giám sát và điều khiển chất lượng nước theo thời gian thực.

## Mô tả ngắn cho CV tiếng Việt

Xây dựng hệ thống IoT dùng ESP32 để giám sát mực nước và pH, tự động điều khiển bơm cấp/xả bằng state machine, hiển thị LCD tại thiết bị và đồng bộ dữ liệu lên Blynk Cloud qua MQTT TLS. Triển khai Wi-Fi provisioning, manual override từ xa, telemetry trạng thái/cảnh báo và cơ chế fail-safe chống lỗi cảm biến hoặc bật đồng thời hai bơm.

## Bullet CV tiếng Việt

- Phát triển firmware ESP-IDF cho ESP32 tích hợp HC-SR04, PH-4502C, LCD I2C, relay bơm và Blynk Cloud MQTT TLS.
- Thiết kế state machine điều khiển bơm tự động theo mực nước, pH và hysteresis, có chế độ manual override từ dashboard.
- Xây dựng Wi-Fi provisioning portal bằng SoftAP + HTTP server, lưu credentials trong NVS và hỗ trợ reset cấu hình bằng nút BOOT.
- Tối ưu độ ổn định bằng median filter cho cảm biến siêu âm, averaging ADC cho cảm biến pH, kiểm tra miền giá trị hợp lệ và fail-safe khi sensor lỗi.
- Bổ sung telemetry vận hành gồm `Status`, `Alarm`, `UptimeSec`, trạng thái bơm và mode để phục vụ giám sát, debug và demo sản phẩm.

## English version

Built an ESP32-based smart water quality controller that monitors water level and pH, drives fill/drain pumps through a state-machine control loop, displays local status on an I2C LCD, and syncs telemetry/control commands with Blynk Cloud over MQTT TLS. Implemented Wi-Fi provisioning, remote manual override, sensor filtering, alarm telemetry, uptime reporting, and fail-safe pump interlocks.

## Resume bullets in English

- Developed ESP-IDF firmware for an ESP32 IoT water controller integrating HC-SR04, PH-4502C, I2C LCD, relay pumps, Wi-Fi provisioning and Blynk MQTT TLS.
- Designed an automatic pump-control state machine with pH/level thresholds, hysteresis and remote manual override from a cloud dashboard.
- Implemented SoftAP HTTP provisioning with NVS credential storage and BOOT-button reset for field setup without reflashing firmware.
- Improved reliability with median filtering, ADC averaging, pH validity checks, sensor-failure alarms and fail-safe relay shutdown.
- Published structured telemetry including water level, pH, pump states, mode, alarm status and uptime for monitoring and debugging.

## Cách nói khi phỏng vấn

Điểm đáng kể nhất của project không chỉ là đọc cảm biến và bật relay, mà là biến nó thành một hệ thống nhúng có vận hành thực tế: có provisioning, cloud telemetry, manual override, state machine, lọc nhiễu sensor và fail-safe. Nếu được hỏi trade-off, có thể nói hysteresis giúp tránh relay bật/tắt liên tục, còn pump interlock giảm rủi ro khi dashboard gửi lệnh sai hoặc sensor đọc bất thường.
