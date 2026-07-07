/**
 * tft_display.h - TFT ST7789 显示模块接口
 *
 * 模块职责：
 *   - 1.54 寸 240x240 ST7789 SPI 屏幕驱动
 *   - U8g2 中文字体渲染（gb2312a 一级字库，3755 字）
 *   - 卡片式 UI 布局（QR 页 / 信息页 / 配网页 / 启动页）
 *
 * 关键 API：
 *   - init(): 初始化 SPI + ST7789 + U8g2 双字体
 *   - drawBootScreen()/updateBootStatus(): 启动界面
 *   - drawQRPage(ip): 扫码连接页
 *   - drawInfoPage(...): 训练信息页（选手/得分/轮次/倒计时/各环统计）
 *   - updateCountdown(secLeft): 轻量刷新倒计时数字
 *
 * 硬件：TFT_CS=8, DC=13, RST=3, MOSI=5, SCLK=4, BL=7（见 config.h）
 */
#ifndef TFT_DISPLAY_H
#define TFT_DISPLAY_H

#include <Arduino.h>

class TftDisplay {
public:
  void init();
  void clearScreen();
  void drawQRPage(const char* ip);
  void drawInfoPage(const char* player, int score, int shot, int totalShots, int secLeft, const int ringCounts[5]);
  void updateCountdown(int secLeft);  // 轻量：仅刷新倒计时数字
  void drawConfigPage(const char* apSSID);
  void showMessage(const char* line1, const char* line2 = "");
  void drawBootScreen();                    // 启动界面：标题栏+品牌名+状态行
  void updateBootStatus(const char* text);  // 更新启动界面状态行（仅擦状态区）

private:
  void drawCN(int x, int y, const char* text, uint16_t fg, uint16_t bg, bool useLarge = false);
};

extern TftDisplay tft;

#endif
