/**
 * tft_display.cpp - TFT ST7789 显示模块实现
 *
 * 实现要点：
 *   - 全部文字走 U8g2（不混用 GFX print），避免中文渲染冲突
 *   - 双字体：u8g2（12px 普通）、u8g2_large（16px 大字，用于得分/倒计时）
 *   - FontMode(0) 不透明模式，避免重绘残留
 *   - invertDisplay(true) 消除 ST7789 1.54 寸残影
 *   - 增量刷新：showMessage()/updateBootStatus()/updateCountdown() 仅擦除局部区域
 *
 * 依赖：Adafruit_ST7789, Adafruit_GFX, U8g2_for_Adafruit_GFX, qrcode
 */
// ST7789 240x240 — 全部文字走 U8g2（不混用 GFX print），卡片式 UI
#include "config.h"
#include "tft_display.h"
#include <SPI.h>
#include <Adafruit_ST7789.h>
#include <Adafruit_GFX.h>
#include <U8g2_for_Adafruit_GFX.h>
#include "qrcode.h"

static Adafruit_ST7789 _tft = Adafruit_ST7789(TFT_CS, TFT_DC, TFT_RST);
static U8G2_FOR_ADAFRUIT_GFX u8g2;
static U8G2_FOR_ADAFRUIT_GFX u8g2_large;  // 16px 大字体
TftDisplay tft;

static const int TFT_W = 240, TFT_H = 240;

// ---- 统一文字渲染（中文+数字均走 U8g2，避免 GFX 冲突）----
void TftDisplay::drawCN(int x, int y, const char* text, uint16_t fg, uint16_t bg, bool useLarge) {
    U8G2_FOR_ADAFRUIT_GFX& g = useLarge ? u8g2_large : u8g2;
    g.setForegroundColor(fg);
    g.setBackgroundColor(bg);
    g.setCursor(x, y + g.getFontAscent());
    g.print(text);
}

// ---- 绘制矩形卡片框 ----
static void _drawCard(int y, int h, uint16_t bg) {
    _tft.fillRect(0, y, TFT_W, h, bg);
    _tft.drawFastHLine(0, y, TFT_W, COLOR_GOLD);
    _tft.drawFastHLine(0, y + h, TFT_W, COLOR_GOLD);
}

// ==================== 初始化 ====================
void TftDisplay::init() {
    pinMode(TFT_BL, OUTPUT);
    digitalWrite(TFT_BL, HIGH);
    delay(100);

    pinMode(TFT_CS, OUTPUT);    digitalWrite(TFT_CS, HIGH);
    pinMode(TFT_DC, OUTPUT);    digitalWrite(TFT_DC, HIGH);
    pinMode(TFT_RST, OUTPUT);   digitalWrite(TFT_RST, HIGH);
    delay(100);

    digitalWrite(TFT_RST, LOW);  delay(100);
    digitalWrite(TFT_RST, HIGH); delay(100);

    SPI.begin(TFT_SCLK, -1, TFT_MOSI, TFT_CS);
    _tft.init(240, 240);
    _tft.setSPISpeed(40000000);
    _tft.setRotation(0);
    _tft.invertDisplay(true);   // ST7789 1.54寸需要反转，否则残影
    _tft.fillScreen(COLOR_DARK_BG);

    u8g2.begin(_tft);
    u8g2.setFont(u8g2_font_wqy12_t_gb2312a);  // GB2312 一级字库（3755 常用汉字）
    u8g2.setFontMode(0);  // 不透明
    u8g2_large.begin(_tft);
    u8g2_large.setFont(u8g2_font_wqy16_t_gb2312a);  // 16px GB2312 一级字库
    u8g2_large.setFontMode(0);  // 不透明
}

void TftDisplay::clearScreen() {
    _tft.fillScreen(COLOR_DARK_BG);
}

