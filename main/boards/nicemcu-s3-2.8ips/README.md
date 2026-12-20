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

## 显示与写字教学

- 语音切换表情、纯海报和黑板模式。海报、黑板及写字教学覆盖普通对话界面。
- 对话超时或主动退出时，古诗、写字和黑板界面自动收起，恢复动态双眼。黑板文字保留，写字演示和排队的教学任务停止。海报模式继续显示当前海报。
- 海报模式内置日落山脉、蓝色星空、海岸日光三张图片。TF 卡使用 FAT32，在根目录建立 `posters` 文件夹，放入 JPEG 图片即可通过语音查看、切换。推荐 320×240 像素的普通 JPEG，单文件不超过 512 KiB。
- 黑板可以写入、追加、擦除和语音上下翻页。显示内容独立于聊天字幕，切换模式保留内容。
- 说“教我写永”“教我写拼音 nǐ hǎo”“教我写字母 A”或“教我写单词 apple”，会打开写字演示。连续收到教学指令时依次播放，保留每次完整的笔顺。可语音暂停、重写、查看下一页。
- 汉字使用 Hanzi Writer Data 2.0.1 / Make Me a Hanzi 的规范笔顺中线数据，覆盖 9,574 个简体和繁体字符，按 Arphic Public License 分发。原许可见 `assets/ARPHICPL.TXT`，转换脚本见 `tools/build_hanzi_strokes.py`。英文字母与拼音使用常见的非连笔手写字形，声调在字母写完后补画。
- 首次升级写字功能时，必须同时更新应用和 `assets` 分区；之后应用更新可以单独烧录。

## 古诗朗读

- 本地朗读期间的临时待机不会收起诗句。读完后保留最后一页，直到切换内容或退出对话。
- 说“背诵早发白帝城”“读第二句”或“带我一句一句跟读静夜思”，智能体通过 `self.education.recite_poem` 播放古诗。屏幕同步显示当前诗句、拼音和进度。跟读模式在句间留约 3 秒供孩子练习。朗读结束后自动恢复聆听，支持连续提问。
- `self.education.list_poems` 分页查询全部、小学必背、初中必背、唐诗或宋词，`self.education.stop_poem` 停止朗读。审校来源版包含 715 篇、10,576 句录音，正文和逐字拼音均导入公开的人工校对注音页面。数据来源见 `tools/poetry/REVIEWED_SOURCE.md`。
- 仓库包含播放器、示例诗库和构建工具。完整审校版的原始页面和朗读音频需在本地准备，详见 [审校版构建说明](tools/poetry/REVIEWED_SOURCE.md)。在 Windows 上可先运行 `python tools/poetry/build_catalog.py OUTPUT_DIRECTORY` 和 `tools/poetry/synthesize.ps1 -OutputDirectory OUTPUT_DIRECTORY -Ffmpeg FFMPEG_PATH` 生成小型示例库。
- 将生成目录中 `public` 的内容部署到局域网 HTTP 静态文件服务器。Home Assistant 可使用 `/config/www/xiaozhi-poetry/`，固件默认访问 `http://homeassistant.local:8123/local/xiaozhi-poetry/`。
- 若设备无法解析该主机名或使用其他服务器，编译前在本板目录新建 `poetry_server.local.h`，填入可达的实际地址并保留末尾斜线。此文件已被 Git 忽略。首次新增配置后请重新编译 `poetry_player.cc`，可用 `idf.py fullclean` 后重新构建。

```cpp
#define NICEMCU_POETRY_BASE_URL "http://your-server.local:8123/local/xiaozhi-poetry/"
```

### 黑板及诗词字库

本地朗读直接从 HA 加载诗句，无法依赖云端随消息补字。此板的 `assets/font_noto_sans_common_20_4.bin` 在打包时覆盖同名常用字库，保留原有字形和字距，并加入 Noto Sans SC 的基本汉字及诗库所需字形。许可见 `assets/NOTO-OFL.txt`。

在本板目录运行 `python tools/build_poetry_font.py PUBLIC目录 --check` 可核对题名、朝代、作者、诗句和拼音。审校版导入脚本也执行此项检查。若新增诗句缺字，安装 Pillow 10.4 后去掉 `--check` 重新生成，再打包并更新设备的 assets 分区。若源字体本身缺字，生成器会列出缺字并停止。只更新诗库且检查通过时无需重新烧录。

## 编译

使用 ESP-IDF v6.0.2，在已加载 ESP-IDF 环境的终端中运行：

```sh
python3 scripts/build.py nicemcu-s3-2.8ips --name nicemcu-s3-2.8ips
```

Windows 下可使用同样的 `python scripts/build.py` 命令。

初次烧录时，将串口替换为实际设备串口，通过 `idf.py -p COMx flash` 写入应用和动态双眼资源。已经安装相同分区表和动态双眼资源的设备可通过 `idf.py -p COMx app-flash` 只更新应用。
