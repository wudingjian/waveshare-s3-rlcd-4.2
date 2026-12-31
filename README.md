# AI 智能伴学机

**会说话的桌面学习终端 · Waveshare ESP32-S3-RLCD-4.2 固件**

**项目官网：** [study.laowu.de](https://study.laowu.de/)

> 从作业下发，到孩子完成，全流程在一台桌面小屏上看得见。

本项目把“家庭教育一站式”思路，落到一块 400×300 的 1-bit 反射式 RLCD 开发板上：家长在 [Memos](https://usememos.com/) 里写下文字作业，设备只读同步，自动拆成今日待办，按正文中的明确时间提醒；孩子打勾或到点自动完成，次日一次性任务清理、重复任务进入下一轮。

本项目是独立开源项目；下文只介绍本仓库已经实现的能力。除伴学主线外，它还是一台能语音对话、看天气、做番茄钟、常显温湿度和时间的桌面终端。

![AI 智能伴学机主界面：显示时间、天气、温湿度、待办与底部 AI 单行栏](screenshots/nalyzk-0.webp)

- 演示视频：[B站视频 BV1PsfhBCEqA](https://www.bilibili.com/video/BV1PsfhBCEqA)
- 上游项目：[ZhouhaoJiang/xiaozhi-esp32](https://github.com/ZhouhaoJiang/xiaozhi-esp32)
- 硬件平台：[Waveshare ESP32-S3-RLCD-4.2 硬件仓库](https://github.com/waveshareteam/ESP32-S3-RLCD-4.2) · [设备文档](https://docs.waveshare.net/ESP32-S3-RLCD-4.2/)
- 版本记录：[版本迭代与修改记录](CHANGELOG.md)
- 维护手册：[仓库维护手册（新手版）](MAINTENANCE.md)

**目录：** [功能亮点](#功能亮点) · [界面预览](#界面预览) · [四页桌面界面](#四页桌面界面) · [伴学流程](#伴学流程) · [远端 Memos 备忘录](#远端-memos-备忘录) · [天气看板与环境信息](#天气看板与环境信息) · [番茄钟与白噪音](#番茄钟与白噪音) · [AI 语音助手与 MCP](#ai-语音助手与-mcp) · [按键](#按键) · [硬件](#硬件) · [配网与服务配置](#配网与服务配置) · [编译方法](#编译方法) · [烧录固件](#烧录固件) · [项目结构](#项目结构) · [能力范围](#能力范围)

## 功能亮点

- **把作业送到孩子桌前**：家长在 Memos 写下一段文字，设备自动把当天新内容加入今日待办；编号作业逐条拆开，正文中写明的 `19:00` 等时间直接变成提醒。
- **今日计划一眼看清**：主界面同时显示时间、日期、WiFi、电量、城市天气、室内温湿度和最多 10 条待办；未完成在上，已完成在下，重要项用 `★`、紧急项用 `！` 区分。
- **到点提醒，完成即打卡**：到点后屏幕提示并播放提示音，同时自动勾选、划线并移到列表末尾；每天、每周、工作日任务完成当天保留，次日继续下一周期。
- **专注学习**：番茄钟支持语音启动、暂停、恢复、停止和查询，可指定专注/休息时长，并可配合 SD 卡中的白噪音 MP3。
- **会说话的桌面助手**：小智 AI 语音对话，MCP 工具可管理待办、番茄钟、天气和页面，也能查询设备状态。
- **反射屏桌面常显**：1-bit RLCD 不依赖背光，采用黑白单色、信息优先的界面；番茄钟页为反色高对比布局。设备另附完整天气看板、RTC 断电保时、电池管理和温湿度显示。

## 界面预览

<table>
  <tr>
    <td align="center" width="50%">
      <img src="screenshots/nacrsb-0.webp" alt="主界面：编号作业自动拆成待办，已完成项划线并下移" width="360"><br>
      <sub>主界面：编号 Memos 自动拆成待办，完成后划线并下移</sub>
    </td>
    <td align="center" width="50%">
      <img src="screenshots/h9svz9-0.webp" alt="备忘录页：非公开 Memos 以虚线框和分页展示" width="360"><br>
      <sub>备忘录页：最新非公开 Memos 以虚线框分页展示</sub>
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <img src="screenshots/z1m952-0.webp" alt="独立天气看板：当前天气、6 日预报、AQI 与穿衣建议" width="360"><br>
      <sub>独立天气看板：6 日预报、AQI、日出日落、预警与建议</sub>
    </td>
    <td align="center" width="50%">
      <img src="screenshots/z1pjur-0.webp" alt="番茄钟页：倒计时、进度条和 AI 状态卡" width="360"><br>
      <sub>番茄钟页：专注/休息倒计时、进度条和 AI 状态卡</sub>
    </td>
  </tr>
</table>

## 四页桌面界面

设备共有四个页面。使用 **USER 键单击**按以下顺序循环：

`主界面 → 备忘录 → 独立天气看板 → 番茄钟 → 主界面`

- **主界面**：双行顶栏（时间、日期/星期、WiFi、电池、城市天气、设备温湿度）+ 待办事项 + 底部单行栏。
- **备忘录页**：只读显示最新 3 条非公开纯文本 Memos，不显示公开条目；每条独立放在虚线框内，框间留空行，优先完整显示最新一条，内容超过一屏时按页查看。
- **独立天气看板**：当前天气、最多 6 日预报、AQI、湿度、风力、日出/日落、预警、出行建议和穿衣建议。
- **番茄钟页**：黑底白字的反色布局，显示专注/休息倒计时、进度条和 AI 状态卡；白噪音由番茄钟的启动参数控制。
- 启动、连接、聆听、扫描 WiFi、进入配网模式等状态和通知统一显示在最下方单行栏，不再出现在左上角。
- 1-bit RLCD 不支持彩色 emoji，界面使用单色等价符号和专用图标字体。反射屏依靠环境光显示，并非电子墨水屏。

## 伴学流程

```text
家长在 Memos 写入非公开文字作业
                  │
                  │ 只读同步：启动联网空闲后一次，之后每 10 分钟
                  ▼
         过滤公开条目 → 取纯文本
                  │
        ┌─────────┴──────────┐
        │ 连续编号行          │ 其他文字
        │ 每条作业 → 一条待办 │ 合并为一条待办
        └─────────┬──────────┘
                  ▼
    识别明确时间 → 写入今日待办（默认全天、★ 重要）
                  ▼
到点屏幕提示 + 提示音 → 打勾、划线、移到末尾 → 次日清理或循环
```

### 1. 作业下发：家长写 Memos，设备只读同步

- 在 Memos 中写入非公开文字内容即可下发。设备通过 `GET /api/memos` 只读获取，不向 Memos 写入、编辑或删除数据。
- 每次成功刷新会把当天（北京时间）新建的非公开 Memos 自动加入主界面待办；首次成功刷新也会补齐当天仍可见的条目。自动项默认当天、全天无具体时间、重要（`★`），正文中若有明确时间则写入提醒时间。
- Memos 页面优先显示最新一条；同步到待办时，多行正文会先压缩空白为单行。每条自动待办最多保留 1024 字节（约 340 个汉字），超出部分以 `…` 收尾，避免自动同步占满 NVS。
- Memos 配置在设备配网页完成，地址必须为 HTTPS，访问令牌只保存在设备 NVS 中。

### 2. 自动拆解：一条作业拆成什么，由内容结构决定

- 一条 Memos 含连续编号行（如 `1、`、`2.`、`3)`）时，每个编号行单独生成一条待办并保留编号；所有非编号行按原顺序合并为一条待办，放在编号待办最前面。没有编号序列时，整条内容只生成一条待办。
- 自动识别正文中第一个明确时间：支持 `HH:MM`（含全角冒号）、`上午/下午/晚上等 + X点`、`X点半`、`X点X分`、`X点前` 等写法，并写入提醒时间；到点后提醒并自动完成。不会把遍数、课次、日期或其他裸数字猜成时间。
- 自动项通过 `memos_id` 关联来源，只同步自动项，不会修改或删除手工待办。

### 3. 今日待办：优先级、日期和重复计划

- 最多保存和显示 10 条；未完成在上，已完成在下并移到列表末尾。每条待办前有复选框：未完成是空方框，已完成在方框内画勾。
- 普通项不显示优先级符号；重要项前显示 `★`，紧急项前显示 `！`。当天到期的待办不显示日期（有时间的只显示 `HH:MM`）；非今天的跨日待办在行首显示 `YYYY-MM-DD` 和可选时间。
- 重复提醒使用粗体，并在末尾标注周期/时间，例如 `吃药（每日 08:00）`、`周会（每周五 15:00）`、`打卡（工作日 09:00）`。支持自然语言日期（今天/明天/后天/下周五/2月15日/3天后等）以及 `daily`、`weekly`、`workday` 重复规则。
- 可通过 AI 语音新增、查看、编辑、标记完成、清空待办；数据保存在设备 NVS。

### 4. 到点提醒与打卡

- 到点后自动标记完成，立即显示勾选框、斜体和删除线并移到最后；完成当天保留，次日一次性完成项删除，重复提醒项恢复为未完成，继续下一周期。
- 到点提醒只显示屏幕信息并播放提示音，不调用小智语音/TTS，也不会触发 AI 聆听。小智 AI 语音对话本身正常工作。
- 待办正文始终单行。未完成且未超出存储上限的长文本，超过行宽时会以约 20 像素/秒横向循环滚动；已完成项和因 1024 字节上限被截断的自动项保持静态。只有待办内容实际变化，或被操作、跨日、提醒更新时才重建滚动，普通页面刷新、每分钟计时和开机后的首次后台刷新都不会把长文本拉回开头。
- 为降低功耗，LVGL 界面刷新间隔为 100ms（10 次/秒），循环滚动只在主界面可见时运行；切到备忘录、天气看板或番茄钟后立即停止。持续滚动仍会比完全静态页面多耗一些电。

## 远端 Memos 备忘录

[Memos](https://github.com/usememos/memos) 是开源的备忘录服务。设备中的 Memos 页面只读展示远端内容，并把当天的非公开文字作业自动转成待办。

> API 版本：已适配 Memos 26.11.3 REST 接口（`GET /api/memos` 与 `GET /api/memos/{id}`）。

### 页面与刷新

- 后台通过 `GET /api/memos` 只读获取最近 5 条，按创建时间倒序；`visibility` 为 `PUBLIC`（或 `VISIBILITY_PUBLIC`）的公开条目会在进入缓存前过滤。页面最多显示过滤后的最近 3 条非公开信息，`PRIVATE`、`PROTECTED` 等非公开条目仍可显示。
- 只显示纯文本：移除 Markdown 标记、图片、附件和 emoji，保留文字换行。Memos 页面本身按多行显示和分页，不拆分、不合并成一行；只有同步到待办时才压缩单行。
- 最新一条优先自动换行并完整显示，屏幕放不下的内容按页继续；还有空间时按时间顺序显示后续条目。右上角显示页数，USER 键单击翻到下一页，最后一页后再进入下一屏幕。
- 每条备忘由独立的黑色虚线框包围，相邻信息框之间保留一个空行，分页时框与正文一起滚动。每条的时间行只显示 `YYYY-MM-DD HH:MM`，不加“发布于”前缀；时间取自 Memos 的 `createTime`（不是更新时间），固定按北京时间 UTC+8 显示。时间行和正文在同一个虚线框内。
- 分页按字体行高对齐，只在完整行之间换页，不会把一行字切成两半。顶栏的 `更新于 HH:MM` 表示最近一次成功刷新的时间，同样固定按北京时间显示；它用单调运行时间计算距该次刷新的间隔，因此 NTP 校准系统时钟后会自动修正。
- 启动联网且设备空闲后先拉取一次，之后每 10 分钟刷新；设备正在对话时延后，不打断语音。在备忘录页双击 USER 会立即强制刷新，仍会等待 WiFi 连接和设备空闲；BOOT 单击的 AI 唤醒/停止功能保持不变。
- 后续刷新发现新增的非公开条目时播放提示音，并在底部单行 AI 提示栏显示 `Memos 新增了 N 条备忘录`；首次成功刷新只建立比较基线，不提示。没有新增、仅编辑或删除条目，以及新增的是公开条目，都不播放声音、不修改 AI 提示栏。通知只在设备空闲时显示，避免打断对话。

### 自动待办的同步边界

- 自动项的正文和提醒时间以 Memos 为准：在设备上修改自动项正文或提醒时间，下次成功刷新会恢复为来源；日期、优先级和完成状态仍保留。
- 自动项在待办日期过后的首次待办刷新中自动删除，次日清理时即使未完成也会移除；手工待办不受影响。来源被确认删除、改为公开或正文为空时也会提前移除。
- 最近 5 条只是抓取窗口，条目暂时滚出窗口不会直接删除对应待办：设备会对不在窗口内的来源请求单条详情接口确认真实存在。只有详情返回 404、来源已改为公开或正文为空时才移除自动项（包括已完成的自动项）；详情仍存在时保留，详情校验失败或网络错误时不会删除。首次列表成功但原始 `memos` 数组为空时，可确认没有来源并移除自动项。
- 待办已满 10 条时不会挤掉现有项；未补入的条目可在后续刷新仍有空位、且仍在抓取窗口时加入。
- 清空全部待办会在本机 NVS 记录被清除的自动来源 ID，避免仍存在的 Memos 在下次刷新立即补回。该记忆只影响本机，不会写入、编辑或删除 Memos 中的数据；之后新出现的 Memos 仍会照常同步。

### 配置与状态

- 在 `http://192.168.4.1` 主配网表单填写 Memos HTTPS 地址和 Personal Access Token，只保存在设备 NVS 中，不编译进固件。更改地址时必须同时输入新的 Token，不能沿用已保存的 Token。
- 未配置、Token 无效、网络错误、空列表都有对应的页面提示；Memos 地址必须是 HTTPS。
- 页面只读，不会写入、编辑或删除 Memos 中的数据。

## 天气看板与环境信息

- 使用和风天气 API；首次使用时在 `http://192.168.4.1` 主配网表单填写 API Key 和 Host，凭证只保存在设备 NVS 中。
- 默认每 30 分钟自动更新实时天气、最多 6 日预报、AQI、预警等数据；失败时保留上次成功数据。
- 未固定城市时按设备出口 IP 自动定位；可通过 AI 固定城市（如“把天气城市设为南通”），固定后立即刷新界面。固定城市无法解析时本次更新失败并保留旧数据，不回退 IP 定位。
- 主界面显示城市、天气和温度；独立天气看板显示完整预报和环境信息，并根据当天最低/最高温、天气现象和风力给出穿衣建议（如“穿衣 长袖衬衫或卫衣，早晚加件外套”）。没有当天温度范围时显示等待数据，不凭空给出建议。
- AI 可通过 `self.weather.update`、`self.weather.set_city` 更新天气或固定城市。主界面和天气看板还会显示 SHTC3 采集的室内温湿度。

## 番茄钟与白噪音

- 番茄钟支持通过语音或 MCP 工具启动、暂停、恢复、停止和查询状态，可指定专注/休息时长，默认 25 分钟专注、5 分钟休息。
- 番茄钟页显示状态、倒计时、进度条和 AI 状态卡，使用黑底白字的高对比布局；启动、暂停等操作通过语音或 MCP 完成。
- 白噪音 MP3 文件放在 SD 卡 `/sdcard/white-noise/` 目录下，可在启动番茄钟时选择播放。
- 番茄钟与待办是两项独立能力，不会根据某条待办自动绑定或启动计时器。

## AI 语音助手与 MCP

- 使用小智 AI 进行语音对话，需要联网并完成小智平台要求的设备激活。BOOT 单击可唤醒/停止对话。
- AI 可调用设备 MCP 工具查询系统信息、切换页面、设置天气、管理番茄钟和待办事项。系统信息包括 CPU 频率、运行时间、SRAM/PSRAM 使用、电池和 WiFi 状态。
- 示例语音指令：

| 场景 | 可以这样说 |
|---|---|
| 查看计划 | “看看我有什么待办” |
| 新增提醒 | “提醒我明天下午 3 点开会” |
| 完成打卡 | “把第一条做完了” |
| 打开页面 | “打开备忘录页” |
| 专注计时 | “开始番茄钟” |
| 查看或设置天气 | “看看天气” / “把天气城市设为南通” |
| 查询设备状态 | “看看系统信息” |

## 按键

| 按钮 | 操作 | 功能 |
|---|---|---|
| BOOT（GPIO0） | 单击 | 唤醒/停止 AI 对话；启动时单击可进入配网模式 |
| USER（GPIO18） | 单击 | 切换页面：主界面 → 备忘录 → 天气看板 → 番茄钟；备忘录页内容超过一屏时，先逐页翻完 |
| USER（GPIO18） | 双击 | 重新同步 NTP 时间并刷新屏幕；在备忘录页同时立即强制刷新 Memos |
| USER（GPIO18） | 长按 2 秒 | 在底部单行栏显示系统信息：CPU 频率、运行时间、SRAM/PSRAM 使用、电池和 WiFi 状态 |

## 硬件

| 部件 | 规格 |
|---|---|
| 主控 | ESP32-S3-WROOM-1-N16R8，16MB Flash + 8MB PSRAM，WiFi + Bluetooth 5.0 LE |
| 显示屏 | 400×300 1-bit RLCD（反射式，非电子墨水屏），SPI 接口 |
| 温湿度传感器 | SHTC3，I2C |
| RTC | PCF85063，纽扣电池备份 |
| 音频 | ES8311 解码器 + ES7210 编码器 + MAX98357A 功放 |
| 存储 | SD 卡（SDMMC，FAT32），挂载点 `/sdcard` |
| 电源 | 锂电池接口 + USB-C 充电，GPIO4 ADC 电量检测 |
| 按键 | BOOT = GPIO0，USER = GPIO18 |

设备支持 BluFi（仅配置 WiFi）或热点配网（可同时配置 WiFi、和风天气和 Memos），两种方式在 `menuconfig` 中选择且不能同时启用；同时支持 NTP 时间同步和 RTC 断电保时。

## 配网与服务配置

1. 连接设备热点（默认前缀 `Xiaozhi`），浏览器打开 `http://192.168.4.1`。
2. 在 Wi-Fi 主表单选择并填写 SSID、密码；需要的四项服务配置也在同一表单：
   - 和风天气 API Key、API Host；
   - Memos 地址、访问令牌。
3. 留空的字段会保留设备 NVS 中已有的值。首次配置某个服务时必须同时填写地址/主机和对应凭证；已有配置后可以只更新 Key 或 Token，但更改 Host/URL 时必须同时输入新的凭证。
4. 点击 **Connect**。WiFi 连接和服务配置保存成功后进入完成页，设备自动重启并加载新配置。只填写 WiFi 不会清除已有服务配置。

天气和 Memos 凭证不会编译进固件，也不提供编译时回退。NVS 被清空、恢复出厂或全片擦除后，需要重新在配网页录入这些值。页面为 HTTP、热点为开放热点，密码框不会加密传输；NVS 默认也不是加密存储。

## 编译方法

首次编译需要 Python 3、Docker（或本机 ESP-IDF v5.5.2）以及联网下载 ESP-IDF 组件。以下三种方式任选一种。本仓库不存放成品固件，固件由 GitHub Actions 或本地构建生成。

### 方式一：GitHub Actions（推荐）

仓库已配置 `.github/workflows/build-release.yml`，完整源码就在本仓库中，工作流直接构建当前仓库，不再克隆上游仓库。

1. 打开 GitHub 仓库的 **Actions** 页面。
2. 选择 **Build and Release ESP32 Firmware**。
3. 在 [CHANGELOG.md](CHANGELOG.md) 的“未发布”一节记录本次改动。
4. 点击 **Run workflow**，不需要填写天气 Key/Host 或其他凭证。
5. 运行完成后：
   - Release 标签为 `YYYY.MM.DD-HHMMSS`，标题为“版本号（构建时间）”，例如 `2.2.8（2026.12.28-044526）`；
   - Release notes 自动取自 CHANGELOG 中填写的“未发布”内容；
   - 发布成功后，工作流会把“未发布”内容归档到对应版本标题，并重新建立空的“未发布”一节；
   - 固件同时作为 Actions artifact 上传，保留 30 天。

“未发布”为空时，工作流会在构建前停止，避免产生没有更新说明的 Release。工作流直接使用仓库中的公开板级配置，并在构建前检查其中没有凭证宏。发布固件后，在设备配网页设置服务凭证。

### 方式二：本机 Docker 编译

```bash
git clone https://github.com/wudingjian/waveshare-s3-rlcd-4.2
cd waveshare-s3-rlcd-4.2
```

仓库里的 `main/boards/waveshare-s3-rlcd-4.2/secret_config.h` 是公开的非敏感配置文件，只保存时区、NTP 和 Memos 抓取条数/刷新周期等编译时设置。不要在仓库或该文件中填写任何凭证；配网页面所需的凭证在烧录后直接写入设备 NVS。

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
CHANGELOG.md                          版本迭代与修改记录
MAINTENANCE.md                        新手维护手册
main/                                 ESP-IDF 固件源码
main/boards/waveshare-s3-rlcd-4.2/    板级代码、界面、MCP 工具和详细文档
local_components/esp-wifi-connect/    本地维护的 Wi-Fi 配网组件
scripts/release.py                    自动选择板型、构建并打包固件
scripts/release_notes.py              从 CHANGELOG 生成 Release 标题、notes 并归档
partitions/                           分区表
screenshots/                          界面与刷写说明截图
site/                                 官网静态站点
tests/host/                           Memos、天气、配网等主机侧测试
.github/workflows/build-release.yml   GitHub Actions 自动构建和发布固件
.github/workflows/pages.yml           GitHub Pages 自动部署官网
```

## 能力范围

本项目聚焦“文字作业下发 → 今日待办 → 到点提醒 → 打卡/自动完成”的伴学链路。

## 相关链接

- [Waveshare ESP32-S3-RLCD-4.2 硬件仓库](https://github.com/waveshareteam/ESP32-S3-RLCD-4.2)
- [ESP32-S3-RLCD-4.2 设备文档](https://docs.waveshare.net/ESP32-S3-RLCD-4.2/)
- [Memos 仓库](https://github.com/usememos/memos) · [Memos 官网](https://usememos.com/)
- [XiaoZhi ESP32 上游项目](https://github.com/78/xiaozhi-esp32) · [本仓库的上游源码](https://github.com/ZhouhaoJiang/xiaozhi-esp32)
- [Waveshare 官方 Wiki](https://www.waveshare.com/wiki/ESP32-S3-RLCD-4.2)
- [和风天气开发平台](https://dev.qweather.com/)
- [天气看板布局参考 wickenzh/ESP32-S3-RLCD-4.2](https://github.com/wickenzh/ESP32-S3-RLCD-4.2)

## 许可证

MIT License，详见 [LICENSE](LICENSE)。