// ==================== QR 码页 ====================
void TftDisplay::drawQRPage(const char* ip) {
    _tft.fillScreen(COLOR_DARK_BG);

    // ==== 顶部标题栏 (y=0~28) ====
    _tft.fillRect(0, 0, TFT_W, 28, COLOR_TITLE_BG);
    drawCN(72, 8, "智能靶环训练装置", COLOR_WHITE, COLOR_TITLE_BG);
    _tft.drawFastHLine(0, 28, TFT_W, COLOR_GOLD);

    // ==== QR 码区域 (y=34~154) ====
    const uint8_t V = 4; const int S = 3, Q = 3;
    uint16_t bl = qrcode_getBufferSize(V);
    uint8_t* m = (uint8_t*)malloc(bl);
    if (m) {
        QRCode qr;
        if (qrcode_initText(&qr, m, V, ECC_MEDIUM, ip) == 0) {
            int dim = qr.size + Q * 2, px = dim * S;
            int qx = (TFT_W - px) / 2, qy = 36;
            _tft.fillRect(qx, qy, px, px, COLOR_WHITE);
            for (uint8_t ry = 0; ry < qr.size; ry++)
                for (uint8_t rx = 0; rx < qr.size; rx++)
                    if (qrcode_getModule(&qr, rx, ry))
                        _tft.fillRect(qx + (rx + Q) * S, qy + (ry + Q) * S, S, S, COLOR_BLACK);
        }
        free(m);
    }

    // ==== 底部信息区 (y=160~240) ====
    _tft.drawFastHLine(0, 160, TFT_W, COLOR_GOLD);
    drawCN(84, 166, "扫码连接设备", COLOR_CYAN, COLOR_DARK_BG);
    drawCN(40, 186, "IP:", COLOR_GREEN, COLOR_DARK_BG);
    drawCN(68, 186, ip, COLOR_GREEN, COLOR_DARK_BG);
    drawCN(40, 210, "或浏览器打开 app.html", COLOR_GRAY, COLOR_DARK_BG);
}

// ==================== 信息页（卡片式布局，全 U8g2 文字）====================
void TftDisplay::drawInfoPage(const char* player, int score, int shot, int totalShots, int secLeft, const int ringCounts[5]) {
    _tft.fillScreen(COLOR_DARK_BG);
    char buf[32];

    // ==== 卡片1：选手 (y=0~40) ====
    _drawCard(0, 40, COLOR_CARD_BG);
    drawCN(20, 14, "选手：", COLOR_GOLD, COLOR_CARD_BG);
    drawCN(76, 14, player, COLOR_WHITE, COLOR_CARD_BG);

    // ==== 卡片2：得分 (y=45~110) ====
    _drawCard(45, 65, COLOR_CARD_BG);
    drawCN(20, 60, "得分：", COLOR_GOLD, COLOR_CARD_BG);
    snprintf(buf, sizeof(buf), "%d", score);
    drawCN(90, 60, buf, COLOR_CYAN, COLOR_CARD_BG, true);  // 16px 大字

    // ==== 卡片3：轮次 (y=115~160) ====
    _drawCard(115, 45, COLOR_CARD_BG);
    drawCN(20, 131, "轮次：", COLOR_GOLD, COLOR_CARD_BG);
    snprintf(buf, sizeof(buf), "%d/%d", shot, totalShots);
    drawCN(90, 131, buf, COLOR_WHITE, COLOR_CARD_BG);

    // ==== 卡片4：倒计时 (y=165~205) ====
    _drawCard(165, 40, COLOR_CARD_BG);
    drawCN(20, 179, "倒计时：", COLOR_GOLD, COLOR_CARD_BG);
    updateCountdown(secLeft);

    // ==== 底部统计栏 (y=210~240) ====
    _tft.drawFastHLine(0, 210, TFT_W, COLOR_GOLD);
    snprintf(buf, sizeof(buf), "1:%d 2:%d 3:%d 4:%d 5:%d",
             ringCounts[0], ringCounts[1], ringCounts[2], ringCounts[3], ringCounts[4]);
    // U8g2 中文字体下每字符约 6px，19字符 ≈ 114px，左对齐避免右侧被截断
    drawCN(20, 218, buf, COLOR_GRAY, COLOR_DARK_BG);
}

