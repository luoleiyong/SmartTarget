/**
 * SmartTarget.ino - ESP32-S3 智能弹弓靶环训练系统主程序
 *
 * 模块职责：
 *   - 系统初始化顺序编排（TFT → TTS → WiFi → Hit Detector）
 *   - 主循环：命中扫描、训练状态机、Web 服务、显示状态切换
 *   - BOOT 键长按 3 秒清除 WiFi 配网
 *
 * 显示状态机：
 *   1. 上电 → drawBootScreen()（品牌常驻 + 状态行更新）
 *   2. WiFi 连接成功 → drawQRPage()（扫码连接）
 *   3. 客户端连接 → drawInfoPage()（选手·得分·轮次·倒计时）
 *   4. 客户端断开 → 回到 drawQRPage()
 *
 * 关键全局变量：
 *   - _infoPageActive: 是否已切换到信息页
 *   - _lastTrainState: 训练状态变更检测
 *   - _clientLostMs: 客户端断开防抖计时（500ms）
 *
 * 依赖模块：tft, tts, hits, web, wifi
 */

#include "config.h"
#include "hit_detector.h"
#include "tft_display.h"
#include "qhhc_tts.h"
#include "wifi_manager.h"
#include "web_server.h"
#include <WiFi.h>

// ===== 全局状态 =====
unsigned long bootPressStart = 0;
bool bootPressed = false;
bool _infoPageActive = false;          // 是否已切换到信息页
static unsigned long _lastCountdownRefresh = 0;
static int  _lastTrainState = 0;       // 训练状态变更检测
static unsigned long _clientLostMs = 0; // 客户端断开防抖计时

/**
 * WiFi 连接成功回调
 */
void onWifiConnected(String ip) {
  Serial.println("[系统] WiFi连接成功");
  Serial.printf("[系统] 设备IP：%s\n", ip.c_str());

  web.init();
  Serial.println("[系统] Web服务器已启动");

  // 显示 QR 码页
  tft.drawQRPage(ip.c_str());

  // 语音播报
  tts.speakWifiConnected(ip);

  // 等待客户端连接
  tts.speakWaitingClient();
}

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println("\n========== SmartTarget 智能靶标系统 ==========");

  // BOOT 键检测
  bool bootHeld = wifi.checkBootAtStartup();
  pinMode(BTN_BOOT, INPUT_PULLUP);
  Serial.println("[系统] BOOT键 GPIO0 已配置");

  // TFT 先初始化，上电即显示启动界面（品牌常驻，状态行随阶段更新）
  tft.init();
  tft.drawBootScreen();
  Serial.println("[系统] TFT 已初始化");

  // TTS 初始化（含 2s 硬件就绪等待）— 屏幕已显示文字
  tts.begin();
  Serial.println("[系统] TTS 已初始化");

  // 注册 WiFi 回调
  wifi.setOnConnected(onWifiConnected);

  if (bootHeld) {
    Serial.println("[系统] BOOT按下，进入配网模式");
    tft.drawConfigPage(AP_SSID);
    tts.speakConfigMode();
    wifi.init();
  } else {
    // 正常启动
    hits.init();
    tft.updateBootStatus("限位开关阵列初始化完成");
    tts.speakSwitchInitDone();
    Serial.println("[系统] TFT ST7789 240x240 + U8g2 中文");

    tts.speakSystemStarting();
    tft.updateBootStatus("智能弹弓靶环训练装置启动中");

    Serial.println("[系统] 初始化WiFi...");
    tts.speakConnectingWifi();
    tft.updateBootStatus("正在连接WiFi");
    wifi.init();

    if (WiFi.status() != WL_CONNECTED) {
      Serial.printf("[系统] AP配网模式 SSID:%s\n", AP_SSID);
      tft.drawConfigPage(AP_SSID);
      tts.speakConfigMode();
    } else {
      Serial.println("[系统] 已连接WiFi，等待客户端...");
    }
  }

  Serial.println("[系统] 初始化完成");
  Serial.println("================================================");
}

// ---- 全量刷新（命中/脱靶/连接事件）----
static void _refreshInfoPage() {
  if (!_infoPageActive) return;
  Player* p = hits.getCurrentPlayer();
  if (!p) return;

  int secLeft = 0;
  if (hits.isTrainingActive()) {
    unsigned long elapsed = millis() - hits.getShotStartTime();
    secLeft = (SHOT_TIME_LIMIT_MS > elapsed) ? (SHOT_TIME_LIMIT_MS - elapsed) / 1000 : 0;
  }
  int shot = hits.isTrainingActive() ? hits.getShotIndex() + 1 : 0;
  tft.drawInfoPage(p->name.c_str(), p->score, shot, TRAINING_TOTAL_SHOTS, secLeft, p->ringCounts);
}

