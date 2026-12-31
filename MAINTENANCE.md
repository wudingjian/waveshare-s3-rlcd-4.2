# 仓库维护手册（新手版）

这份手册写给第一次维护本项目的人：先知道每个目录和文件做什么，再知道改完以后怎么验证、怎么发布。首次阅读建议先看“最常改的文件”和“常见维护流程”，需要查细节时再翻目录说明。

**快速定位：** [最常改的文件](#最常改的文件) · [目录总览](#目录总览) · [常见维护流程](#常见维护流程) · [最容易出错的地方](#最容易出错的地方)

- 功能与使用说明：[README.md](README.md)
- 版本迭代与修改记录：[CHANGELOG.md](CHANGELOG.md)
- 板级详细说明（硬件、按键、MCP、故障排查）：[main/boards/waveshare-s3-rlcd-4.2/README.md](main/boards/waveshare-s3-rlcd-4.2/README.md)
- 主机测试说明：[tests/host/README.md](tests/host/README.md)
- 项目官网：<https://study.laowu.de/>

> 先记住：**官网**、**固件**、**发布流程**是三件相对独立的事。只改 README 不会更新官网；只推送 `main` 也不会自动发布新固件，固件发布需要手动运行 Actions。

## 最常改的文件

| 我想改什么 | 去哪里改 | 之后会发生什么 |
|---|---|---|
| 官网文案、下载按钮、链接 | `site/index.html` | 推送 `main` 后自动重新部署官网 |
| 官网颜色、间距、响应式布局 | `site/assets/style.css` | 推送后自动部署官网 |
| 官网菜单、滚动效果 | `site/assets/app.js` | 推送后自动部署官网 |
| 官网展示的屏幕截图 | `site/assets/screen-*.webp` | 如需同步 README，再更新 `screenshots/` |
| 固件版本号 | 根目录 `CMakeLists.txt` 的 `PROJECT_VER` | 下一次发布标题和固件文件名使用它 |
| 写本次发布的更新说明 | `CHANGELOG.md` 的 `## 未发布` | 发布工作流会写入 Release notes |
| 主界面、待办列表、AI 底栏 | `main/boards/waveshare-s3-rlcd-4.2/weather_ui.cc` | 需要重新构建固件 |
| Memos 同步、拆分、时间识别 | `main/boards/waveshare-s3-rlcd-4.2/managers/memos_*.h` | 建议同步修改 `tests/host/` |
| 配网表单页面 | `local_components/esp-wifi-connect/assets/wifi_configuration.html` | 需要重新构建固件 |
| GitHub Pages 部署流程 | `.github/workflows/pages.yml` | 推送后自动重新部署官网 |
| 固件构建与发布流程 | `.github/workflows/build-release.yml`、`scripts/release_notes.py` | 下次手动发布时生效 |

> 容易混淆：`weather_ui.cc` 实际是**主界面**；独立的天气看板在 `weather_board_ui.cc`。改之前先看文件开头的注释。

## 目录总览

```text
.
├─ .github/workflows/          GitHub Actions 自动流程
├─ local_components/           本地维护的 ESP-IDF 组件
├─ main/                       固件源码（上游小智框架 + 本项目板级代码）
├─ partitions/                 16MB Flash 分区表
├─ screenshots/                README 使用的原始截图
├─ scripts/                    构建、资源生成、发布脚本
├─ site/                       官网源码（GitHub Pages 发布目录）
├─ tests/host/                 不需要 ESP-IDF 的主机端测试
├─ CHANGELOG.md                版本迭代和修改记录
├─ CMakeLists.txt              ESP-IDF 工程入口和 PROJECT_VER
├─ LICENSE                     MIT 许可证
├─ README.md                   项目主说明
├─ sdkconfig.defaults          ESP-IDF 默认配置模板
├─ sdkconfig.defaults.esp32s3  ESP32-S3 默认配置模板
├─ .clang-format               C/C++ 格式化规则
└─ .gitignore                  不提交的生成物、密钥和临时文件规则
```

### 根目录各文件

| 文件 | 作用 |
|---|---|
| `README.md` | 项目介绍、功能、界面、配网、编译、烧录和项目结构。项目入口文档。 |
| `MAINTENANCE.md` | 本手册。目录或维护流程变化时应同步更新。 |
| `CHANGELOG.md` | 一个文件记录所有版本迭代。“未发布”供下一次 Release 使用。 |
| `CMakeLists.txt` | ESP-IDF 工程入口。`set(PROJECT_VER "x.y.z")` 决定固件版本、Release 标题中的版本号和 ZIP 文件名。 |
| `LICENSE` | MIT 许可证。 |
| `sdkconfig.defaults` | 全局默认配置，例如开启 SIZE 优化、自定义分区表、WiFi 内存设置。 |
| `sdkconfig.defaults.esp32s3` | ESP32-S3 默认配置，例如 16MB Flash、PSRAM、唤醒模型等。 |
| `.gitignore` | 忽略构建输出、依赖缓存、固件包、局部 `sdkconfig` 和潜在密钥文件。不要随意删除。 |
| `.clang-format` | 与上游一致的 C/C++ 代码格式约定。 |

`PROJECT_VER` 目前是 `2.2.8`。发布新版本前需要你自己改这个值，工作流不会自动增加版本号。

### 会在本地生成、但不需要提交的内容

| 路径 | 是什么 | 能否删除 |
|---|---|---|
| `build/` | ESP-IDF 编译产物 | 能，重新构建会生成 |
| `managed_components/` | 从组件仓库下载的依赖 | 能，重新构建会重新下载 |
| `releases/` | 本地构建生成的固件 ZIP | 能，在线发布在 GitHub Releases |
| `sdkconfig`、`sdkconfig.old` | 本地生成的最终配置 / 旧备份 | 能，由 `sdkconfig.defaults` 再生成 |
| `dependencies.lock` | 本地组件依赖锁定文件 | 能，重新解析依赖会生成 |
| `main/assets/lang_config.h` | 语言配置头文件（自动生成） | 能，重新构建会生成 |
| `main/mmap_generate_emoji.h` | emoji 资源头文件（自动生成） | 能，重新构建会生成 |
| `.cache/`、`dist/`、`tmp/`、`*.bin`、`*.pyc`、`.vscode/` | 本地缓存、临时文件和开发环境配置 | 通常能，均不应提交 |

这些都在 `.gitignore` 里。不要手动编辑它们，也不要用 `git add -f` 强行提交。首次重新构建会因此变慢，这是正常现象。

## 官网：`site/`

官网是**纯静态单页网站**，不依赖 Node、后端或外部字体。GitHub Pages 直接发布 `site/` 里的文件。

```text
site/
├─ index.html              页面内容、Meta、结构化数据、统计脚本
├─ CNAME                   自定义域名记录
├─ robots.txt              搜索引擎抓取规则和 sitemap 地址
├─ sitemap.xml             sitemap
├─ .nojekyll               告诉 GitHub Pages 不要运行 Jekyll
└─ assets/
   ├─ style.css            全部样式和响应式布局
   ├─ app.js               移动菜单、滚动状态、页脚年份
   ├─ favicon.svg          浏览器图标
   ├─ og-cover.webp        1200×630 社交分享封面
   └─ screen-*.webp        官网使用的 5 张界面图
```

| 文件 | 作用 |
|---|---|
| `index.html` | 首页全部文字、导航、按钮、硬件区、CTA、页脚；含 canonical、Open Graph、JSON-LD 和访问统计脚本。 |
| `assets/style.css` | 颜色变量、字体、网格、卡片、按钮、动画、断点（1080/900/580/390px）。 |
| `assets/app.js` | 移动导航开关、`Escape` 关闭、滚动时页头状态、页脚年份。 |
| `assets/favicon.svg` | 站点图标。 |
| `assets/og-cover.webp` | 分享到社交平台时的封面，对应 `og:image`/`twitter:image`。 |
| `assets/screen-todo-time.webp` | 首屏主图，展示 Memos 编号待办和 `19:00` 时间识别。 |
| `assets/screen-todo-list.webp` | “作业流”区配图，展示拆分后的待办列表。 |
| `assets/screen-memos.webp` | 桌面界面展示：备忘录页。 |
| `assets/screen-weather.webp` | 桌面界面展示：独立天气看板。 |
| `assets/screen-pomodoro.webp` | 桌面界面展示：番茄钟页。 |
| `CNAME` | 值为 `study.laowu.de`。 |
| `robots.txt` | 允许抓取，并声明 sitemap 地址。 |
| `sitemap.xml` | 官网根地址的 sitemap。 |
| `.nojekyll` | 空标记文件，别删除。Actions 部署静态站时建议保留。 |

当前线上配置：

- 站点地址：`https://study.laowu.de/`
- GitHub Pages 发布来源：GitHub Actions（`site/` 目录）
- 自定义域名：`study.laowu.de`，已开启强制 HTTPS
- Cloudflare DNS：`CNAME study → wudingjian.github.io`，当前为 DNS only（灰云）

### 官网的几条固定规则

1. **不要写固定固件版本号**。所有下载按钮都指向 `https://github.com/wudingjian/waveshare-s3-rlcd-4.2/releases/latest`，文案统一用“最新固件”。下次发布不需要改官网。
2. **不要删除页头 `<head>` 中的访问统计脚本**。它用于统计访问量；不需要统计时再移除。
3. 资源使用相对路径（例如 `assets/style.css`），这样自定义域名和 GitHub Pages 子路径都能工作。
4. 修改 `index.html` 的 canonical、OG、JSON-LD 时，域名必须保持 `https://study.laowu.de/`。如果更换域名，要一起改 `site/index.html`、`site/CNAME`、`robots.txt`、`sitemap.xml`、GitHub **Settings → Pages → Custom domain** 和 Cloudflare DNS。
5. GitHub Actions 方式发布时，自定义域名以 GitHub Pages 设置为准，`CNAME` 文件保留作记录。
6. 改完后先本地预览，再提交推送：

```bash
python -m http.server 8000 --directory site
# 浏览器打开 http://localhost:8000
```

推送时只改 `site/` 中文件通常不会触发固件构建。Pages 工作流只监听：

- `site/**`
- `.github/workflows/pages.yml`
- 手动 `workflow_dispatch`

README、CHANGELOG 等文档更新不会重新部署官网。

### 截图来源对应

| `screenshots/` 原图 | 官网副本 | 用途 |
|---|---|---|
| `nalyzk-0.webp` | `site/assets/screen-todo-time.webp` | 官网首屏、README 顶部主图 |
| `nacrsb-0.webp` | `site/assets/screen-todo-list.webp` | 官网作业流、README 主界面展示 |
| `h9svz9-0.webp` | `site/assets/screen-memos.webp` | Memos 页面 |
| `z1m952-0.webp` | `site/assets/screen-weather.webp` | 天气看板 |
| `z1pjur-0.webp` | `site/assets/screen-pomodoro.webp` | 番茄钟页面 |
| `ila5a3-0.webp`、`ilfdzy-0.webp` | 无 | README 中 Flash 下载工具的设置和烧录截图 |
| `z1a4kx-0.webp` | 无 | 较早的主界面截图，目前未被 README 或官网引用，可保留作历史素材 |

`site/assets/og-cover.webp` 是独立的分享封面，不是设备截图。更新产品截图时，记得同步需要更新的 README 图片和官网副本。

## 自动流程：`.github/workflows/`

| 文件 | 触发方式 | 做什么 |
|---|---|---|
| `pages.yml` | 推送 `main` 且改了 `site/**` 或本工作流；也可手动运行 | 安装 Pages 配置，上传 `site/` 为 artifact，发布到 GitHub Pages。 |
| `build-release.yml` | **只支持手动运行** | 构建 ESP-IDF 固件、发布 GitHub Release、上传 Actions artifact，并在成功后归档 CHANGELOG。 |

### `pages.yml`

- 权限：`contents: read`、`pages: write`、`id-token: write`。
- 并发组：`pages`，有新的官网提交时会取消旧任务。
- 部署环境：`github-pages`，使用 `ubuntu-latest`。
- 对应的网页：<https://study.laowu.de/>。

### `build-release.yml`

手动路径：GitHub **Actions → Build and Release ESP32 Firmware → Run workflow**。

步骤顺序：

1. 用 UTC 时间生成 `YYYY.MM.DD-HHMMSS`，作为 Release 标签；
2. 检出仓库完整历史；
3. 检查公开的 `secret_config.h` 中没有天气/Memos 凭据；
4. 运行 `scripts/release_notes.py prepare`：读 `PROJECT_VER` 和 `CHANGELOG.md` 的“未发布”，生成标题和 Release notes；若“未发布”为空，**在这里就停止**；
5. 用 `espressif/idf:v5.5.2` 构建并打包固件；
6. 创建 GitHub Release：标题如 `2.2.8（2026.12.28-044526）`，正文使用上一步生成的内容；
7. 上传 Actions artifact，保留 30 天；
8. 在 Release 创建成功后运行 `release_notes.py finalize`，把“未发布”内容移到对应版本标题下，新建空的“未发布”，并自动提交、推送到当前分支。

> 第 8 步的自动提交使用 `GITHUB_TOKEN`，不会再次触发其他 Actions。发布完成后本地要记得 `git pull` 再继续改。若以后给 `main` 开启分支保护，需要允许 GitHub Actions 写入，否则归档这一步会失败。

工作流使用 `concurrency` 串行化，避免两个发布同时改动 CHANGELOG；请不要删除这一保护。

## 脚本：`scripts/`

| 脚本 | 作用 |
|---|---|
| `release.py` | 构建入口：读板级配置、选择 `esp32s3`、调用 `idf.py` 构建、合并镜像并压缩到 `releases/v<版本>_<板名>.zip`。由发布工作流调用。 |
| `release_notes.py` | 发布说明工具：`prepare` 生成标题和 notes；`finalize` 发布后归档 CHANGELOG。由工作流调用，也可手工测试。 |
| `build_default_assets.py` | 上游构建资源脚本：根据 `sdkconfig` 打包默认 `assets.bin`。一般不需要改。 |
| `gen_lang.py` | 上游语言脚本：从语言资源生成 `main/assets/lang_config.h`。这个头文件是生成物，不要手改。 |

只有修改“发布行为”时才需要关注前两个脚本；修改普通固件功能通常不需要碰它们。

修改 `scripts/release_notes.py` 后，至少用一份临时 CHANGELOG 副本测试 `prepare`、`finalize` 和空“未发布”报错，再提交。

## 固件：`main/`

`main/` 同时包含上游 `xiaozhi-esp32` 框架和本项目专用代码。**优先改板级目录**；不理解上游框架时，不要直接改 `main/audio`、`main/display`、`main/protocols` 等目录。

### `main/` 外层结构

| 路径 | 作用 |
|---|---|
| `main/main.cc` | 固件入口。 |
| `main/application.cc/.h` | 核心应用逻辑：音频流程、设备状态、AI 会话、事件处理。 |
| `main/device_state_machine.cc/.h`、`device_state.h` | 设备状态与状态切换。 |
| `main/ota.cc/.h` | OTA 升级。 |
| `main/mcp_server.cc/.h` | MCP 工具服务，AI 通过它调用设备功能。 |
| `main/settings.cc/.h` | 配置读写封装。 |
| `main/system_info.cc/.h` | CPU、内存、运行时间等系统信息。 |
| `main/assets.cc/.h` | 固件资源包与语言资源加载。 |
| `main/assets/` | 固件内置提示音和语言音频（`.ogg`），**不是官网的 `site/assets/`**。 |
| `main/audio/` | 音频服务、编解码器、音频处理与唤醒词。 |
| `main/display/` | 显示抽象层、LVGL、表情、GIF/JPEG 支持。 |
| `main/led/` | LED 驱动。 |
| `main/protocols/` | WebSocket / MQTT 等通信协议。 |
| `main/boards/common/` | 各板共用的蓝牙配网、WiFi、电池、按键、音频等辅助代码。 |
| `main/boards/<其他板名>/` | 上游其他开发板代码，本项目发布时不启用。 |
| `main/boards/waveshare-s3-rlcd-4.2/` | **本项目板级代码，大部分自定义功能在这里。** |
| `main/CMakeLists.txt` | 注册源文件、选择板级目录、收集板级源文件。 |
| `main/Kconfig.projbuild` | `menuconfig` 里的项目配置项。 |
| `main/idf_component.yml` | ESP-IDF 组件依赖清单；本地 WiFi 配网组件的 `override_path` 在这里。 |

板级目录的 `.cc` 和 `managers/*.cc` 会被 `main/CMakeLists.txt` 自动收集，新增这类文件一般无需手动注册。若在 `main/` 其他目录新增 `.cc`，才需要检查 `main/CMakeLists.txt` 的 `SOURCES` 清单。新增 `.h` 被现有源码包含时不需要登记。

### 板级目录：`main/boards/waveshare-s3-rlcd-4.2/`

| 文件 | 作用 |
|---|---|
| `README.md` | 本板的硬件、按键、布局、MCP 工具、数据存储、编译烧录和故障排查说明。 |
| `config.json` | 构建变体：`target=esp32s3`、变体名、启用的音频编解码配置。`release.py` 读取它。 |
| `config.h` | 引脚定义：RLCD SPI、I2C、音频 I2S、BOOT/USER 按键、分辨率、天气刷新周期等。 |
| `secret_config.h` | **公开且不含凭证**的配置：时区、NTP 服务器、Memos 抓取条数和刷新周期。天气/Memos 密钥只能通过设备配网页写入 NVS。 |
| `waveshare-s3-rlcd-4.2.cc` | 板级主入口：初始化硬件和传感器、按钮、配网注册，注册系统/天气/Memos/番茄钟等 MCP 工具。 |
| `custom_lcd_display.cc/.h` | `CustomLcdDisplay` 核心显示类：RLCD+LVGL 初始化、flush 回调、页面切换、AI 消息显示、主题和 Memos 页面加载。 |
| `weather_ui.cc` | **主界面**布局：双行顶栏、待办列表、底部单行 AI 栏。文件名容易误解，它不是天气看板。 |
| `weather_board_ui.cc` | 独立的天气看板页：当前天气、6 日预报、AQI、日出日落、预警、穿衣建议。 |
| `memos_ui.cc` | 远端 Memos 只读页面：虚线卡片、多行显示和分页。网络与认证在 `MemosManager` 中。 |
| `pomodoro_ui.cc` | 番茄钟页面：黑底白字、倒计时、进度条和状态卡。 |
| `data_update_task.cc` | 后台数据更新任务：NTP 校时、时钟/日期、温湿度、电量/WiFi 图标、提醒检查、Memos 新增提示。 |
| `rlcd_driver.cc/.h` | RLCD 硬件驱动：SPI 初始化、像素映射、传输和刷新。 |
| `font_puhui_14_italic.c`、`font_puhui_16_1.c` | 板级使用的字库资源，编译进固件。 |
| `assets/fonts/*.c` | 大号时间、天气图标等字体资源。 |
| `assets/icons/*.c` | 电池、WiFi 等单色图标资源。 |

`assets/fonts`、`assets/icons` 和字库 `.c` 是**资源源码**，通常由上游工具生成后提交；不要为了改文案直接编辑 C 数组。

### 管理器：`.../managers/`

| 文件 | 作用 |
|---|---|
| `memos_manager.cc/.h` | 访问 Memos API、过滤并缓存内容、刷新状态、错误处理，并驱动自动待办同步。 |
| `memos_todo.h` | 远端 Memos → 本地待办的核心规则：编号拆分、时间识别、同步/过期/滚动等。 |
| `memos_todo_store.h` | 把同步结果写入本地待办存储（NVS），处理来源映射、跳过项和锁。 |
| `memos_tracker.h` | 检测“本次刷新新增了哪些 Memos”，首次只建立基线。 |
| `memos_visibility.h` | 过滤 `PUBLIC` / `VISIBILITY_PUBLIC`，保留非公开内容。 |
| `memos_text.h` | Markdown 转纯文本、保留多行、处理空白和截断。 |
| `memos_time.h` | 解析 Memos 的 RFC 3339 `createTime`。 |
| `memos_clock.h` | 统一转换为北京时间（UTC+8）。 |
| `memo_storage.h` | 手工待办/提醒数据的 NVS blob 读写和旧格式兼容。 |
| `memo_utils.h` | 手工待办的共享规则：时间/日期解析、重复判断、显示格式和互斥锁。 |
| `provisioning_config.cc/.h` | 读取和保存配网表单中的天气/Memos 服务配置到 NVS。 |
| `provisioning_validation.h` | 配网字段校验、保留已有值的规则。 |
| `weather_manager.cc/.h` | 和风天气拉取、缓存、城市设置和错误处理。 |
| `weather_advice.h` | 根据温区、天气现象、风力生成穿衣建议。 |
| `sdcard_manager.cc/.h` | 挂载 SD 卡、扫描白噪音 MP3。 |
| `sensor_manager.cc/.h` | SHTC3 温湿度、PCF85063 RTC、NTP 校时。 |
| `pomodoro_manager.cc/.h` | 番茄钟状态机、计时、暂停/恢复、白噪音播放和查询接口。 |

这些管理器大多被 `tests/host/` 中的测试直接覆盖。改规则时先读对应测试，改完一起跑。

## 本地 WiFi 配网组件：`local_components/esp-wifi-connect/`

这是一个上游 `78/esp-wifi-connect` v3.0.2 的本地 fork。`main/idf_component.yml` 通过 `override_path` 使用它；依赖键仍是 `78/esp-wifi-connect`，但本地文件夹简化为 `esp-wifi-connect`。**不要改 `managed_components/` 里的副本**，那是构建时下载/复制的生成目录。

| 文件 | 作用 |
|---|---|
| `README.md`、`LOCAL_CHANGES.md` | 上游说明与本项目改动说明。改组件前先看 `LOCAL_CHANGES.md`。 |
| `idf_component.yml` | 组件元数据（版本、上游地址、依赖）。 |
| `CMakeLists.txt` | 注册源文件和内嵌的配网 HTML。 |
| `wifi_manager.cc/.h` | WiFi 管理器总入口。 |
| `wifi_configuration_ap.cc/.h` | 配网热点模式、HTTP 服务、表单处理。 |
| `wifi_station.cc/.h` | 连接路由器。 |
| `ssid_manager.cc/.h` | 已保存 SSID 的管理。 |
| `dns_server.cc/.h` | 配网时 DNS 重定向。 |
| `wifi_provisioning_extension.h` | 给主项目扩展配网字段的回调接口（Validate / Commit）和退出后重启策略。 |
| `assets/wifi_configuration.html` | 配网页面的表单、说明和校验提示。 |
| `assets/wifi_configuration_done.html` | 配网完成页。 |
| `assets/ap*.png` | 组件文档使用的界面截图。 |
| `LICENSE` | 上游 MIT 许可证。 |

配网数据流：HTML 表单 → 组件收集字段 → 主项目的 `provisioning_validation.h` 校验 → `provisioning_config.cc` 写入 NVS。组件本身不保存天气/Memos 密钥。

这个组件的 `CMakeLists.txt` 明确列出了源文件；在组件中新增或改名的 `.cc` 需要同步登记。

## 主机测试：`tests/host/`

这些测试只验证不依赖 ESP-IDF 的纯规则，使用 C++17，不需要烧录设备，也不会进入固件或 Release ZIP。技术上可以把它们移出仓库、只在本地服务器保留，但不建议：它们体积很小（约 72KB），却能在发版前保护 Memos、天气和配网等最容易回归的规则；删除后其他维护者也无法再复现验证。

| 文件 | 覆盖内容 |
|---|---|
| `provisioning_validation_test.cpp` | 配网字段校验、地址规则、保留/更新密钥。 |
| `memos_text_test.cpp` | Memos 纯文本清理和多行换行保留。 |
| `memos_time_test.cpp` | RFC 3339 时间解析。 |
| `memos_clock_test.cpp` | 北京时间（UTC+8）转换。 |
| `memos_visibility_test.cpp` | 公开/非公开过滤。 |
| `memos_tracker_test.cpp` | 新增 Memos 检测。 |
| `memos_todo_test.cpp` | 编号拆分、时间提取、自动待办同步和过期、滚动规则。 |
| `weather_advice_test.cpp` | 穿衣建议规则。 |

所有测试可以一次编译运行：

```bash
for source in tests/host/*_test.cpp; do
  name=$(basename "$source" .cpp)
  g++ -std=c++17 -Wall -Wextra -Werror \
    -I main/boards/waveshare-s3-rlcd-4.2/managers \
    "$source" -o "/tmp/$name"
  "/tmp/$name"
done
```

建议：修改 Memos 文本/时间/待办、天气建议、配网校验时，同时补或更新对应测试。测试失败不要发布。

## 其他目录

### `partitions/`

- `partitions/v2/16m.csv`：16MB Flash 的分区表，定义 `nvs`、`otadata`、OTA 应用分区和 `assets` 资源分区。修改风险高，除非确实要调整 Flash 布局，否则不要动。

### `screenshots/`

- 给 README 使用的原始截图，包括主界面、Memos、天气、番茄钟，以及 Flash 下载工具的设置和烧录说明图。
- 官网使用的优化副本在 `site/assets/`，两者不是自动同步，需要时手动一起更新。

### `main/assets/`

- 固件内的提示音和语言音频资源（`common/`、`locales/zh-CN/`、`locales/en-US/`）。不是官网图片目录，也通常不需要改。

## 常见维护流程

### 流程 A：只改官网

1. 改 `site/index.html` 或 `site/assets/` 下文件。
2. 本地预览：`python -m http.server 8000 --directory site`，浏览器打开 `http://localhost:8000`。
3. 确认没有截图裂图、移动端溢出或错链；不要重新加入固定固件版本号。
4. 提交并推送到 `main`。
5. 打开 GitHub Actions，等待 **Deploy GitHub Pages** 成功。
6. 打开 <https://study.laowu.de/>，必要时强制刷新。

### 流程 B：修改固件功能

1. 先判断问题在哪一层：界面 → `*_ui.cc` / `custom_lcd_display.*`；Memos → `managers/memos_*`；天气 → `weather_*`；配网 → `local_components/esp-wifi-connect/` + `managers/provisioning_*`。
2. 在 `CHANGELOG.md` 的 `## 未发布` 下记录这次改动。
3. 如果这是要对外发布的新版本，先改根目录 `CMakeLists.txt` 的 `PROJECT_VER`。
4. 修改源码。若在 `main/` 的其他目录新增 `.cc` 源文件，要检查 `main/CMakeLists.txt` 的 `SOURCES`；板级目录内的 `.cc` 和 `managers/*.cc` 会自动收集。
5. 修改纯规则逻辑时同步更新 `tests/host/`，按上面的循环跑完所有测试。
6. 如需本地编译，按 README 的“方式二：本机 Docker 编译”或“方式三：本机 ESP-IDF 编译”执行。
7. 提交并推送到 `main`，再按流程 C 发布。推送本身不会自动发版。

### 流程 C：发布新固件

1. 确认要发布的版本号已写入根目录 `CMakeLists.txt` 的 `PROJECT_VER`。
2. 在 `CHANGELOG.md` 的 `## 未发布` 下写清本次改动。内部小标题用 `###`，不要在“未发布”内部再写 `##` 标题，否则提取到那里就结束。
3. 打开 GitHub Actions → **Build and Release ESP32 Firmware** → **Run workflow**。
4. 工作流会先构建、再创建 Release。标题格式为“版本号（UTC 构建时间）”，例如 `2.2.8（2026.12.28-044526）`；Release notes 来自“未发布”内容。
5. 发布成功后，工作流会把“未发布”内容移到对应版本标题下，并新建空的“未发布”，然后自动提交、推送。看到 `github-actions[bot]` 的提交是正常现象。
6. 本地执行 `git pull`；官网不需要改任何版本号。

如果“未发布”是空的，工作流会在构建前停止。不要为了绕过它去删检查，正确做法是先把本次改动写进 CHANGELOG。

### 流程 D：发布后检查

1. 看 Actions 的构建与 Release 步骤是否全部通过。
2. 打开 Releases，确认标题、说明和 ZIP 资产存在。
3. 打开官网 <https://study.laowu.de/>，确认“下载最新固件”指向 latest Release。
4. 本地 `git pull` 获取工作流自动提交的 CHANGELOG。
5. 如需复盘，检查 CHANGELOG 是否已归档。

### 流程 E：清理本地缓存

先确认当前改动已提交，且不需要保留本地编译产物，然后只删除生成物：

```bash
rm -rf build managed_components releases sdkconfig sdkconfig.old \
  dependencies.lock main/assets/lang_config.h main/mmap_generate_emoji.h \
  .cache dist tmp
```

不要用范围过大的清理命令误删源码；也不要在删除前使用 `git add -f` 把生成物提交进仓库。

## 版本号、Release 和官网的关系

- 固件版本号在根目录 `CMakeLists.txt`：`set(PROJECT_VER "...")`。
- Release 标签由工作流运行时生成：`YYYY.MM.DD-HHMMSS`（UTC）。
- Release 标题：`<PROJECT_VER>（<标签>）`。
- ZIP 文件名：`v<PROJECT_VER>_waveshare-s3-rlcd-4.2.zip`。
- Release notes：`CHANGELOG.md` 的 `## 未发布` 内容。
- 网站：**不显示版本号**，所有固件入口都指向 `releases/latest`，发版不需要更新官网。
- README 里仍有少量版本示例（例如 `v2.2.8_waveshare-s3-rlcd-4.2.zip` 和 Release 标题例子），它们是说明文字，不会影响构建；是否随版本手动更新由维护者决定。

## 最容易出错的地方

- 空“未发布”时运行发布：工作流会直接停止，这是有意设计。
- 把“未发布”里的分组写成二级标题 `##`：提取会在那里提前结束；内部请用 `###`。
- 只改 `PROJECT_VER` 而不写 CHANGELOG：仍不能发布；两者都要做。
- 直接改 `managed_components/` 或 `build/`：改动会在下次构建时被覆盖；本地组件改 `local_components/esp-wifi-connect/`。
- 把密钥/Token/私有地址写进源码或 `secret_config.h`：不要这样做；密钥只通过配网写入 NVS。
- 官网重新加入固定固件版本号：会增加每次发版的维护量，本项目已统一为最新固件入口。
- 改域名只改 `CNAME`：Actions 发布时还要改 GitHub Pages 自定义域名、DNS 和页面内所有 `study.laowu.de` 引用。
- 删除 `tests/host/`：会失去 Memos、天气、配网等核心规则的回归保护。它们不进入固件包，保留成本很低。
- 给 `main` 加分支保护但不放行 Actions：发布后自动归档 CHANGELOG 的推送可能失败。
- GitHub-hosted Actions 偶尔会排队；查看 Actions 页面和 GitHub 状态，不要因此反复改配置或频繁取消重试。

## 本地服务器上的额外文件

在本地构建服务器上，还可能看到：

- `.git/`：Git 历史，不要手动删除或修改。
- `.git/info/exclude`：本地排除清单，目前列有 `.github/ISSUE_TEMPLATE/`、上游 `README_ja.md`、`README_zh.md`、`main/audio/README.md`、gif/分区说明等上游参考文件。它们**不在 GitHub 仓库里**，不要当成本项目新增文件提交，除非你明确要接管它们。
- `.github/ISSUE_TEMPLATE/`、上游说明文档等本地参考文件；它们不属于本项目功能代码。

维护手册需要随目录结构一起更新：新增、删除或重命名关键文件后，请同步修改本文件和 README 的“项目结构”。
