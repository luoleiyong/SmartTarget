# 智能弹弓靶环训练系统 操作手册

> 基于 ESP32-S3 的 5 环计分智能靶环训练装置  
> 适用固件版本：SmartTarget v1.x  
> 文档目标：硬件接线、烧录配网、训练操作、故障排查、二次开发一站式参考

---

## 目录

1. [项目简介](#1-项目简介)
2. [硬件清单](#2-硬件清单)
3. [接线指南](#3-接线指南)
4. [烧录步骤](#4-烧录步骤)
5. [首次配网](#5-首次配网)
6. [训练操作流程](#6-训练操作流程)
7. [TFT 屏幕状态说明](#7-tft-屏幕状态说明)
8. [语音播报列表](#8-语音播报列表)
9. [API 端点参考](#9-api-端点参考)
10. [常见故障排查](#10-常见故障排查)
11. [开发者说明](#11-开发者说明)
12. [开源许可](#12-开源许可)

---

## 1. 项目简介

### 1.1 系统功能概述

智能弹弓靶环训练系统是一套面向弹弓爱好者、射击教学场景与娱乐比赛活动的嵌入式训练装置。系统以 ESP32-S3 作为主控，结合 15 个分布式的限位开关阵列、TFT 彩屏、TTS 语音模块和 WebSocket 实时通信，提供完整的「命中采集 - 计分 - 显示 - 语音播报 - 数据导出」闭环。

弹丸击中靶环上任一限位开关后，系统立即识别命中的环号，按规则给出分值（环 1 中心 10 分，环 5 最外 2 分），并通过 TFT 屏幕高亮、TTS 语音播报和 WebSocket 推送同步反馈给现场与远程用户。配合独立的 `app.html` 网页训练界面，可在手机或电脑浏览器上实现多选手管理、命中分布可视化、训练记录持久化与 CSV 导出。

### 1.2 核心特性

- **5 环计分体系**：环 1（10 分）→ 环 5（2 分），共 15 个限位开关，覆盖整靶。
- **语音播报**：QHHCV2 TTS 模块实时播报命中环号、得分、训练进度、系统状态。
- **Web 训练界面**：独立 `app.html`，基于 localStorage 持久化，无需后端服务即可使用。
- **多人管理**：最多 20 名选手，可随时切换、撤销、清零，便于团队训练。
- **10 发一轮训练**：每轮 10 次射击，每次 5 秒时限，超时自动脱靶。
- **实时双端同步**：TFT 现场显示 + Web 远程显示，WebSocket 推送零延迟。
- **QR 码扫码接入**：TFT 直接绘制 QR 码，手机扫码即可打开训练界面。
- **数据导出**：内置 CSV 导出端点，自带 UTF-8 BOM，Excel 直接可读。

### 1.3 适用场景

- 弹弓业余训练与精度提升
- 射击教学示范与课堂演示
- 亲子娱乐比赛、团建活动
- 嵌入式教学示例（ESP32 + WebSocket + TFT + TTS 综合应用）

---

## 2. 硬件清单

| 序号 | 组件名称 | 数量 | 规格 / 型号 | 用途 |
|------|----------|------|-------------|------|
| 1 | 主控板 | 1 | ESP32-S3 Dev Module（带 4MB Flash） | 系统主控、WiFi、WebSocket、扫描传感器 |
| 2 | TFT 显示屏 | 1 | 1.54 寸 ST7789 240×240 SPI | 现场状态显示、QR 码、得分面板 |
| 3 | TTS 语音模块 | 1 | 齐护 QHHCV2 文字转语音 | 中文语音播报 |
| 4 | 音频功放模块 | 1 | MAX98357A I2S | 驱动喇叭（按 QHHCV2 接线方案选配） |
| 5 | 喇叭 | 1 | 4Ω 3W 全频 | 语音输出 |
| 6 | 限位开关 | 15 | 3D 打印机微动开关模块（NO 接法） | 命中检测 |
| 7 | 上拉电阻 | 15 | 10kΩ 1/4W（若未使用内部上拉则需外加） | 开关电平稳定 |
| 8 | 电源 | 1 | 5V 2A USB 或独立电源 | 全系统供电；QHHCV2 推荐独立供电 |
| 9 | 滤波电容 | 各 1 | 470μF 电解 + 0.1μF 陶瓷 | TTS 模块供电稳定（强烈建议） |
| 10 | 杜邦线 / 焊接线 | 若干 | 母对母、公对母、公对公 | 接线连接 |
| 11 | 靶环面板 | 1 | 5 环结构（自研或 3D 打印） | 承载限位开关阵列 |
| 12 | USB Type-C 数据线 | 1 | 可传输数据 | 烧录与供电 |

> 限位开关总数为 13 个（环 1×1 + 环 2×2 + 环 3×4 + 环 4×4 + 环 5×4 = 15，环 3 中 GPIO6 受 JTAG 占用，实际可用 13 路）。

---

## 3. 接线指南

### 3.1 限位开关接线表

所有开关采用 **NO（常开）接法**，公共端接 **GND**，触发时输入为 LOW，ESP32 内部上拉启用。

| 环号 | 分值 | ESP32-S3 引脚 | 数量 | 接线说明 |
|------|------|---------------|------|----------|
| 环 1（中心） | 10 | GPIO14 | 1 | NO → GPIO14，COM → GND |
| 环 2 | 8 | GPIO15、GPIO16 | 2 | NO → GPIO15/16，COM → GND |
| 环 3 | 6 | GPIO17、GPIO18、GPIO21、GPIO10 | 4 | NO → 对应 GPIO，COM → GND |
| 环 4 | 4 | GPIO38、GPIO39、GPIO40、GPIO9 | 4 | NO → 对应 GPIO，COM → GND |
| 环 5（最外） | 2 | GPIO41、GPIO42、GPIO47、GPIO48 | 4 | NO → 对应 GPIO，COM → GND |

> 注意：原设计环 3 第 4 路占用 GPIO6（JTAG MTCK），不可作为输入，已改用 GPIO10 替代。切勿将任何限位开关接到 GPIO6，否则启动或下载会异常。

### 3.2 TFT ST7789 接线表

| TFT 引脚 | ESP32-S3 引脚 | 说明 |
|----------|---------------|------|
| CS | GPIO8 | 片选 |
| DC | GPIO13 | 数据/命令选择 |
| RST | GPIO3 | 复位 |
| MOSI (SDA) | GPIO5 | SPI 主出从入 |
| SCLK (CLK) | GPIO4 | SPI 时钟 |
| BL / LED | GPIO7 | 背光（高电平点亮） |
| VCC | 3V3 | 3.3V 供电 |
| GND | GND | 公共地 |

### 3.3 QHHCV2 TTS 模块接线表

| TTS 模块引脚 | ESP32-S3 引脚 | 说明 |
|--------------|---------------|------|
| RX | GPIO1 | ESP TX → 模块 RX（9600bps 8N1） |
| TX | GPIO2 | 模块 TX → ESP RX |
| VCC | 5V | 推荐 5V 独立供电 |
| GND | GND | 公共地 |

> 若使用 MAX98357A 功放，按 QHHCV2 模块官方文档的 I2S 接线规范连接。

### 3.4 BOOT 按键

| 按键 | ESP32-S3 引脚 | 说明 |
|------|---------------|------|
| BOOT（板载） | GPIO0 | 长按 3 秒清除配网，进入 AP 模式 |

### 3.5 电源要求

- ESP32-S3 与 TFT 可共用 USB 5V 供电，TFT VCC 接 3V3。
- **QHHCV2 TTS 模块必须独立 5V 供电**，或与主控共 5V 时在 VCC 与 GND 之间并联 **470μF 电解电容 + 0.1μF 陶瓷电容**，否则播报时电流冲击会导致断音或复位。
- 所有模块 **GND 必须共地**，否则串口与 SPI 通信异常。

### 3.6 接线注意事项

1. **公共端统一接 GND**：15 个限位开关的 COM 端并联后接 ESP32-S3 GND。
2. **GPIO6 禁用**：该引脚为 JTAG MTCK，启动与下载时会受影响，任何模块都不要接到此引脚。
3. **内部上拉依赖**：代码启用内部上拉（INPUT_PULLUP），若布线较长或干扰大，请外接 10kΩ 上拉电阻到 3V3。
4. **TFT 极性反转**：ST7789 上电后若出现白屏或残影，需在初始化后调用 `tft.invertDisplay(true)`，已在固件中默认开启。
5. **TTS TX/RX 交叉**：模块 RX 接 ESP TX（GPIO1），模块 TX 接 ESP RX（GPIO2），切勿同向连接。
6. **线材选型**：限位开关到主控的信号线长度建议 ≤ 30cm，长距离请使用屏蔽线或加施密特触发器。

---

## 4. 烧录步骤

### 4.1 安装 Arduino IDE

1. 访问 [https://www.arduino.cc/en/software](https://www.arduino.cc/en/software) 下载 Arduino IDE 2.x。
2. 默认安装即可，无需额外驱动（ESP32-S3 USB CDC 免驱）。

### 4.2 添加 ESP32 板支持

1. 打开 Arduino IDE → `文件` → `首选项`。
2. 在「附加开发板管理器 URL」中填入：
   ```
   https://espressif.github.io/arduino-esp32/package_esp32_index.json
   ```
3. `工具` → `开发板` → `开发板管理器`，搜索 `esp32`，安装 `esp32 by Espressif Systems`（版本 ≥ 2.0.17）。

### 4.3 安装依赖库

`工具` → `管理库`，依次搜索并安装：

| 库名 | 用途 |
|------|------|
| Adafruit ST7735 and ST7789 Library | TFT 驱动 |
| Adafruit GFX Library | 图形绘制基础 |
| U8g2_for_Adafruit_GFX | 中文字库渲染 |
| ESPAsyncWebServer | 异步 HTTP + WebSocket 服务器 |
| AsyncTCP | ESPAsyncWebServer 依赖 |
| ArduinoJson | JSON 序列化与解析 |
| QRCode by Richard Moore | QR 码生成（Project Nayuki 移植版） |

> 项目目录已自带 `qrcode.c/.h`，可直接编译，无需额外安装 QRCode 库；若使用项目自带版本，请勿重复 include。

### 4.4 开发板配置

`工具` 菜单按下表设置：

| 选项 | 推荐值 |
|------|--------|
| 开发板 | ESP32S3 Dev Module |
| USB CDC On Boot | Enabled |
| Flash Size | 4MB |
| Partition Scheme | Default 4MB with spiffs |
| Upload Mode | UART0 / Hardware CDC |
| Upload Speed | 921600 |
| Port | 选择对应 COM 端口 |

### 4.5 上传 SmartTarget.ino

1. 用 Arduino IDE 打开 `smarttarget/SmartTarget.ino`。
2. 确认 `config.h` 引脚与硬件一致。
3. 点击「上传」按钮，等待编译与烧录完成。
4. 上电后 TFT 显示启动界面与配网指引。

### 4.6 上传 app.html

提供两种方式：

**方式 A：通过 SPIFFS 上传（推荐）**

1. 使用 [arduino-esp32fs-plugin](https://github.com/me-no-dev/arduino-esp32fs-plugin) 或 [ESP32 Sketch Data Uploader](https://github.com/lorol/arduino-esp32fs-plugin)。
2. 在工程目录下创建 `data/` 子目录，将 `app.html` 放入其中。
3. `工具` → `ESP32 Sketch Data Upload` 上传文件系统。
4. 重启设备，浏览器访问 `http://设备IP/` 即可直接打开 app.html。

**方式 B：本地浏览器打开**

1. 将 `app.html` 复制到手机或电脑本地。
2. 双击用浏览器打开。
3. 在界面内输入设备 IP 连接。

---

## 5. 首次配网

### 5.1 自动进入 AP 模式

设备首次上电时，由于尚未保存 WiFi 凭据（或 STA 连接失败），会自动进入 **AP 配网模式**。TFT 屏幕显示 4 步操作指引，TTS 播报「进入配网模式」。

### 5.2 配网步骤

1. 手机打开 WiFi 设置，搜索并连接：
   - **SSID**：`智能弹弓靶环装置`
   - **密码**：`12345678`
2. 连接成功后，打开手机浏览器，地址栏输入：
   ```
   http://192.168.4.1
   ```
3. 页面加载后，会自动扫描周边 WiFi。在下拉列表中选择家庭 WiFi，输入密码。
4. 点击「保存并连接」，设备会将凭据写入 NVS，自动重启并连接到家庭 WiFi。
5. 连接成功后 TFT 显示设备 IP 与 QR 码，TTS 播报「WiFi 已连接」与 IP 地址。

### 5.3 清除配网

如需重新配网：

- 长按板载 **BOOT** 按键 3 秒以上，TTS 播报「进入配网模式」，设备清除已存凭据并重启进入 AP 模式。

---

## 6. 训练操作流程

### 6.1 准备

1. 设备上电完成配网，TFT 显示 QR 码与 IP。
2. 手机或电脑与设备处于同一局域网。
3. 浏览器打开 `app.html`（本地或 `http://设备IP/`）。

### 6.2 连接设备

1. 在 app.html 顶部输入框输入设备 IP（或扫描 TFT 上的 QR 码自动填入）。
2. 点击「连接」按钮，界面顶部出现绿色「已连接」状态。
3. WebSocket 连接建立，设备状态实时同步到网页。

### 6.3 选手管理

1. 在「选手」区域点击「添加选手」，输入姓名（最多 20 名）。
2. 点击选手卡片切换当前训练选手，TFT 同步显示。
3. 可随时点击「撤销」撤销最近一次命中，或「清零」清空当前选手成绩。

### 6.4 开始训练

1. 点击「开始训练」按钮，TTS 播报「训练开始」。
2. TFT 与 app.html 显示当前轮次、倒计时、各环命中统计。
3. 每轮 **10 次射击**，每次 **5 秒时限**，倒计时归零记为脱靶。
4. 弹丸命中限位开关后：
   - TFT 高亮显示命中环号与得分。
   - TTS 播报「第 N 环命中，得 N 分」。
   - app.html 命中分布图同步高亮对应环。
5. 训练结束（10 次完成或手动结束）：
   - TTS 播报「训练结束，总分 N 分，命中 N 次」。
   - app.html 显示总分、命中数、脱靶数与命中分布。

### 6.5 数据导出

- 在 app.html 点击「导出 CSV」或访问 `http://设备IP/api/export.csv`。
- CSV 文件含 UTF-8 BOM，Excel 直接双击即可正确显示中文。

---

## 7. TFT 屏幕状态说明

### 7.1 启动界面

- 顶部：品牌标识「智能弹弓靶环训练系统」常驻显示。
- 底部状态行：依次显示「系统启动中」→「正在连接 WiFi」→「WiFi 已连接」→「IP: xxx.xxx.xxx.xxx」→「等待客户端」。

### 7.2 QR 码页

- 设备联网成功后切换至 QR 码页。
- 中央绘制 240×240 适配的 QR 码，内容为 `http://设备IP/`。
- 底部显示 IP 与 SSID 提示。

### 7.3 信息页

训练或待机时显示信息页：

- 顶部：当前选手姓名 + 轮次（如「张三 · 第 3/10 发」）。
- 中部：当前总分（大字号）+ 倒计时（5 秒环形进度）。
- 下部：各环命中统计柱状图（环 1 → 环 5 分行显示数量）。
- 命中高亮：命中后 1.5 秒内对应环号高亮闪烁。

### 7.4 配网页

未联网时显示配网页，4 步操作指引：

1. 连接 WiFi「智能弹弓靶环装置」。
2. 密码：12345678。
3. 浏览器访问 192.168.4.1。
4. 选择家庭 WiFi 并输入密码。

---

## 8. 语音播报列表

### 8.1 系统启动相关

| 时机 | 播报内容 |
|------|----------|
| 上电启动 | 系统启动中 |
| 开始连 WiFi | 正在连接 WiFi |
| WiFi 连接成功 | WiFi 已连接 |
| 获取到 IP | 设备 IP 是 xxx 点 xxx 点 xxx 点 xxx |
| 等待客户端 | 等待客户端连接 |

### 8.2 命中播报

| 时机 | 播报内容 |
|------|----------|
| 命中环 1 | 第 1 环命中，得 10 分 |
| 命中环 2 | 第 2 环命中，得 8 分 |
| 命中环 3 | 第 3 环命中，得 6 分 |
| 命中环 4 | 第 4 环命中，得 4 分 |
| 命中环 5 | 第 5 环命中，得 2 分 |

### 8.3 训练相关

| 时机 | 播报内容 |
|------|----------|
| 开始训练 | 训练开始 |
| 进入下一次射击 | 第 N 次射击 |
| 训练完成 | 训练结束 |
| 训练结束总分 | 总分 N 分 |
| 训练结束命中数 | 命中 N 次 |

### 8.4 配网相关

| 时机 | 播报内容 |
|------|----------|
| 进入 AP 模式 | 进入配网模式 |

### 8.5 故障相关

| 时机 | 播报内容 |
|------|----------|
| 单次射击超时未命中 | 第 N 次脱靶 |

---

## 9. API 端点参考

设备开启 HTTP 与 WebSocket 服务，端口均为 **80**。

### 9.1 HTTP API

| 方法 | 路径 | 功能 | 参数 |
|------|------|------|------|
| GET | `/` | 连接页 HTML（含 app.html 或引导页） | - |
| GET | `/api/info` | 设备信息（版本、IP、SSID） | - |
| GET | `/qr` | QR 码 SVG | - |
| GET | `/api/ping` | 连通性测试，返回 `{"ok":true}` | - |
| GET | `/api/state` | 完整状态 JSON（选手、得分、轮次、训练状态） | - |
| GET | `/api/players` | 选手列表 | - |
| POST | `/api/player` | 添加/切换选手 | `name`、可选 `index` |
| POST | `/api/undo` | 撤销最近一次命中 | - |
| POST | `/api/reset` | 清零当前选手成绩 | - |
| POST | `/api/clearAll` | 清空所有选手 | - |
| POST | `/api/train/start` | 开始训练 | - |
| POST | `/api/train/finish` | 结束训练 | - |
| GET | `/api/export.csv` | 导出 CSV（含 UTF-8 BOM） | - |

### 9.2 WebSocket

```
ws://设备IP/ws
```

服务端推送的事件类型包括：

- `state`：完整状态变更推送。
- `hit`：单次命中事件（含环号、得分、轮次）。
- `player_switched`：选手切换。
- `train_start` / `train_finish`：训练生命周期。

客户端可发送 `{"cmd":"ping"}` 进行心跳，服务端响应 `{"cmd":"pong"}`。

### 9.3 调用示例

```bash
# 获取状态
curl http://192.168.1.100/api/state

# 添加选手
curl -X POST http://192.168.1.100/api/player -d "name=张三"

# 开始训练
curl -X POST http://192.168.1.100/api/train/start

# 导出 CSV
curl -o result.csv http://192.168.1.100/api/export.csv
```

---

## 10. 常见故障排查

| 现象 | 可能原因 | 解决方法 |
|------|---------|---------|
| TFT 白屏 | SPI 引脚错接 / 反转模式未开 | 检查 SPI 接线，确认代码中 `invertDisplay(true)` |
| TFT 残影 | ST7789 极性反转未启用 | 在 `tft.init()` 后添加 `tft.invertDisplay(true)` |
| 中文显示缺失 | 字库覆盖不全 | 使用 `u8g2_font_wqy12_t_gb2312a` 字体，或扩展字库 |
| TTS 断音 | 供电不足 | 独立 5V 供电，或在 VCC/GND 之间加 470μF+0.1μF 电容 |
| TTS 完全无声 | UART 接线反 | 检查 TX/RX 交叉（ESP TX → 模块 RX） |
| 持续误报环 3 | GPIO6 与 JTAG 冲突 | 改用 GPIO10，已在 `config.h` 中默认配置 |
| WiFi 连不上 | 凭据错误或路由器频段不对 | 长按 BOOT 3 秒清除配网；确认连接 2.4GHz 频段 |
| app.html 连接失败 | 防火墙拦截 / IP 变更 | 关闭电脑防火墙，确认 TFT 显示的 IP 与浏览器输入一致 |
| WebSocket 立即断开 | async_tcp 异常或回调阻塞 | 检查 WebSocket 回调中是否调用 `delay()`，移除阻塞代码 |
| CSV 中文乱码 | Excel 默认编码问题 | 已添加 UTF-8 BOM，用 Excel「UTF-8」格式打开 |
| 限位开关不触发 | 接线松动或 COM 未接 GND | 检查 NO/COM 接线，确认 COM 共地 |
| 命中延迟过大 | 冷却时间过长 | 调整 `config.h` 中 `COOLDOWN_MS_EXT`（默认 800ms） |

---

## 11. 开发者说明

### 11.1 项目目录结构

```
smarttarget/
├── SmartTarget.ino      # 主程序入口
├── config.h             # 引脚映射与全局参数
├── hit_detector.cpp/.h  # 限位开关扫描与命中检测
├── tft_display.cpp/.h   # TFT 显示与状态机
├── qhhc_tts.cpp/.h      # QHHCV2 TTS 语音播报封装
├── QHHCV2.cpp/.h        # QHHCV2 协议底层驱动
├── wifi_manager.cpp/.h  # WiFi 连接与 AP 配网
├── web_server.cpp/.h    # HTTP + WebSocket 服务
├── qrcode.c/.h          # QR 码生成（Project Nayuki）
├── app.html             # 网页训练界面（独立可部署）
└── f57b11f5a933454409285e5478bd1ef0.png  # 资源图
```

### 11.2 模块依赖关系

```
SmartTarget.ino
   ├── config.h             （全局配置）
   ├── hit_detector         ← 依赖 config.h
   ├── tft_display          ← 依赖 config.h、qrcode
   ├── qhhc_tts / QHHCV2    ← 依赖 config.h
   ├── wifi_manager         ← 依赖 config.h
   └── web_server           ← 依赖以上所有模块，提供 HTTP/WS 接口
                               ↑
                            app.html （浏览器端，通过 WebSocket 交互）
```

### 11.3 编译烧录命令（arduino-cli 示例）

```bash
# 安装 ESP32 核心
arduino-cli core install esp32:esp32

# 编译
arduino-cli compile --fqbn esp32:esp32:esp32s3 \
  --board-options "USB CDC On Boot=Enabled,FlashSize=4MB" \
  smarttarget/SmartTarget.ino

# 烧录（COM3 替换为实际端口）
arduino-cli upload -p COM3 --fqbn esp32:esp32:esp32s3 \
  smarttarget/SmartTarget.ino

# 上传 SPIFFS 数据（需先安装 esp32fs 工具或使用 mkspiffs）
# 见 https://github.com/lorol/arduino-esp32fs-plugin
```

### 11.4 二次开发指引

#### 添加新语音

1. 在 `qhhc_tts.cpp` 中新增 `void TTS_Speak_NewPhrase()` 函数。
2. 调用 `QHHCV2.sendText("新短语");` 发送给模块。
3. 在 `SmartTarget.ino` 相应事件处调用。

#### 修改 UI

- TFT 侧：编辑 `tft_display.cpp`，使用 `Adafruit_GFX` API 绘制。
- Web 侧：编辑 `app.html`，单文件包含 HTML/CSS/JS，可直接双击预览。

#### 扩展选手数

1. 修改 `config.h` 中 `MAX_PLAYERS` 常量。
2. 重新编译烧录。

#### 调整训练参数

- 修改 `config.h`：
  - `TRAINING_TOTAL_SHOTS`：每轮射击次数。
  - `SHOT_TIME_LIMIT_MS`：单次射击时限（毫秒）。
  - `COOLDOWN_MS_EXT`：命中冷却时长（毫秒）。

#### 添加新 API

1. 在 `web_server.cpp` 的 `setupWebServer()` 中注册路由：
   ```cpp
   server.on("/api/custom", HTTP_GET, [](AsyncWebServerRequest *req){
     req->send(200, "application/json", "{\"ok\":true}");
   });
   ```
2. 如需推送 WebSocket 事件，调用 `ws.textAll(jsonString)`。

---

## 12. 开源许可

### 12.1 项目许可

本项目源代码采用 **MIT License** 开源，任何个人、教育机构、商业组织可自由使用、修改、分发，请在副本中保留原作者署名与许可声明。

### 12.2 第三方库致谢

| 库名 | 作者 / 组织 | 许可证 |
|------|-------------|--------|
| Adafruit ST7735 and ST7789 Library | Adafruit Industries | BSD |
| Adafruit GFX Library | Adafruit Industries | BSD |
| U8g2 / U8g2_for_Adafruit_GFX | Oliver Kraus (olikraus) | BSD-2-Clause |
| ESPAsyncWebServer | Hristo Gochkov (me-no-dev) | LGPL-3.0 |
| AsyncTCP | Hristo Gochkov (me-no-dev) | LGPL-3.0 |
| ArduinoJson | Benoît Blanchon | MIT |
| QR Code (Project Nayuki) | Project Nayuki | MIT |
| QHHCV2 TTS 协议参考 | 齐护科技 (QHHCV2) | 厂商提供 |

特此致谢以上开源项目与厂商对嵌入式社区的贡献。

---

## 附录 A：版本历史

| 版本 | 日期 | 主要变更 |
|------|------|---------|
| v1.0 | 初始版本 | 5 环计分、WiFi 配网、WebSocket、TTS、TFT、app.html |

## 附录 B：默认参数速查

| 参数 | 默认值 | 配置位置 |
|------|--------|----------|
| AP SSID | 智能弹弓靶环装置 | `config.h` |
| AP 密码 | 12345678 | `config.h` |
| HTTP 端口 | 80 | `config.h` |
| mDNS 主机名 | smarttarget | `config.h` |
| 训练总射击数 | 10 | `config.h` |
| 单次射击时限 | 5000 ms | `config.h` |
| 命中冷却 | 800 ms | `config.h` |
| 去抖时长 | 80 ms | `config.h` |
| 最大选手数 | 20 | `config.h` |
| TTS 波特率 | 9600 bps | `config.h` |

---

*文档结束*
