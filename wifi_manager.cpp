/**
 * wifi_manager.cpp - WiFi 连接与配网管理实现
 *
 * 实现要点：
 *   - 优先尝试 STA 连接已保存凭据，10 秒超时后回退到 AP 模式
 *   - AP 模式启动 mDNS 服务（smarttarget.local）
 *   - 配网门户：HTTP 服务器扫描周边 WiFi，用户选择并输入密码
 *   - 凭据保存到 NVS（WiFi.setAutoReconnect(true)）
 *
 * 依赖：WiFi, WiFiClientSecure, ESPmDNS, Preferences
 */
#include "config.h"
#include "wifi_manager.h"
#include "qhhc_tts.h"
#include <WiFi.h>
#include <esp_wifi.h>   // esp_wifi_set_ps(WIFI_PS_NONE) — 更强力关闭 WiFi 省电
#include <Preferences.h>
#include <ESPAsyncWebServer.h>
#include <DNSServer.h>
#include <ESPmDNS.h>

// 全局实例
WifiManager wifi;

// NVS 命名空间
static const char* NVS_NS = "wifi";
// 凭据键名
static const char* NVS_KEY_SSID = "ssid";
static const char* NVS_KEY_PASS = "pass";

// 配网模式下的 DNS 与 Web 服务器对象（仅配网时使用）
static DNSServer* _dns = nullptr;
static AsyncWebServer* _portalServer = nullptr;