// ---- 轻量刷新（仅倒计时）----
static void _refreshCountdown() {
  if (!_infoPageActive || !hits.isTrainingActive()) return;
  unsigned long elapsed = millis() - hits.getShotStartTime();
  int secLeft = (SHOT_TIME_LIMIT_MS > elapsed) ? (SHOT_TIME_LIMIT_MS - elapsed) / 1000 : 0;
  tft.updateCountdown(secLeft);
}

void loop() {
  wifi.loop();

  // ---- BOOT 长按 → 清除配网 ----
  if (digitalRead(BTN_BOOT) == LOW) {
    if (!bootPressed) { bootPressed = true; bootPressStart = millis(); }
    else if (millis() - bootPressStart >= BOOT_HOLD_MS) {
      wifi.clearCredentials();
      tft.showMessage("清除配网", "正在重启...");
      delay(1000);
      ESP.restart();
    }
  } else { bootPressed = false; }

  if (WiFi.status() != WL_CONNECTED) { delay(10); return; }

  // ---- 命中扫描 ----
  int ring = hits.scan();
  if (ring > 0) {
    if (hits.recordHit(ring)) {
      int score = RING_SCORES[ring - 1];
      Player* p = hits.getCurrentPlayer();

      // WebSocket 推送
      web.broadcastHit(ring, score);
      web.broadcastState();

      // TTS 播报
      tts.speakHit(ring, score);
      hits.resetShotTimer();

      // 刷新显示
      _refreshInfoPage();

      if (hits.getTrainState() == 2) {
        tts.speakTrainingEnd(hits.getTrainTotalScore(), hits.getTrainHitCount());
      }
    }
  }

  // ---- 训练超时检测 ----
  if (hits.isTrainingActive() && hits.checkShotTimeout()) {
    int missedIdx = hits.getShotIndex() + 1;
    hits.recordMiss();
    tts.speakMiss(missedIdx);
    hits.resetShotTimer();
    web.broadcastState();
    _refreshInfoPage();

    if (!hits.isTrainingActive() && hits.getTrainState() == 2) {
      tts.speakTrainingEnd(hits.getTrainTotalScore(), hits.getTrainHitCount());
    }
  }

  // ---- Web 处理 + 客户端连接检测 ----
  web.loop();

  // 检测首次客户端连接 → 切换到信息页
  if (!_infoPageActive && web.hasClient()) {
    _infoPageActive = true;
    _clientLostMs = 0;
    _refreshInfoPage();
    Serial.println("[系统] 客户端已连接，切换到信息页");
  }

  // 检测客户端断开（防抖500ms，避免广播瞬断误触发）
  if (_infoPageActive && !web.hasClient()) {
    if (_clientLostMs == 0) _clientLostMs = millis();
    else if (millis() - _clientLostMs >= 500) {
      _infoPageActive = false;
      _clientLostMs = 0;
      tft.drawQRPage(WiFi.localIP().toString().c_str());
      Serial.println("[系统] 客户端已断开，回到等待页");
    }
  } else if (_infoPageActive && web.hasClient()) {
    _clientLostMs = 0;
  }

  // 训练状态变更 → 刷新信息页（开始/结束/超时）
  if (_infoPageActive) {
    int curState = hits.getTrainState();
    if (curState != _lastTrainState) {
      _lastTrainState = curState;
      _refreshInfoPage();
      Serial.printf("[系统] 训练状态变更 → %d，已刷新\n", curState);
    }
  }

  // ---- 训练播报 ----
  static int lastShotIndex = -1;
  int curShotIdx = hits.getShotIndex();
  if (hits.isTrainingActive() && curShotIdx != lastShotIndex) {
    tts.speakShootStart(curShotIdx + 1);
    hits.resetShotTimer();
    lastShotIndex = curShotIdx;
    _refreshInfoPage();
  }
  if (!hits.isTrainingActive() && lastShotIndex != -1) {
    lastShotIndex = -1;
  }

  // ---- 倒计时每秒刷新（仅更新数字）----
  if (_infoPageActive && millis() - _lastCountdownRefresh >= 1000) {
    _lastCountdownRefresh = millis();
    _refreshCountdown();
  }

  delay(10);
}
