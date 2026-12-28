# 会说话的桌面 AI 助手（番茄钟/备忘录/天气）微雪 ESP32-S3 （waveshare-s3-rlcd-4.2）

本项目是适用于 Waveshare ESP32-S3-RLCD-4.2 开发板的完整固件源码，基于[ZhouhaoJiang/xiaozhi-esp32](https://github.com/ZhouhaoJiang/xiaozhi-esp32)扩展，集成 AI 语音助手、和风天气、待办/备忘录、番茄钟与白噪音、温湿度/RTC 和电池管理等功能。界面针对 400×300 的 1-bit 反射式 RLCD 重新设计，采用白底黑字、无卡片、单色图标的简洁布局。

- 参考视频演示：[B站视频 BV1PsfhBCEqA](https://www.bilibili.com/video/BV1PsfhBCEqA)

![主界面](screenshots/z1a4kx-0.webp)
## 功能

### 显示与页面

设备共有四个页面，使用 **USER 键单击**按以下顺序循环：

`主界面 → 备忘录 → 独立天气看板 → 番茄钟 → 主界面`

- **主界面**：双行顶栏（时间、日期/星期、WiFi、电池、城市天气、设备温湿度）+ 待办事项 + 底部单行栏。
- **备忘录页**：只读显示最新 3 条非公开纯文本备忘，不显示“公开”条目；每条独立放在虚线框内，框间留空行，优先完整显示最新一条，并用屏幕剩余空间依次显示后续条目，内容超过一屏时可按页查看。每 10 分钟刷新，需要在设备配网页配置 Memos 访问令牌；在备忘录页双击 USER 可立即强制刷新。
- **独立天气看板**：当前天气、最多 6 日预报、AQI、湿度、风力、日出/日落、预警、出行建议和穿衣建议。
- **番茄钟页**：专注/休息倒计时、进度条、AI 状态卡和白噪音控制。
- 启动、连接、聆听、扫描 WiFi、进入配网模式等状态和通知统一显示在最下方单行栏，不再出现在左上角。
- 1-bit RLCD 不支持彩色 emoji，界面使用单色等价符号和专用图标字体。
![主界面：编号 Memos 已自动拆分为待办](screenshots/nacrsb-0.webp)

### 待办事项与备忘录

- 最多保存和显示 10 条待办；未完成在上，已完成在下，已完成项移到列表末尾。
- 每条待办有复选框：未完成是空方框，已完成在方框内画勾。
- 优先级只在紧急项前显示 `！`、重要项前显示 `★`；普通项不加任何优先级符号，主界面不显示图例。
- 日期显示规则：当天到期的待办不显示日期（有时间的只显示 `HH:MM`）；日期不是今天的跨日待办在行首显示 `YYYY-MM-DD` 和可选时间。
- 待办始终单行显示。未完成且没有超出存储上限的正文，超过行宽时在固定行内以约 20 像素/秒横向循环滚动；**已完成项和因 1024 字节上限被截断的自动项保持静态，不滚动**。只有待办内容实际变化或被操作/跨日/提醒更新时才重建滚动，普通页面刷新、每分钟计时以及开机约 3 秒后的首次后台刷新都不会把长文本拉回开头。为降低功耗，LVGL 界面刷新间隔调整为 100ms（10 次/秒），且循环滚动只在主界面可见时运行，切到 Memos、天气看板或番茄钟后立即停止；持续滚动仍会比完全静态页面多耗一些电。Memos 多行正文会先把换行和连续空白压缩为空格再进入待办；每条自动正文最多保留 1024 字节（约 340 个汉字），超出部分以 `…` 收尾以保护 NVS 容量。
- 到点后自动标记完成：立即显示勾选框、斜体和删除线并移到最后。
- 完成当天保留；次日一次性完成项删除，重复提醒项恢复为未完成继续下一周期。
- 重复提醒使用粗体，末尾标注循环周期/时间，例如 `吃药（每日 08:00）`、`周会（每周五 15:00）`、`打卡（工作日 09:00）`。
- 支持自然语言日期（今天/明天/后天/下周五/2月15日/3天后等）以及 `daily`、`weekly`、`workday` 重复规则。
- 可通过 AI 语音新增、查看、编辑、标记完成、清空备忘；数据保存在 NVS。
- 到点提醒时只显示屏幕信息并播放提示音。
![主界面：编号待办中的 19:00 时间要求](screenshots/nalyzk-0.webp)
### 远端 Memos 备忘录

- 后台通过 Memos API 的 `GET /api/memos` 只读获取最近 5 条，按创建时间倒序；其中 `visibility` 为 `PUBLIC`（或 `VISIBILITY_PUBLIC`）的公开条目会在进入缓存前过滤。页面最多显示过滤后的最近 3 条非公开信息，`PRIVATE`、`PROTECTED` 等非公开条目仍可显示。
- 仅显示纯文本：移除 Markdown 标记、图片、附件和 emoji，保留文字换行。Memos 页面本身仍按多行显示和分页，不合并成一行；只有同步到待办时才压缩单行。最新一条优先自动换行并完整显示，屏幕放不下的内容会按页继续；还有空间时按时间顺序显示后续条目。右上角显示页数，USER 键单击翻到下一页，最后一页后再进入下一屏幕。
- 每条备忘的时间行只显示 `YYYY-MM-DD HH:MM`，不加“发布于”前缀；时间取自 Memos 的 `createTime`（不是更新时间），固定按北京时间 UTC+8 显示。时间行和正文在同一个虚线框内，并一起换行或分页。
- 每条备忘由独立的黑色虚线框包围，相邻信息框之间保留一个空行；分页时框与正文一起滚动。顶栏的 `更新于 HH:MM` 表示最近一次成功刷新的时间，同样固定按北京时间显示；它同时用单调运行时间计算距该次刷新的间隔，因此 NTP 校准系统时钟后会自动修正，不能把首次刷新留在错误时区。
- 分页按字体行高对齐，只会在完整行之间换页，不会把一行字切成两半；卡片高度也补齐为行高的整数倍。
- 启动联网且设备空闲后先拉取一次，之后每 10 分钟刷新；设备正在对话时延后，不打断语音。
- 在备忘录页双击 USER 会立即强制刷新 Memos，不等待 10 分钟间隔；刷新仍会等待 WiFi 连接和设备空闲，以免打断语音。BOOT 单击的 AI 唤醒/停止功能保持不变。
- 后续刷新对未被过滤的非公开条目检测新增，发现时播放提示音，并在底部单行 AI 提示栏显示 `Memos 新增了 N 条备忘录`；首次成功刷新只建立比较基线，不提示。没有新增、仅编辑或删除条目，以及新增的是公开条目，都不播放声音、不修改 AI 提示栏。通知在设备空闲时显示，避免打断对话。
- 每次成功刷新还会把当天（北京时间）新建的非公开 Memos 自动加入主界面待办：默认当天日期、全天无具体时间、重要（`★`）；生成内容中若有明确时间则写入提醒时间 `t`。首次成功刷新也会补齐当天仍可见的条目。自动项以 `memos_id` 关联来源，仅同步自动项，不修改手工待办；来源正文或明确时间变化会同步更新，同时保留本地完成状态、日期和优先级。
- 一条 Memos 含编号序列（如 `1、`、`2.`、`3)` 等连续编号行）时，每个编号行单独生成一条待办并保留编号；所有非编号行按原顺序合并为一条待办，放在编号待办最前面。没有编号序列时（包括普通多行内容）仍整条生成一条待办。Memos 页面仍显示完整多行/分页，不做拆分或单行压缩。
- 每条生成的待办会识别正文中的明确时间，取第一个出现的时间：支持 `HH:MM`（含全角冒号）、`上午/下午/晚上等 + X点`、`X点半`、`X点X分`、`X点前` 等写法，写入待办提醒时间 `t`；到点提醒并自动标记完成。不会把遍数、课次、日期或其他裸数字猜成时间。
- 自动项正文和时间以 Memos 为准：在设备上修改自动项正文或提醒时间，下次成功刷新会恢复为来源；日期、优先级和完成状态仍保留。Memos 自动项在待办日期过后的首次待办刷新中自动删除，次日清理时即使未完成也会移除；手工待办不受影响。来源被确认删除、改为公开或正文为空时也会提前移除。
- 最近 5 条只是抓取窗口，条目暂时滚出窗口不会直接删除对应待办；设备会通过单条详情接口确认真实存在。确认已删除，或来源已改为公开/正文为空时，才移除自动项（包括已完成的自动项）；手工待办始终不动。待办已满 10 条时不会挤掉现有项，未补入的条目可在后续刷新仍有空位且仍在抓取窗口时加入。
- 清空全部待办会记住被清除的 Memos 自动项，避免仍存在的来源在下次刷新立即补回；该记忆只影响本机，不会写入、编辑或删除 Memos 中的数据。
- 地址和 Personal Access Token 在 `192.168.4.1` 主配网表单中设置，只保存在设备 NVS 中；未配置时页面显示未配置提示，认证失败、网络错误、空列表都有对应提示。
- 页面只读，不会写入、编辑或删除 Memos 中的数据。
- Memos 地址必须是 HTTPS 地址。更改地址时必须同时输入新的 Token，不能沿用已保存的 Token。
![备忘录](screenshots/h9svz9-0.webp)
### 天气站

- 使用和风天气 API；首次使用时在 `192.168.4.1` 主配网表单填写 API Key 和 Host，凭证只保存在设备 NVS 中。
- 默认每 30 分钟自动更新实时天气、6 日预报、AQI、预警等数据；失败时保留上次成功数据。
- 未固定城市时按设备出口 IP 自动定位；可通过 AI 固定城市（如“把天气城市设为南通”），固定后会立即刷新界面。
- 固定城市无法解析时本次更新失败并保留旧数据，不回退 IP 定位。
- 主界面显示城市、天气和温度；独立天气看板显示完整预报和环境信息，并根据当天最低/最高温、天气现象和风力给出穿衣建议（如“穿衣 长袖衬衫或卫衣，早晚加件外套”）。没有当天温度范围时显示等待数据，不凭空给出建议。
- AI 可通过 `self.weather.update`、`self.weather.set_city` 更新或固定天气城市。
![独立天气看板](screenshots/z1m952-0.webp)
### AI 助手与 MCP 工具

- 使用小智 AI 进行语音对话，需要联网并完成小智平台要求的设备激活。
- AI 可调用设备 MCP 工具查询系统信息、控制页面、设置天气、管理番茄钟和待办事项。
- 示例语音指令：“看看我有什么待办”“提醒我明天下午 3 点开会”“把第一条做完了”“打开备忘录页”“开始番茄钟”“看看天气”“把天气城市设为南通”。
- 小智 AI 语音对话本身正常工作；待办到点语音播报已取消（见“待办事项与备忘录”）。

### 番茄钟、白噪音与系统管理

- 番茄钟支持通过语音或 MCP 工具启动、暂停、恢复、停止和查询状态。
- 白噪音 MP3 文件放在 SD 卡 `/sdcard/white-noise/` 目录下。
- 长按 USER 键可在底部单行栏循环显示系统信息：CPU 频率、运行时间、SRAM/PSRAM 使用情况、电池和 WiFi 状态。
- 支持 BluFi/热点配网、NTP 时间同步、RTC 断电保时和电池电量检测。和风天气与 Memos 凭证仅能通过热点配网页设置。
![番茄钟页](screenshots/z1pjur-0.webp)
### 按键

| 按钮 | 操作 | 功能 |
|---|---|---|
| BOOT（GPIO0） | 单击 | 唤醒/停止 AI 对话；启动时单击可进入配网模式 |
| USER（GPIO18） | 单击 | 切换页面：主界面 → 备忘录 → 天气看板 → 番茄钟；备忘录页内容超过一屏时，先逐页翻完 |
| USER（GPIO18） | 双击 | 重新同步 NTP 时间并刷新屏幕；在备忘录页同时立即强制刷新 Memos |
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

- 本仓库不存放成品固件；运行 GitHub Actions 构建完成后，固件会发布到 Releases（解压后为 `merged-binary.bin`）。

> 固件不包含和风天气或 Memos 凭证。刷入后仍需通过设备配网页录入配置；凭证只存在于该设备的 NVS 中，不在固件包内。开放热点与 HTTP 配网的风险见下文。

## 配网与服务配置

1. 连接设备热点（默认前缀 `Xiaozhi`），浏览器打开 `http://192.168.4.1`。
2. 在 Wi-Fi 主表单选择并填写 SSID、密码；需要的四项服务配置也在同一表单：
   - 和风天气 API Key、API Host；
   - Memos 地址、访问令牌。
3. 留空的字段会保留设备 NVS 中已有的值。首次配置某个服务时必须同时填写地址/主机和对应凭证；已有配置后可以只更新 Key 或 Token，但更改 Host/URL 时必须同时输入新的凭证。
4. 点击 **Connect**。WiFi 连接和服务配置保存成功后进入完成页，设备自动重启并加载新配置。只填写 WiFi 不会清除已有服务配置。

天气和 Memos 凭证不会编译进固件，也不提供编译时回退。NVS 被清空、恢复出厂或全片擦除后，需要重新在配网页录入这些值。页面为 HTTP、热点为开放热点，密码框不会加密传输；NVS 默认也不是加密存储。

## 编译方法

首次编译需要 Python 3、Docker（或本机 ESP-IDF v5.5.2）以及联网下载 ESP-IDF 组件。以下两种方式任选一种。

### 方式一：GitHub Actions（推荐）

仓库已配置 `.github/workflows/build-release.yml`，完整源码就在本仓库中，工作流直接构建当前仓库，不再克隆上游仓库。

1. 打开 GitHub 仓库的 **Actions** 页面。
2. 选择 **Build and Release ESP32 Firmware**。
3. 直接点击 **Run workflow**，不再需要填写天气 Key/Host 或其他凭证。
4. 运行完成后：
   - 生成的固件位于 GitHub Release，标签为 `YYYY.MM.DD-HHMMSS`；
   - 同时作为 Actions artifact 上传，保留 30 天。

工作流直接使用仓库中的公开板级配置，并在构建前检查其中没有凭证宏。发布固件后，在设备配网页设置服务凭证。

### 方式二：本机 Docker 编译

```bash
git clone https://github.com/wudingjian/waveshare-s3-rlcd-4.2
cd waveshare-s3-rlcd-4.2
```

仓库里的 `main/boards/waveshare-s3-rlcd-4.2/secret_config.h` 是公开的非敏感配置文件，只保存时区、NTP 和 Memos 抓取条数/刷新周期等编译时设置。不要在仓库或该文件中填写任何凭证；配网页面所需的凭证在烧录后直接写入设备 NVS。

编译：

```bash
docker run --rm -it \
  -v "$PWD":/project -w /project \
  espressif/idf:v5.5.2 \
  bash -c "source \$IDF_PATH/export.sh && python scripts/release.py waveshare-s3-rlcd-4.2 --name waveshare-s3-rlcd-4.2"
```

固件输出：

```text
releases/v2.2.8_waveshare-s3-rlcd-4.2.zip
build/merged-binary.bin
```

`scripts/release.py` 会自动执行 `idf.py set-target`、追加板级 sdkconfig 并执行构建和合并。本板公开的 `secret_config.h` 会被跟踪；Git 仍会忽略其他位置的潜在敏感同名文件。

### 方式三：本机 ESP-IDF 编译

如果本机已安装 ESP-IDF v5.5.2，可在激活环境后执行同样的构建脚本：

```bash
source $IDF_PATH/export.sh
python scripts/release.py waveshare-s3-rlcd-4.2 --name waveshare-s3-rlcd-4.2
```
也可以参考[板级 README 的“编译和烧录”章节](main/boards/waveshare-s3-rlcd-4.2/README.md)使用 `idf.py` 直接编译和烧录。

## 烧录固件

打包固件为 `merged-binary.bin`，烧录地址是 **0x000**。

> 本版调整了 16MB Flash 分区：`ota_0`、`ota_1` 各扩大到 5.94MiB，`assets` 分区移动到 `0xC00000` 并调整为 4MiB。旧分区固件必须通过 USB 全量烧录一次新的 `merged-binary.bin`，不能仅通过 OTA 完成分区迁移；全量烧录时如不希望丢失待办和设置，请不要整片擦除 NVS。完成迁移后，同一分区布局下的后续固件可继续使用 OTA。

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
screenshots/                          刷写说明截图
.github/workflows/build-release.yml   GitHub Actions 自动构建和发布固件
```

## 相关链接

- [XiaoZhi ESP32 上游项目](https://github.com/78/xiaozhi-esp32)
- [上游项目源码](https://github.com/ZhouhaoJiang/xiaozhi-esp32)
- [Waveshare 官方 Wiki](https://www.waveshare.com/wiki/ESP32-S3-RLCD-4.2)
- [和风天气开发平台](https://dev.qweather.com/)
- [天气看板布局参考 wickenzh/ESP32-S3-RLCD-4.2](https://github.com/wickenzh/ESP32-S3-RLCD-4.2)

## 许可证

MIT License，详见 [LICENSE](LICENSE)。
