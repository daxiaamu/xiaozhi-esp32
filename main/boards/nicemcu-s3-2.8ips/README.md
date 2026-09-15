# NiceMCU-S3-2.8IPS

本目录提供 NiceMCU-S3-2.8IPS 开发板的板级适配

## 已适配硬件

- XH-S3E ESP32-S3 N16R8 模组，16 MB Flash、8 MB Octal PSRAM
- 2.8 英寸 320×240 IPS 屏，ST7789 SPI 驱动
- ZillTek ZTS6672 数字 I2S 麦克风，使用左声道
- Nsiway NS4168 单声道 I2S 数字功放，使用右声道
- GPIO0 BOOT 按键
- GPIO42 单颗 WS2812 RGB LED
- GPIO45 PWM 屏幕背光

## 引脚定义

| 功能 | GPIO |
| --- | ---: |
| 麦克风 WS / BCLK / DATA / SELECT | 4 / 5 / 6 / 46 |
| 功放 LRCLK / BCLK / SDATA | 16 / 15 / 7 |
| LCD CS / SCK / MOSI / DC | 10 / 12 / 11 / 9 |
| LCD 背光 | 45 |
| BOOT 按键 | 0 |
| WS2812 数据 | 42 |

## 编译

```sh
python3 scripts/build.py nicemcu-s3-2.8ips --name nicemcu-s3-2.8ips
```
