/**
 * wifi_manager.h - WiFi 连接与配网管理接口
 *
 * 模块职责：
 *   - STA 模式自动连接已保存的 WiFi
 *   - AP 模式配网门户（SSID: 智能弹弓靶环装置，密码: 12345678）
 *   - BOOT 键长按 3 秒清除配网
 *   - 上电时检测 BOOT 键状态决定是否进入配网模式
 *
 * 关键 API：
 *   - init(): 启动 WiFi（STA 或 AP）
 *   - loop(): 主循环周期调用
 *   - setOnConnected(cb): 注册连接成功回调
 *   - clearCredentials(): 清除保存的 WiFi 凭据
 */
#ifndef WIFI_MANAGER_H
#define WIFI_MANAGER_H

#include <Arduino.h>

typedef void (*OnConnectedCallback)(String ip);

class WifiManager {
public:
  void init();                    // 初始化，检查 NVS 凭据
  void startConfigPortal();       // 启动 AP 配网模式（captive portal + 配网页面）
  bool connectSavedWifi();        // 连接已保存的 WiFi
  bool isConfigured();            // NVS 是否有凭据
  void saveCredentials(String ssid, String pass); // 保存凭据到 NVS
  void clearCredentials();        // 清除 NVS 凭据
  void setOnConnected(OnConnectedCallback cb); // 设置连接成功回调
  String getIP();                 // 获取当前 IP
  bool checkBootPress();          // 检测 BOOT 键长按（返回 true 表示需要进入配网）
  bool checkBootAtStartup();      // 在 setup 最开始检测 BOOT 键状态，返回是否按下
  void loop();                    // 配网模式下的 loop 处理
private:
  bool _inConfigMode = false;
  bool _bootPressedAtStart = false;  // 启动时 BOOT 键是否按下（在 setup 开头预检测）
  String _ip = "";
  OnConnectedCallback _onConnected = nullptr;
};

extern WifiManager wifi;

#endif