// 配网页面 HTML（PROGMEM 存储）
static const char CONFIG_PORTAL_HTML[] PROGMEM =
  "<!DOCTYPE html><html><head><meta charset='utf-8'>"
  "<meta name='viewport' content='width=device-width,initial-scale=1'>"
  "<title>SmartTarget 配网</title>"
  "<style>"
  "*{box-sizing:border-box;margin:0;padding:0}"
  "body{font-family:-apple-system,BlinkMacSystemFont,'Segoe UI',sans-serif;"
  "background:linear-gradient(135deg,#FFF5F0 0%,#FFE8D6 100%);"
  "min-height:100vh;display:flex;align-items:center;justify-content:center;padding:20px}"
  ".card{background:#fff;max-width:420px;width:100%;border-radius:20px;"
  "padding:32px 28px;box-shadow:0 10px 40px rgba(255,107,53,0.15)}"
  ".logo{text-align:center;margin-bottom:24px}"
  ".logo-icon{width:64px;height:64px;background:linear-gradient(135deg,#FF6B35,#F7931E);"
  "border-radius:16px;display:inline-flex;align-items:center;justify-content:center;"
  "color:#fff;font-size:32px;font-weight:bold}"
  "h1{text-align:center;color:#333;font-size:22px;margin:12px 0 4px}"
  ".subtitle{text-align:center;color:#888;font-size:13px;margin-bottom:28px}"
  ".step{display:flex;gap:14px;margin-bottom:20px;align-items:flex-start}"
  ".step-num{flex-shrink:0;width:28px;height:28px;border-radius:50%;"
  "background:#FF6B35;color:#fff;display:flex;align-items:center;justify-content:center;"
  "font-size:14px;font-weight:600}"
  ".step-content{flex:1;padding-top:2px}"
  ".step-title{font-size:15px;font-weight:600;color:#333;margin-bottom:4px}"
  ".step-desc{font-size:12px;color:#888;line-height:1.5}"
  ".step-desc code{background:#FFF5F0;padding:2px 6px;border-radius:4px;color:#FF6B35;"
  "font-family:Menlo,monospace}"
  ".scan-btn{width:100%;padding:11px;border:1.5px solid #FF6B35;background:#fff;"
  "color:#FF6B35;border-radius:10px;font-size:14px;font-weight:600;cursor:pointer;margin-bottom:12px}"
  ".scan-btn:active{background:#FFF5F0}"
  ".wifi-list{max-height:180px;overflow-y:auto;border:1px solid #eee;border-radius:10px;"
  "margin-bottom:16px;display:none}"
  ".wifi-item{padding:12px 14px;border-bottom:1px solid #f5f5f5;cursor:pointer;"
  "display:flex;justify-content:space-between;align-items:center}"
  ".wifi-item:last-child{border-bottom:none}"
  ".wifi-item:active{background:#FFF5F0}"
  ".wifi-name{font-size:14px;color:#333}"
  ".wifi-rssi{font-size:11px;color:#aaa}"
  "label{display:block;font-size:13px;color:#555;margin:10px 0 6px;font-weight:500}"
  "input{width:100%;padding:13px 14px;border:1.5px solid #eee;border-radius:10px;"
  "font-size:15px;color:#333;outline:none;transition:border 0.2s}"
  "input:focus{border-color:#FF6B35}"
  ".submit-btn{width:100%;margin-top:20px;padding:14px;border:none;border-radius:10px;"
  "background:linear-gradient(135deg,#FF6B35,#F7931E);color:#fff;font-size:16px;"
  "font-weight:600;cursor:pointer}"
  ".submit-btn:active{opacity:0.9}"
  ".loading-overlay{display:none;text-align:center;padding:40px 0}"
  ".spinner{width:40px;height:40px;border:3px solid #FFF5F0;border-top-color:#FF6B35;"
  "border-radius:50%;animation:spin 1s linear infinite;margin:0 auto 16px}"
  "@keyframes spin{to{transform:rotate(360deg)}}"
  ".loading-text{color:#666;font-size:15px}"
  ".tip{margin-top:20px;padding:12px;background:#FFF5F0;border-radius:8px;"
  "font-size:12px;color:#888;line-height:1.6}"
  "</style></head><body>"
  "<div class='card'>"
  "<div class='logo'><div class='logo-icon'>S</div></div>"
  "<h1>SmartTarget 配网</h1>"
  "<p class='subtitle'>智能弹弓靶环训练装置</p>"
  "<div id='formArea'>"
  "<div class='step'>"
  "<div class='step-num'>1</div>"
  "<div class='step-content'>"
  "<div class='step-title'>连接设备热点</div>"
  "<div class='step-desc'>在手机/电脑 WiFi 设置中连接热点 <code>智能弹弓靶环装置</code></div>"
  "</div></div>"
  "<div class='step'>"
  "<div class='step-num'>2</div>"
  "<div class='step-content'>"
  "<div class='step-title'>选择 WiFi 网络</div>"
  "<div class='step-desc'>点击下方按钮扫描周围可用的 WiFi 热点</div>"
  "</div></div>"
  "<button class='scan-btn' id='scanBtn' onclick='scanWifi()'>扫描周围 WiFi</button>"
  "<div class='wifi-list' id='wifiList'></div>"
  "<div class='step'>"
  "<div class='step-num'>3</div>"
  "<div class='step-content'>"
  "<div class='step-title'>输入密码并连接</div>"
  "<div class='step-desc'>填写家庭 WiFi 名称与密码，提交后设备将自动连接</div>"
  "</div></div>"
  "<form action='/save' method='get' onsubmit='showLoading()'>"
  "<label>WiFi 名称 (SSID)</label>"
  "<input name='ssid' id='ssidInput' maxlength='32' required placeholder='请输入或选择 WiFi 名称'>"
  "<label>WiFi 密码</label>"
  "<input name='pass' maxlength='64' type='password' placeholder='请输入 WiFi 密码'>"
  "<button class='submit-btn' type='submit'>保存并连接</button>"
  "</form>"
  "</div>"
  "<div class='loading-overlay' id='loadingOverlay'>"
  "<div class='spinner'></div>"
  "<div class='loading-text'>正在保存并连接 WiFi...<br>请等待设备重启</div>"
  "</div>"
  "<div class='tip'>连接成功后，设备将重启并播报 IP 地址。<br>"
  "可通过 <code>http://设备IP</code> 或 <code>http://smarttarget.local</code> 访问训练界面。</div>"
  "</div>"
  "<script>"
  "function scanWifi(){"
  "var btn=document.getElementById('scanBtn');"
  "btn.textContent='扫描中...';btn.disabled=true;"
  "fetch('/scan').then(function(r){return r.json();})"
  ".then(function(list){"
  "var div=document.getElementById('wifiList');"
  "div.innerHTML='';"
  "if(list.length===0){div.innerHTML='<div class=\\'wifi-item\\'><span class=\\'wifi-name\\'>未找到 WiFi 网络</span></div>';}"
  "else{list.forEach(function(w){"
  "var item=document.createElement('div');"
  "item.className='wifi-item';"
  "item.innerHTML='<span class=\\'wifi-name\\'>'+w.ssid+'</span><span class=\\'wifi-rssi\\'>'+w.rssi+' dBm</span>';"
  "item.onclick=function(){document.getElementById('ssidInput').value=w.ssid;};"
  "div.appendChild(item);});}"
  "div.style.display='block';"
  "btn.textContent='重新扫描';btn.disabled=false;"
  "}).catch(function(){btn.textContent='扫描失败，请重试';btn.disabled=false;});}"
  "function showLoading(){"
  "document.getElementById('formArea').style.display='none';"
  "document.getElementById('loadingOverlay').style.display='block';}"
  "</script>"
  "</body></html>";