// ==================== 轻量更新：仅刷新倒计时数字 ====================
void TftDisplay::updateCountdown(int secLeft) {
    char buf[4];
    snprintf(buf, sizeof(buf), "%d", secLeft);
    _tft.fillRect(90, 175, 150, 30, COLOR_CARD_BG);  // 擦除旧数字
    drawCN(90, 179, buf, secLeft <= 2 ? COLOR_RED : COLOR_GREEN, COLOR_CARD_BG, true);  // 16px 大字
}

// ==================== 配网页 ====================
void TftDisplay::drawConfigPage(const char* apSSID) {
    _tft.fillScreen(COLOR_DARK_BG);
    drawCN(20, 8, "【配网模式】", COLOR_RED, COLOR_DARK_BG);
    drawCN(20, 32, "智能靶环训练装置", COLOR_GOLD, COLOR_DARK_BG);
    _tft.drawFastHLine(0, 52, TFT_W, COLOR_GOLD);
    drawCN(20, 66, "1. 连接 WiFi:", COLOR_WHITE, COLOR_DARK_BG);
    drawCN(20, 88, apSSID, COLOR_YELLOW, COLOR_DARK_BG);
    drawCN(20, 112, "2. 打开浏览器:", COLOR_WHITE, COLOR_DARK_BG);
    drawCN(20, 134, "http://192.168.4.1", COLOR_GREEN, COLOR_DARK_BG);
    drawCN(20, 160, "3. 选择 WiFi 输入密码", COLOR_GRAY, COLOR_DARK_BG);
    drawCN(20, 184, "4. 设备将自动重启", COLOR_CYAN, COLOR_DARK_BG);
}

// ==================== 启动界面（品牌常驻 + 状态行） ====================
void TftDisplay::drawBootScreen() {
    _tft.fillScreen(COLOR_DARK_BG);

    // 顶部标题栏 (y=0~28)
    _tft.fillRect(0, 0, TFT_W, 28, COLOR_TITLE_BG);
    drawCN(72, 8, "智能靶环训练装置", COLOR_WHITE, COLOR_TITLE_BG);
    _tft.drawFastHLine(0, 28, TFT_W, COLOR_GOLD);

    // 居中品牌名 (y=60~130)
    drawCN(48, 72, "智能弹弓靶环", COLOR_GOLD, COLOR_DARK_BG);
    drawCN(60, 96, "训练装置", COLOR_GOLD, COLOR_DARK_BG);

    // 分隔线
    _tft.drawFastHLine(60, 136, 120, COLOR_GRAY);

    // 底部状态行区域 (y=155~200)
    _tft.fillRect(0, 155, TFT_W, 50, COLOR_DARK_BG);
}

void TftDisplay::updateBootStatus(const char* text) {
    // 仅擦除状态行区域（y=155~195），保留标题栏和品牌区
    _tft.fillRect(0, 155, TFT_W, 45, COLOR_DARK_BG);
    // 居中显示状态文字
    int textLen = strlen(text);
    int x = (TFT_W - textLen * 12) / 2; // 12px 中文字符近似宽度
    if (x < 10) x = 10;
    drawCN(x, 165, text, COLOR_WHITE, COLOR_DARK_BG);
}

// ==================== 通用消息显示（增量刷新，不清全屏）====================
void TftDisplay::showMessage(const char* l1, const char* l2) {
    // 不清全屏，直接覆盖绘制区域
    _tft.fillRect(0, 60, TFT_W, 120, COLOR_DARK_BG);
    drawCN(20, 85, l1, COLOR_WHITE, COLOR_DARK_BG);
    if (l2 && l2[0]) drawCN(20, 115, l2, COLOR_WHITE, COLOR_DARK_BG);
}
