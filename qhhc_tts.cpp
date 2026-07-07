/**
 * qhhc_tts.cpp - QHHCV2 文字转语音模块实现
 *
 * 实现要点：
 *   - 协议发送：完整协议包一次性写入 UART FIFO，硬件精确 9600 波特率发送
 *   - 自动等待：speak() 内部 (UTF8 字符数 × 350ms) + 800ms 基础延时
 *   - 数字转中文："第N环"、"得分N"等场景的数字到中文转换
 *
 * 依赖：Serial1（硬件 UART1）
 */
#include "config.h"
#include "qhhc_tts.h"
#include <QHHCV2.h>

// 齐护 QHHCV2 语音播报全局实例
QhhcTts tts;

// 库内部使用的 QHHCV2 对象（硬件 UART1）
static QHHCV2 _qhhc;

// 初始化硬件 Serial1（9600，TX=1, RX=2）
void QhhcTts::begin() {
  pinMode(TTS_RX, INPUT);
  pinMode(TTS_TX, OUTPUT);
  Serial1.begin(TTS_BAUD, SERIAL_8N1, TTS_RX, TTS_TX);
  _qhhc.begin(Serial1);
  _ready = true;
  // 模块上电后需要较长时间完成内部初始化，等待 2 秒确保就绪
  delay(2000);
  Serial.printf("[语音] QHHCV2已初始化 UART1 TX=GPIO%d RX=GPIO%d %ldbps（已等待2s就绪）\n", TTS_TX, TTS_RX, TTS_BAUD);
}

// 协议发送：将完整协议包一次性写入 UART 硬件 FIFO，由硬件以精确 9600 波特率发送。
// 调用 Serial2.flush() 等待物理传输完成。WiFi 中断不会干扰已在 FIFO 中的字节时序，
// 解决了逐字节 delay(2) 方案中因 WiFi 抢占导致字节间隔超时→TTS 模块断音的问题。
// 协议格式：0xFD + len_hi + len_lo + 0x01 + coding + text
void QhhcTts::_sendRaw(uint8_t coding, String text) {
  // 清空模块可能返回的状态数据
  while (Serial1.available() > 0) Serial1.read();

  int textLen = text.length() + 2;  // +2 为命令字与编码字
  int totalLen = 5 + text.length(); // 协议头 5 字节 + 文本

  // 构建完整协议包到栈缓冲区（最大约 260 字节，远小于 ESP32 默认栈）
  uint8_t buf[280];
  buf[0] = 0xFD;
  buf[1] = (textLen >> 8) & 0xFF;
  buf[2] = textLen & 0xFF;
  buf[3] = 0x01;
  buf[4] = coding;
  for (int i = 0; i < (int)text.length(); i++) {
    buf[5 + i] = (uint8_t)text[i];
  }

  // 一次性写入硬件 TX FIFO（128 字节），硬件自动按 9600bps 逐字节发出
  Serial1.write(buf, totalLen);
  // 等待 FIFO 中所有字节物理发送完成（约 totalLen * 1.04ms @ 9600bps）
  Serial1.flush();
  // 给 TTS 模块 5ms 消化完整数据包，避免 ESP32 立刻操作 SPI/WiFi 产生噪声干扰
  delay(5);
}

// 播报任意文本（UTF8 编码，coding=4）
// V2.0 模块的 HC() 是非阻塞的，且无法返回完成信号，
// 因此根据文本字符数估算播报时长并阻塞等待，避免下一条覆盖前一条。
void QhhcTts::speak(String text) {
  if (_ready) {
    // 统计 UTF8 字符数（中文占3字节，英文/数字占1字节）
    int charCount = 0;
    for (int i = 0; i < (int)text.length();) {
      uint8_t c = (uint8_t)text[i];
      if (c < 0x80) i += 1;
      else if (c < 0xE0) i += 2;
      else if (c < 0xF0) i += 3;
      else i += 4;
      charCount++;
    }
    // 中文 TTS 约 350ms/字 + 800ms 基础延迟（模块启动/合成/结束）
    unsigned long speakMs = charCount * 350 + 800;

    Serial.printf("[语音] 播报：%s（%d字，等待%lums）\n", text.c_str(), charCount, speakMs);
    _sendRaw(CODING_UTF8, text);
    delay(speakMs);
  } else {
    Serial.println("[语音] 未初始化，跳过播报");
  }
}

// 播报系统初始化完成
void QhhcTts::speakInitDone() {
  speak("系统初始化完成");
}

// 播报命中（"命中第X环，得Y分"）
void QhhcTts::speakHit(int ring, int score) {
  speak("命中第" + String(ring) + "环，得" + String(score) + "分");
}

// 播报 IP 地址
void QhhcTts::speakIP(String ip) {
  speak("设备地址" + ip);
}

// 播报进入配网模式
void QhhcTts::speakConfigMode() {
  speak("进入配网模式，请用手机连接热点");
}

// 播报 WiFi 连接成功
void QhhcTts::speakConnected() {
  speak("网络连接成功");
}

// 限位开关阵列初始化完成
void QhhcTts::speakSwitchInitDone() {
  speak("限位开关阵列初始化完成");
}

// 智能弹弓靶环训练装置启动中
void QhhcTts::speakSystemStarting() {
  speak("智能弹弓靶环训练装置启动中");
}

// 正在连接 WiFi
void QhhcTts::speakConnectingWifi() {
  speak("正在连接 WiFi");
}

// WiFi 已连接 + IP 分两次播报，避免长句导致模块缓冲区溢出断音
void QhhcTts::speakWifiConnected(String ip) {
  speak("WiFi 已连接");
  delay(500);  // 两句之间短暂停顿，让模块消化上一句
  speak("IP地址，" + ip);
}

// 等待训练界面连接
void QhhcTts::speakWaitingClient() {
  speak("等待训练界面连接");
}

// 训练界面连接成功
void QhhcTts::speakClientConnected() {
  speak("训练界面连接成功");
}

// 训练开始，共 X 次射击机会，每次 5 秒
void QhhcTts::speakTrainingStart(int totalShots) {
  speak("训练开始，共 " + String(totalShots) + " 次射击机会，每次 5 秒");
}

// 第 X 次射击，开始
void QhhcTts::speakShootStart(int shotIndex) {
  speak("第 " + String(shotIndex) + " 次射击，开始");
}

// 第 X 次射击脱靶，得 0 分
void QhhcTts::speakMiss(int shotIndex) {
  speak("第 " + String(shotIndex) + " 次射击脱靶，得 0 分");
}

// 训练结束，本轮总分 X 分，命中 Y 次
void QhhcTts::speakTrainingEnd(int totalScore, int hitCount) {
  speak("训练结束，本轮总分 " + String(totalScore) + " 分，命中 " + String(hitCount) + " 次");
}