// 检测 BOOT 键长按，返回 true 表示需要进入配网模式
bool WifiManager::checkBootPress() {
  pinMode(BTN_BOOT, INPUT_PULLUP);
  if (digitalRead(BTN_BOOT) == LOW) {
    // 检测到按下，等待 BOOT_HOLD_MS 是否持续按下
    unsigned long start = millis();
    while (digitalRead(BTN_BOOT) == LOW) {
      if (millis() - start >= BOOT_HOLD_MS) {
        return true; // 长按达标
      }
      delay(10);
    }
  }
  return false;
}

// 在 setup() 最开始预检测 BOOT 键状态
// 解决问题：checkBootPress() 在 wifi.init() 中调用，但 init() 前有大量耗时初始化
// （TTS 初始化+播报约 13 秒），用户无法按住 BOOT 键那么久
// 此方法在 setup 开头立即检测并保存状态，init() 时使用保存的结果
bool WifiManager::checkBootAtStartup() {
  pinMode(BTN_BOOT, INPUT_PULLUP);
  delay(50);  // 短暂去抖
  if (digitalRead(BTN_BOOT) == LOW) {
    Serial.println("[WiFi] 启动时检测到BOOT键按下，将进入配网模式");
    _bootPressedAtStart = true;
  } else {
    _bootPressedAtStart = false;
  }
  return _bootPressedAtStart;
}

// 判断 NVS 是否已有凭据
bool WifiManager::isConfigured() {
  Preferences prefs;
  prefs.begin(NVS_NS, true); // 只读
  bool has = prefs.isKey(NVS_KEY_SSID) && prefs.isKey(NVS_KEY_PASS);
  prefs.end();
  Serial.printf("[WiFi] NVS凭据检查：%s\n", has ? "已存在" : "无凭据");
  return has;
}

// 保存凭据到 NVS
void WifiManager::saveCredentials(String ssid, String pass) {
  Preferences prefs;
  prefs.begin(NVS_NS, false); // 读写
  prefs.putString(NVS_KEY_SSID, ssid);
  prefs.putString(NVS_KEY_PASS, pass);
  prefs.end();
  Serial.printf("[WiFi] 凭据已保存 SSID:%s\n", ssid.c_str());
}

// 清除 NVS 凭据
void WifiManager::clearCredentials() {
  Preferences prefs;
  prefs.begin(NVS_NS, false);
  prefs.clear();
  prefs.end();
  Serial.println("[WiFi] NVS凭据已清除");
}

// 设置连接成功回调
void WifiManager::setOnConnected(OnConnectedCallback cb) {
  _onConnected = cb;
}

// 获取当前 IP
String WifiManager::getIP() {
  return _ip;
}

// 启动 AP 配网模式
void WifiManager::startConfigPortal() {
  _inConfigMode = true;

  // 切为 AP 模式并开放热点
  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS);
  _ip = WiFi.softAPIP().toString();

  // 启动 DNS 服务器，将所有域名解析到 AP IP（captive portal）
  _dns = new DNSServer();
  _dns->start(53, "*", WiFi.softAPIP());

  // 启动临时 AsyncWebServer 提供配网页面
  _portalServer = new AsyncWebServer(HTTP_PORT);

  // 首页返回配网表单
  _portalServer->on("/", HTTP_GET, [](AsyncWebServerRequest* req) {
    req->send_P(200, "text/html", CONFIG_PORTAL_HTML);
  });

  // GET /scan 返回周围 WiFi 扫描结果 JSON
  _portalServer->on("/scan", HTTP_GET, [](AsyncWebServerRequest* req) {
    Serial.println("[WiFi] 扫描周围 WiFi 网络...");
    int n = WiFi.scanNetworks();
    String json = "[";
    for (int i = 0; i < n; i++) {
      if (i > 0) json += ",";
      json += "{\"ssid\":\"" + WiFi.SSID(i) + "\",\"rssi\":" + String(WiFi.RSSI(i)) + "}";
    }
    json += "]";
    Serial.printf("[WiFi] 扫描完成 找到%d个网络\n", n);
    req->send(200, "application/json", json);
  });

  // /save 提交凭据
  _portalServer->on("/save", HTTP_GET, [this](AsyncWebServerRequest* req) {
    String ssid = req->getParam("ssid") ? req->getParam("ssid")->value() : "";
    String pass = req->getParam("pass") ? req->getParam("pass")->value() : "";
    if (ssid.length() == 0) {
      req->send(400, "text/plain; charset=utf-8", "SSID 不能为空");
      return;
    }
    saveCredentials(ssid, pass);
    // 播报配网成功（在重启前让用户听到确认）
    tts.speak("配网成功，正在重启");
    Serial.println("[WiFi] 配网成功，已播报，准备重启");
    req->send(200, "text/html; charset=utf-8",
      "<html><body style='font-family:sans-serif;text-align:center;padding:40px'>"
      "<h2>配网成功，正在重启...</h2></body></html>");
    // 延迟后重启，让响应先发出并等待播报完成
    delay(4000);
    ESP.restart();
  });

  // captive portal 检测路径也返回配网页面
  _portalServer->on("/generate_204", HTTP_GET, [](AsyncWebServerRequest* req) {
    req->send_P(200, "text/html", CONFIG_PORTAL_HTML);
  });
  _portalServer->on("/hotspot-detect.html", HTTP_GET, [](AsyncWebServerRequest* req) {
    req->send_P(200, "text/html", CONFIG_PORTAL_HTML);
  });
  _portalServer->on("/ncsi.txt", HTTP_GET, [](AsyncWebServerRequest* req) {
    req->send_P(200, "text/html", CONFIG_PORTAL_HTML);
  });
  _portalServer->onNotFound([](AsyncWebServerRequest* req) {
    req->send_P(200, "text/html", CONFIG_PORTAL_HTML);
  });

  _portalServer->begin();
  Serial.println("[WiFi] 配网页面已启动 等待用户提交凭据...");
}

