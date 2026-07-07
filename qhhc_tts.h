/**
 * qhhc_tts.h - QHHCV2 文字转语音模块接口
 *
 * 模块职责：
 *   - 通过硬件 UART1 驱动齐护 QHHCV2 TTS 模块
 *   - UTF-8 文本协议封装（0xFD + 长度 + 0x01 + 编码 + 文本）
 *   - 业务化语音接口（命中、训练、连接、WiFi 等）
 *
 * 硬件：TTS_TX=GPIO1, TTS_RX=GPIO2, 9600bps 8N1（见 config.h）
 * 上电需 2000ms 硬件就绪等待
 */
#ifndef QHHC_TTS_H
#define QHHC_TTS_H

#include <Arduino.h>

// 齐护 QHHCV2 文字转语音播报封装
class QhhcTts {
public:
  void begin();                    // 初始化硬件 Serial1（9600，TX=1, RX=2）
  void speak(String text);         // 播报任意文本（UTF8）
  void speakInitDone();            // 播报系统初始化完成
  void speakHit(int ring, int score);  // 播报命中（"命中X环，得Y分"）
  void speakIP(String ip);         // 播报 IP 地址
  void speakConfigMode();          // 播报进入配网模式
  void speakConnected();           // 播报 WiFi 连接成功
  void speakSwitchInitDone();              // 限位开关阵列初始化完成
  void speakSystemStarting();              // 智能弹弓靶环训练装置启动中
  void speakConnectingWifi();              // 正在连接 WiFi
  void speakWifiConnected(String ip);      // WiFi 已连接，IP=X.X.X.X
  void speakWaitingClient();               // 等待训练界面连接
  void speakClientConnected();             // 训练界面连接成功
  void speakTrainingStart(int totalShots); // 训练开始，共 X 次射击机会，每次 5 秒
  void speakShootStart(int shotIndex);     // 第 X 次射击，开始
  void speakMiss(int shotIndex);           // 第 X 次射击脱靶，得 0 分
  void speakTrainingEnd(int totalScore, int hitCount); // 训练结束，本轮总分 X 分，命中 Y 次
private:
  bool _ready = false;
  void _sendRaw(uint8_t coding, String text);  // 逐字节发送协议，避免缓冲区溢出
};

extern QhhcTts tts;

#endif
