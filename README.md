# Waveshare ESP32-S3-RLCD-4.2 桌面AI

本项目是适用于 Waveshare ESP32-S3-RLCD-4.2 开发板的完整固件源码，基于[小智 AI（xiaozhi-esp32）](https://github.com/78/xiaozhi-esp32)扩展，集成 AI 语音助手、和风天气、待办/备忘录、番茄钟与白噪音、温湿度/RTC 和电池管理等功能。界面针对 400×300 的 1-bit 反射式 RLCD 重新设计，采用白底黑字、无卡片、单色图标的简洁布局。

- 视频演示：[B站视频 BV1PsfhBCEqA](https://www.bilibili.com/video/BV1PsfhBCEqA)
- 完整板级说明、MCP 工具和故障排查：[main/boards/waveshare-s3-rlcd-4.2/README.md](main/boards/waveshare-s3-rlcd-4.2/README.md)
- 项目版本：`v2.2.2`

![主界面](screenshots/z1a4kx-0.webp)![独立天气看板](screenshots/z1m952-0.webp)![番茄钟页](screenshots/z1pjur-0.webp)

## 功能

### 显示与页面

设备共有三个页面，使用 **USER 键单击**按以下顺序循环：

`主界面 → 独立天气看板 → 番茄钟 → 主界面`

- **主界面**：双行顶栏（时间、日期/星期、WiFi、电池、城市天气、设备温湿度）+ 待办事项 + 底部单行栏。
- **独立天气看板**：当前天气、最多 6 日预报、AQI、湿度、风力、日出/日落、预警和出行建议。
- **番茄钟页**：专注/休息倒计时、进度条、AI 状态卡和白噪音控制。
- 启动、连接、聆听、扫描 WiFi、进入配网模式等状态和通知统一显示在最下方单行栏，不再出现在左上角。
- 1-bit RLCD 不支持彩色 emoji，界面使用单色等价符号和专用图标字体。

### 待办事项与备忘录

- 最多保存和显示 10 条待办；未完成在上，已完成在下，已完成项移到列表末尾。
- 每条待办有复选框：未完成是空方框，已完成在方框内画勾。
- 优先级只在紧急项前显示 `！`、重要项前显示 `★`；普通项不加任何优先级符号，主界面不显示图例。
- 日期显示规则：当天到期的待办不显示日期（有时间的只显示 `HH:MM`）；日期不是今天的跨日待办在行首显示 `YYYY-MM-DD` 和可选时间。
- 到点后自动标记完成：立即显示勾选框、斜体和删除线并移到最后。
- 完成当天保留；次日一次性完成项删除，重复提醒项恢复为未完成继续下一周期。
- 重复提醒使用粗体，末尾标注循环周期/时间，例如 `吃药（每日 08:00）`、`周会（每周五 15:00）`、`打卡（工作日 09:00）`。
- 支持自然语言日期（今天/明天/后天/下周五/2月15日/3天后等）以及 `daily`、`weekly`、`workday` 重复规则。
- 可通过 AI 语音新增、查看、编辑、标记完成、清空备忘；数据保存在 NVS。
- 到点语音播报已取消：提醒时只显示屏幕信息并播放提示音，不会再调用小智语音/TTS，也不会进入聆听状态。

### 天气站

- 使用和风天气 API；首次使用需要申请 API Key 并填写 `secret_config.h`。
- 默认每 30 分钟自动更新实时天气、6 日预报、AQI、预警等数据；失败时保留上次成功数据。
- 未固定城市时按设备出口 IP 自动定位；可通过 AI 固定城市（如“把天气城市设为南通”），固定后会立即刷新界面。
- 固定城市无法解析时本次更新失败并保留旧数据，不回退 IP 定位。
- 主界面显示城市、天气和温度；独立天气看板显示完整预报和环境信息。
- AI 可通过 `self.weather.update`、`self.weather.set_city` 更新或固定天气城市。

### AI 助手与 MCP 工具

- 使用小智 AI 进行语音对话，需要联网并完成小智平台要求的设备激活。
- AI 可调用设备 MCP 工具查询系统信息、控制页面、设置天气、管理番茄钟和待办事项。
- 示例语音指令：“看看我有什么待办”“提醒我明天下午 3 点开会”“把第一条做完了”“开始番茄钟”“看看天气”“把天气城市设为南通”。
- 小智 AI 语音对话本身正常工作；待办到点语音播报已取消（见“待办事项与备忘录”）。

### 番茄钟、白噪音与系统管理

- 番茄钟支持通过语音或 MCP 工具启动、暂停、恢复、停止和查询状态。
- 白噪音 MP3 文件放在 SD 卡 `/sdcard/white-noise/` 目录下。
- 长按 USER 键可在底部单行栏循环显示系统信息：CPU 频率、运行时间、SRAM/PSRAM 使用情况、电池和 WiFi 状态。
- 支持 BluFi/热点配网、NTP 时间同步、RTC 断电保时和电池电量检测。

### 按键

| 按钮 | 操作 | 功能 |
|---|---|---|
| BOOT（GPIO0） | 单击 | 唤醒/停止 AI 对话；启动时单击可进入配网模式 |
| USER（GPIO18） | 单击 | 切换页面：主界面 → 天气看板 → 番茄钟 |
| USER（GPIO18） | 双击 | 重新同步 NTP 时间并刷新屏幕 |
| USER（GPIO18） | 长按 2 秒 | 在底部单行栏显示系统信息 |

## 硬件

| 部件 | 规格 |
|---|---|
| 主控 | ESP32-S3-WROOM-1-N16R8，16MB Flash + 8MB PSRAM，WiFi + Bluetooth 5.0 LE |
| 显示屏 | 400×300 1-bit RLCD，SPI 接口 |
| 温湿度传感器 | SHTC3，I2C |
| RTC | PCF85063，纽扣电池备份 |
| 音频 | ES8311 解码器 + ES7210 编码器 + MAX98357A 功放 |
| 存储 | SD 卡（SDMMC，FAT32），挂载点 `/sdcard` |
| 电源 | 锂电池接口 + USB-C 充电，GPIO4 ADC 电量检测 |
| 按键 | BOOT = GPIO0，USER = GPIO18 |

## 固件下载

- 仓库内打包固件：`bin/v2.2.2_waveshare-s3-rlcd-4.2.zip`（解压后为 `merged-binary.bin`）。
- 运行 GitHub Actions 后，最新构建还会发布到 Releases，并作为 Actions artifact 保留 30 天。

> 打包固件会包含编译时填写的和风天气 API Key。公开仓库中的固件仅供自有设备或测试使用；如需对外分发，请使用自己的 API Key 重新编译。

## 编译方法

首次编译需要 Python 3、Docker（或本机 ESP-IDF v5.5.2）以及联网下载 ESP-IDF 组件。以下两种方式任选一种。

### 方式一：GitHub Actions（推荐）

仓库已配置 `.github/workflows/build-release.yml`，完整源码就在本仓库中，工作流直接构建当前仓库，不再克隆上游仓库。

1. 打开 GitHub 仓库的 **Actions** 页面。
2. 选择 **Build and Release ESP32 Firmware**。
3. 点击 **Run workflow**，填写：
   - `weather_api_key`：和风天气 API Key，必填
   - `weather_api_host`：和风天气 API Host，默认 `devapi.qweather.com`；如果你使用自己的 Host，请按实际填写
4. 运行完成后：
   - 生成的固件位于 GitHub Release，标签为 `YYYY.MM.DD-HHMMSS`；
   - 同时作为 Actions artifact 上传，保留 30 天。

工作流会创建临时的 `secret_config.h`，构建完成后立即删除；API Key 不写入仓库，也不会打印到日志中。当前工作流采用手动触发，天气 Key 通过运行参数传入，因此不需要在仓库中保存密钥。

### 方式二：本机 Docker 编译

```bash
git clone https://github.com/wudingjian/waveshare-s3-rlcd-4.2
cd waveshare-s3-rlcd-4.2

cp ./main/boards/waveshare-s3-rlcd-4.2/secret_config.h.example \
   ./main/boards/waveshare-s3-rlcd-4.2/secret_config.h
```

编辑 `main/boards/waveshare-s3-rlcd-4.2/secret_config.h`，填写：

```c
#define WEATHER_API_KEY     "填写API_KEY"
#define WEATHER_API_HOST    "填写API_HOST"
```

和风天气 API Key 申请地址：<https://dev.qweather.com/>。`TIMEZONE_STRING` 和 `NTP_SERVER` 可按需保留默认值。

编译：

```bash
docker run --rm -it \
  -v "$PWD":/project -w /project \
  espressif/idf:v5.5.2 \
  bash -c "source \$IDF_PATH/export.sh && python scripts/release.py waveshare-s3-rlcd-4.2 --name waveshare-s3-rlcd-4.2"
```

固件输出：

```text
releases/v2.2.2_waveshare-s3-rlcd-4.2.zip
build/merged-binary.bin
```

`scripts/release.py` 会自动执行 `idf.py set-target`、追加板级 sdkconfig 并执行构建和合并。`secret_config.h` 已被 `.gitignore` 忽略，不要提交到仓库。

### 方式三：本机 ESP-IDF 编译

如果本机已安装 ESP-IDF v5.5.2，可在激活环境后执行同样的构建脚本：

```bash
source $IDF_PATH/export.sh
python scripts/release.py waveshare-s3-rlcd-4.2 --name waveshare-s3-rlcd-4.2
```

也可以参考[板级 README 的“编译和烧录”章节](main/boards/waveshare-s3-rlcd-4.2/README.md)使用 `idf.py` 直接编译和烧录。

## 烧录固件

打包固件为 `merged-binary.bin`，烧录地址是 **0x000**。

### Flash Download Tool

使用 **flash_download_tool_3.9.9_R2.exe**：

- ChipType：ESP32-S3
- WorkMode：Develop
- LoadMode：UART
- DoNotChgBin：勾选

安装地址：<https://www.espressif.com.cn/zh-hans/support/download/other-tools>。也可以直接[下载打包好的刷写工具](https://my.feishu.cn/wiki/Zpz4wXBtdimBrLk25WdcXzxcnNS)。

连接 ESP32-S3 开发板的 USB JTAG/serial 到电脑，运行 Flash 下载工具，按截图选择串口和固件路径后开始烧录。

![Flash 下载工具设置](screenshots/ila5a3-0.webp)

![Flash 下载工具烧录](screenshots/ilfdzy-0.webp)

### esptool 命令行

```bash
esptool.py --chip esp32s3 -b 460800 \
  --before default_reset --after hard_reset \
  write_flash 0x0 merged-binary.bin
```

## 项目结构

```text
main/                                 ESP-IDF 固件源码
main/boards/waveshare-s3-rlcd-4.2/    板级代码、界面、MCP 工具和详细文档
scripts/release.py                    自动选择板型、构建并打包固件
partitions/                           分区表
docs/                                 设计与协议文档
bin/                                  已打包固件（含 merged-binary.bin）
screenshots/                          刷写说明截图
.github/workflows/build-release.yml   GitHub Actions 自动构建和发布固件
```

## 相关链接

- [XiaoZhi ESP32 上游项目](https://github.com/78/xiaozhi-esp32)
- [本项目源码](https://github.com/wudingjian/waveshare-s3-rlcd-4.2)
- [Waveshare 官方 Wiki](https://www.waveshare.com/wiki/ESP32-S3-RLCD-4.2)
- [和风天气开发平台](https://dev.qweather.com/)
- [天气看板布局参考 wickenzh/ESP32-S3-RLCD-4.2](https://github.com/wickenzh/ESP32-S3-RLCD-4.2)

## 许可证

MIT License，详见 [LICENSE](LICENSE)。