// 连接已保存的 WiFi
bool WifiManager::connectSavedWifi() {
  Preferences prefs;
  prefs.begin(NVS_NS, true);
  String ssid = prefs.getString(NVS_KEY_SSID, "");
  String pass = prefs.getString(NVS_KEY_PASS, "");
  prefs.end();

  if (ssid.length() == 0) {
    // 没有凭据，进入配网
    Serial.println("[WiFi] 无保存凭据，转配网模式");
    startConfigPortal();
    return false;
  }

  Serial.printf("[WiFi] 正在连接 SSID:%s ...\n", ssid.c_str());
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid.c_str(), pass.c_str());

  // 等待连接，超时 15 秒
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED) {
    if (millis() - start > 15000) {
      // 连接失败，进入配网模式
      Serial.println("[WiFi] 连接超时（15秒），转配网模式");
      startConfigPortal();
      return false;
    }
    delay(200);
  }

  // 连接成功
  _ip = WiFi.localIP().toString();
  Serial.printf("[WiFi] 连接成功 IP:%s\n", _ip.c_str());

  // 彻底禁用 WiFi 省电模式（modem sleep），避免 UART 字节传输被 WiFi 唤醒中断打断。
  // esp_wifi_set_ps(WIFI_PS_NONE) 比 WiFi.setSleep(false) 更强力：
  // WiFi.setSleep 仅关闭 Arduino 层的自动休眠，底层 PHY 仍可能短暂休眠；
  // esp_wifi_set_ps 直接设置 ESP-IDF WiFi 驱动为不省电，是断音问题的治本之策。
  esp_wifi_set_ps(WIFI_PS_NONE);
  Serial.println("[WiFi] 已彻底禁用WiFi省电模式（WIFI_PS_NONE）");

  // 启动 mDNS（smarttarget.local）
  if (MDNS.begin(MDNS_HOST)) {
    Serial.printf("[WiFi] mDNS已启动：%s.local\n", MDNS_HOST);
  } else {
    Serial.println("[WiFi] mDNS启动失败");
  }

  // 触发连接成功回调
  if (_onConnected) {
    _onConnected(_ip);
  }
  return true;
}

// 初始化：检查 BOOT 长按或 NVS 凭据决定走配网还是直连
// 优先使用 checkBootAtStartup() 预检测的结果（避免耗时初始化后错过按键）
void WifiManager::init() {
  if (_bootPressedAtStart || !isConfigured()) {
    // 启动时 BOOT 键按下 或 无凭据 -> 进入配网模式
    if (_bootPressedAtStart) {
      Serial.println("[WiFi] 因启动时BOOT键按下，进入配网模式");
    } else {
      Serial.println("[WiFi] 无保存凭据，进入配网模式");
    }
    startConfigPortal();
  } else {
    // 已有凭据，直接连接
    connectSavedWifi();
  }
}

// 配网模式下的 loop 处理
void WifiManager::loop() {
  if (_inConfigMode && _dns) {
    _dns->processNextRequest();
  }
}
