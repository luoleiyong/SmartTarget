/**
 * config.h - 全局硬件引脚与参数配置
 *
 * 模块职责：
 *   - 定义限位开关阵列引脚映射（5 个环，共 15 个开关）
 *   - 定义 TFT ST7789 SPI 引脚
 *   - 定义 QHHCV2 TTS 模块 UART 引脚与波特率
 *   - 定义训练模式参数（射击次数、时限、冷却）
 *   - 定义 RGB565 颜色常量
 *
 * 硬件约束：
 *   - GPIO6 为 JTAG MTCK 引脚，不可用作输入（已从环 3 移除）
 *   - TTS 必须使用硬件 UART1，9600bps 8N1
 *   - 限位开关为 NO 接法，公共端 GND，内部上拉，触发=LOW
 */
#ifndef CONFIG_H
#define CONFIG_H

// ===== 限位开关阵列引脚（NO 接法，公共端 GND，内部上拉，触发=LOW）=====
// -1 表示该位置无开关
const int RING_PINS[5][4] = {
  {14, -1, -1, -1},        // 环1（中心，1个）：GPIO14
  {15, 16, -1, -1},        // 环2（2个）：GPIO15, GPIO16
  {17, 18, 21, 10},        // 环3（4个）：GPIO17, GPIO18, GPIO21, GPIO10（GPIO6 为 JTAG MTCK 引脚，不可用作输入）
  {38, 39, 40, 9},         // 环4（4个）：GPIO38, GPIO39, GPIO40, GPIO9
  {41, 42, 47, 48}         // 环5（最外，4个）：GPIO41, GPIO42, GPIO47, GPIO48
};
const int RING_COUNTS[5] = {1, 2, 4, 4, 4};   // 各环开关数量
const int RING_SCORES[5] = {10, 8, 6, 4, 2};  // 各环分值（环1=10...环5=2）
const int TOTAL_SWITCHES = 15;                 // 开关总数

// ===== TFT ST7789 1.54寸 240x240 SPI =====
const int TFT_CS   = 8;
const int TFT_DC   = 13;
const int TFT_RST  = 3;
const int TFT_MOSI = 5;
const int TFT_SCLK = 4;
const int TFT_BL   = 7;   // 背光，高电平点亮

// ===== 齐护 QHHCV2 文字转语音（硬件 UART1）=====
const int TTS_TX   = 1;   // ESP TX -> 模块 RX
const int TTS_RX   = 2;   // ESP RX <- 模块 TX
const long TTS_BAUD = 9600;

// ===== BOOT 键（用于进入配网模式，改名避免与 ESP32 核心 BOOT_PIN 宏冲突）=====
const int BTN_BOOT = 0;
const unsigned long BOOT_HOLD_MS = 3000;  // 长按 3 秒进入配网

// ===== 计分与历史 =====
const unsigned long COOLDOWN_MS = 400;     // 命中冷却时间
const int HIT_HISTORY_SIZE = 60;           // hitHistory 环形缓冲容量
const int MAX_PLAYERS = 20;                // 最大选手数

// ===== WiFi 配网 =====
const char AP_SSID[] = "智能弹弓靶环装置";
const char AP_PASS[] = "12345678";
const char MDNS_HOST[] = "smarttarget";    // smarttarget.local

// ===== Web 服务器 =====
// HTTP 与 WebSocket 共用端口 80（AsyncWebSocket 附加到同一 AsyncWebServer）
const int HTTP_PORT = 80;

// ===== 训练模式参数 =====
const int TRAINING_TOTAL_SHOTS = 10;        // 每轮训练射击次数
const unsigned long SHOT_TIME_LIMIT_MS = 5000; // 单次射击时限（5 秒）

// ===== 限位开关扫描参数 =====
const unsigned long DEBOUNCE_MS = 80;       // 候选触发需稳定持续的时长（ms）
const unsigned long COOLDOWN_MS_EXT = 800;  // 命中确认后冷却时长（ms，替代旧的 400ms）
const unsigned long SENSOR_SCAN_MS = 5;     // 传感器轮询周期（ms）

// ===== TFT 显示参数 =====
const unsigned long HIGHLIGHT_MS = 1500;    // 命中高亮提示显示时长（ms）

// ===== RGB565 颜色宏 =====
#define COLOR_BLACK       0x0000
#define COLOR_WHITE       0xFFFF
#define COLOR_RED         0xF800
#define COLOR_GREEN       0x07E0
#define COLOR_BLUE        0x001F
#define COLOR_YELLOW      0xFFE0
#define COLOR_GOLD        0xFD20
#define COLOR_CYAN        0x07FF
#define COLOR_DARK_BG     0x2104
#define COLOR_GRAY        0x8410
#define COLOR_TITLE_BG    0xB5B5   // 标题栏底色（暗金色）
#define COLOR_CARD_BG     0x0000   // 卡片底色（黑色）

#endif
