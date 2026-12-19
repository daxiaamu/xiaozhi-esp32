# NiceMCU-S3-2.8IPS

本目录提供 NiceMCU-S3-2.8IPS 开发板的板级适配

## 已适配硬件

- XH-S3E ESP32-S3 N16R8 模组，16 MB Flash、8 MB Octal PSRAM
- 2.8 英寸 320×240 IPS 屏，ST7789 SPI 驱动
- 电容触摸屏，实机识别为 CST816D（I2C 地址 `0x15`，芯片 ID `0xB6`），同时保留对手册所列 FT6336 系列（`0x38`）的探测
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
| 触摸屏 SDA / SCL / INT | 17 / 18 / 8 |
| BOOT 按键 | 0 |
| WS2812 数据 | 42 |

## 互动功能

- 21 种 Otto 动态双眼表情，跟随聊天情绪自动切换。首次运行启用黑色主题。
- 轻点、双击、连续点击分别触发开心、害羞和不耐烦的表情。
- 抚摸屏幕时双眼会随手指移动。松手后发送动作文本，由小智智能体自然回应。
- 待机时长按约 0.85 秒进入对话。监听及讲话中仍可交互，待当前语音播放结束后触发新的回复。
- 触摸对话间隔至少 5 秒，连续操作会合并成最近一次手势。未连接 Wi-Fi 时使用本地中文语音反馈。
- 设备端 MCP 工具 `self.touch.get_status` 提供真实的触摸状态、最近手势、时间和坐标，供智能体查询。

动态双眼资源由已有的 Otto GIF 依赖组件提供，编译时由资产构建脚本打包进 `assets` 分区。

## 编译

使用 ESP-IDF v6.0.2，在已加载 ESP-IDF 环境的终端中运行：

```sh
python3 scripts/build.py nicemcu-s3-2.8ips --name nicemcu-s3-2.8ips
```

Windows 下可使用同样的 `python scripts/build.py` 命令。

初次烧录时，将串口替换为实际设备串口，通过 `idf.py -p COMx flash` 写入应用和动态双眼资源。已经安装相同分区表和动态双眼资源的设备可通过 `idf.py -p COMx app-flash` 只更新应用。
