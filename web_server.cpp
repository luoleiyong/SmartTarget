/**
 * web_server.cpp - HTTP + WebSocket 服务器实现
 *
 * 实现要点：
 *   - CORS 全局头（DefaultHeaders）支持 file:// 跨域访问
 *   - HTTP 路由回调禁止 delay() 或阻塞式 TTS（运行在 async_tcp 任务）
 *   - 语音播报通过标志位排队，主循环 _processPendingAnnouncements() 消费
 *   - 首次客户端连接播报"训练界面连接成功"（断开重连不重复播报）
 *
 * API 端点：
 *   GET  /              连接页 HTML
 *   GET  /api/info      设备 IP/SSID/MAC 信息
 *   GET  /qr            设备 IP 的 QR 码 SVG
 *   GET  /api/ping      连通性测试
 *   GET  /api/state     完整状态 JSON
 *   GET  /api/players   选手列表 JSON
 *   POST /api/player    添加/切换选手
 *   POST /api/undo      撤销最后一次命中
 *   POST /api/reset     清零当前选手
 *   POST /api/clearAll  清空所有选手
 *   POST /api/train/start   开始训练
 *   POST /api/train/finish  结束训练
 *   GET  /api/export.csv    导出 CSV
 *
 * 依赖：ESPAsyncWebServer, AsyncTCP, ArduinoJson, qrcode
 */
#include "config.h"
#include "web_server.h"
#include "hit_detector.h"
#include "qhhc_tts.h"
#include "qrcode.h"
#include <WiFi.h>
#include <ESPAsyncWebServer.h>
#include <AsyncTCP.h>
#include <ArduinoJson.h>

// -------------------- JSON 字符串转义工具 --------------------
static String jsonEscape(const char *s) {
  String out;
  if (!s) return out;
  for (const char *p = s; *p; p++) {
    char c = *p;
    if (c == '"' || c == '\\') { out += '\\'; out += c; }
    else if (c == '\n') out += "\\n";
    else if (c == '\r') out += "\\r";
    else if ((unsigned char)c < 0x20) { /* 跳过控制字符 */ }
    else out += c;
  }
  return out;
}

// -------------------- QR 码 SVG 生成 --------------------
static String generateQRSvg(const String &text) {
  const uint8_t VERSION = 4;
  uint16_t bufLen = qrcode_getBufferSize(VERSION);
  uint8_t *modules = (uint8_t *)malloc(bufLen);
  if (!modules) return "";

  QRCode qrcode;
  if (qrcode_initText(&qrcode, modules, VERSION, ECC_MEDIUM, text.c_str()) != 0) {
    free(modules);
    return "";
  }

  const int SCALE = 4;
  const int QUIET = 4;
  int dim = qrcode.size + QUIET * 2;
  int px  = dim * SCALE;

  String svg;
  svg.reserve(2048);
  svg += "<?xml version=\"1.0\" encoding=\"UTF-8\"?>";
  svg += "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" + String(px) + "\" height=\"" + String(px) + "\" viewBox=\"0 0 " + String(px) + " " + String(px) + "\">";
  svg += "<rect width=\"" + String(px) + "\" height=\"" + String(px) + "\" fill=\"#ffffff\"/>";

  for (uint8_t y = 0; y < qrcode.size; y++) {
    for (uint8_t x = 0; x < qrcode.size; x++) {
      if (qrcode_getModule(&qrcode, x, y)) {
        int sx = (x + QUIET) * SCALE;
        int sy = (y + QUIET) * SCALE;
        svg += "<rect x=\"" + String(sx) + "\" y=\"" + String(sy) +
               "\" width=\"" + String(SCALE) + "\" height=\"" + String(SCALE) + "\" fill=\"#000000\"/>";
      }
    }
  }
  svg += "</svg>";

  free(modules);
  return svg;
}

// HTTP 服务器实例（端口 80）
AsyncWebServer server(HTTP_PORT);
// WebSocket 实例（路径 /ws）
AsyncWebSocket ws("/ws");

// 全局实例
WebServerMgr web;

// PROGMEM 连接页 HTML — 深色主题，QR 码由 /qr 端点动态生成
const char LANDING_HTML[] PROGMEM = R"HTML(
<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<title>智能靶环 - 设备连接</title>
<style>
*{box-sizing:border-box;margin:0;padding:0}
body{font-family:-apple-system,"Segoe UI","Microsoft YaHei",sans-serif;background:#0e1117;color:#e6edf3;min-height:100vh;display:flex;align-items:center;justify-content:center;padding:20px}
.card{max-width:460px;width:100%;background:#161b22;border:1px solid #30363d;border-radius:12px;padding:32px;text-align:center}
h1{font-size:20px;margin-bottom:4px;color:#58a6ff}
.sub{font-size:12px;color:#8b949e;margin-bottom:24px}
.qr-box{display:flex;justify-content:center;margin:20px 0}
.qr-box svg{border-radius:8px;border:1px solid #30363d}
.ip-box{background:#0d1117;border:1px solid #30363d;border-radius:8px;padding:16px;margin:16px 0}
.ip-box .label{font-size:11px;color:#6e7681;margin-bottom:4px}
.ip-box .ip{font-size:24px;font-family:Consolas,monospace;color:#3fb950;font-weight:bold;letter-spacing:1px}
.url{font-size:13px;color:#58a6ff;font-family:Consolas,monospace;margin-top:8px;word-break:break-all}
.steps{text-align:left;margin-top:20px;font-size:13px;color:#8b949e;line-height:2}
.steps ol{padding-left:20px}
.steps li{margin-bottom:4px}
.steps b{color:#e6edf3}
.copy-btn{margin-top:8px;padding:8px 16px;border:1px solid #30363d;border-radius:6px;background:#21262d;color:#58a6ff;font-size:12px;cursor:pointer}
.copy-btn:hover{background:#30363d}
</style>
</head>
<body>
<div class="card">
  <h1>智能弹弓靶环训练装置</h1>
  <div class="sub">设备已连接 WiFi · 在其他设备打开训练界面</div>
  <div class="qr-box" id="qr"></div>
  <div class="ip-box">
    <div class="label">设备 IP 地址</div>
    <div class="ip" id="ipAddr">—</div>
    <div class="url" id="ipUrl"></div>
    <button class="copy-btn" onclick="copyIP()">复制 IP</button>
  </div>
  <div class="steps">
    <ol>
      <li>在本设备（手机/电脑）打开 <b>app.html</b> 文件</li>
      <li>在连接栏输入上方 <b>IP 地址</b>（或扫描二维码）</li>
      <li>点击 <b>连接</b> 即可进入训练界面</li>
    </ol>
  </div>
</div>
<script>
function copyIP(){
  var ip=document.getElementById('ipAddr').textContent;
  navigator.clipboard.writeText(ip).then(function(){alert('已复制: '+ip);});
}
fetch('/api/info').then(function(r){return r.json();}).then(function(d){
  document.getElementById('ipAddr').textContent=d.ip;
  var url='http://'+d.ip;
  document.getElementById('ipUrl').textContent=url;
  fetch('/qr').then(function(r){return r.text();}).then(function(svg){
    document.getElementById('qr').innerHTML=svg;
  });
});
</script>
</body>
</html>
)HTML";

// 初始化 Web 服务器：注册路由、配置 WebSocket、启动服务
void WebServerMgr::init() {
  Serial.println("[Web] 初始化Web服务器...");
  _setupRoutes();

  // WebSocket 事件处理（连接/断开）
  // 注意：回调运行在 async_tcp 任务，禁止调用 delay() 或阻塞式 TTS
  ws.onEvent([](AsyncWebSocket* server, AsyncWebSocketClient* client,
                AwsEventType type, void* arg, uint8_t* data, size_t len) {
    if (type == WS_EVT_CONNECT) {
      Serial.printf("[Web] WebSocket客户端连接 来自%s 当前%d个\n", client->remoteIP().toString().c_str(), server->count());
      // 首次连接播报"训练界面连接成功"（断开重连不重复播报）
      // 仅设置标志位，实际播报在 loop() 中执行，避免阻塞 async_tcp
      static bool clientConnectedAnnounced = false;
      if (!clientConnectedAnnounced) {
        web.announceClientConnected();
        clientConnectedAnnounced = true;
        Serial.println("[Web] 首次客户端连接，已排队语音播报");
      }
    } else if (type == WS_EVT_DISCONNECT) {
      Serial.printf("[Web] WebSocket客户端断开 剩余%d个\n", server->count());
    }
  });

  // 将 WebSocket 处理器挂载到 HTTP 服务器
  server.addHandler(&ws);
  // 启动服务器
  server.begin();
}

// 注册所有 HTTP 路由
void WebServerMgr::_setupRoutes() {
  // CORS 全局头设置（所有响应自动携带，支持 file:// 跨域访问）
  DefaultHeaders().addHeader("Access-Control-Allow-Origin", "*");
  DefaultHeaders().addHeader("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
  DefaultHeaders().addHeader("Access-Control-Allow-Headers", "Content-Type");

  // CORS 预检请求处理（OPTIONS 方法返回 200，DefaultHeaders 自动附加 CORS 头）
  server.onNotFound([](AsyncWebServerRequest* req) {
    if (req->method() == HTTP_OPTIONS) {
      req->send(200);
    } else {
      req->send(404, "text/plain", "Not Found");
    }
  });

  // GET / 返回连接页（深色主题，QR 码和 IP 由前端 JS 异步加载）
  server.on("/", HTTP_GET, [](AsyncWebServerRequest* req) {
    AsyncWebServerResponse* resp = req->beginResponse(200, "text/html", FPSTR(LANDING_HTML));
    resp->addHeader("Access-Control-Allow-Origin", "*");
    resp->addHeader("Cache-Control", "no-store");
    req->send(resp);
  });

  // GET /api/info 返回设备连接信息（IP、SSID、mDNS 主机名、MAC）
  server.on("/api/info", HTTP_GET, [](AsyncWebServerRequest* req) {
    String j = "{";
    j += "\"ip\":\""         + WiFi.localIP().toString() + "\",";
    j += "\"ssid\":\""       + jsonEscape(WiFi.SSID().c_str()) + "\",";
    j += "\"hostname\":\""   + String(MDNS_HOST) + ".local\",";
    j += "\"mac\":\""        + WiFi.macAddress() + "\"";
    j += "}";
    AsyncWebServerResponse* resp = req->beginResponse(200, "application/json", j);
    resp->addHeader("Access-Control-Allow-Origin", "*");
    resp->addHeader("Cache-Control", "no-store");
    req->send(resp);
  });

  // GET /qr 返回设备 IP 的 QR 码（SVG）
  server.on("/qr", HTTP_GET, [](AsyncWebServerRequest* req) {
    String ip = WiFi.localIP().toString();
    String svg = generateQRSvg(ip);
    AsyncWebServerResponse* resp = req->beginResponse(200, "image/svg+xml", svg);
    resp->addHeader("Access-Control-Allow-Origin", "*");
    resp->addHeader("Cache-Control", "no-store");
    req->send(resp);
  });

  // GET /api/ping 连通性测试（轻量级，app.html 连接时先调用此端点）
  server.on("/api/ping", HTTP_GET, [](AsyncWebServerRequest* req) {
    AsyncWebServerResponse* resp = req->beginResponse(200, "application/json", "{\"ok\":true}");
    resp->addHeader("Access-Control-Allow-Origin", "*");
    resp->addHeader("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
    resp->addHeader("Access-Control-Allow-Headers", "Content-Type");
    req->send(resp);
  });

  // GET /api/state 返回当前会话状态 JSON（选手/分数/各环/hitHistory）
  server.on("/api/state", HTTP_GET, [](AsyncWebServerRequest* req) {
    String json;
    hits.getStateJson(json);
    AsyncWebServerResponse* resp = req->beginResponse(200, "application/json", json);
    resp->addHeader("Access-Control-Allow-Origin", "*");
    req->send(resp);
  });

  // GET /api/players 返回所有选手列表 JSON
  server.on("/api/players", HTTP_GET, [](AsyncWebServerRequest* req) {
    String json;
    hits.getPlayersJson(json);
    AsyncWebServerResponse* resp = req->beginResponse(200, "application/json", json);
    resp->addHeader("Access-Control-Allow-Origin", "*");
    req->send(resp);
  });

  // POST /api/player 添加或切换选手
  //   参数 name：选手姓名（body 或 query）
  //   参数 index：若提供则切换到指定选手，否则添加新选手
  server.on("/api/player", HTTP_POST, [](AsyncWebServerRequest* req) {
    String name;
    // 优先从 POST body 获取 name，其次从 query 获取
    if (req->hasParam("name", true)) {
      name = req->getParam("name", true)->value();
    } else if (req->hasParam("name", false)) {
      name = req->getParam("name", false)->value();
    }
    // 若提供 index 参数则切换选手，否则添加新选手
    if (req->hasParam("index", true)) {
      hits.switchPlayer(req->getParam("index", true)->value().toInt());
    } else if (req->hasParam("index", false)) {
      hits.switchPlayer(req->getParam("index", false)->value().toInt());
    } else {
      hits.addPlayer(name);
    }
    AsyncWebServerResponse* resp = req->beginResponse(200, "application/json", "{\"ok\":true}");
    resp->addHeader("Access-Control-Allow-Origin", "*");
    req->send(resp);
    web.broadcastState();
  });

  // POST /api/undo 撤销最后一次命中
  server.on("/api/undo", HTTP_POST, [](AsyncWebServerRequest* req) {
    hits.undoLastHit();
    AsyncWebServerResponse* resp = req->beginResponse(200, "application/json", "{\"ok\":true}");
    resp->addHeader("Access-Control-Allow-Origin", "*");
    req->send(resp);
    web.broadcastState();
  });

  // POST /api/reset 清零当前选手会话
  server.on("/api/reset", HTTP_POST, [](AsyncWebServerRequest* req) {
    hits.resetCurrentPlayer();
    AsyncWebServerResponse* resp = req->beginResponse(200, "application/json", "{\"ok\":true}");
    resp->addHeader("Access-Control-Allow-Origin", "*");
    req->send(resp);
    web.broadcastState();
  });

  // POST /api/clearAll 清空所有选手数据
  server.on("/api/clearAll", HTTP_POST, [](AsyncWebServerRequest* req) {
    hits.clearAllPlayers();
    AsyncWebServerResponse* resp = req->beginResponse(200, "application/json", "{\"ok\":true}");
    resp->addHeader("Access-Control-Allow-Origin", "*");
    req->send(resp);
    web.broadcastState();
  });

  // POST /api/train/start 开始结构化训练（10次射击/每次5秒）
  // 注意：HTTP 路由回调运行在 async_tcp 任务，禁止调用 delay()/阻塞式 TTS
  // 仅设置标志位，实际播报在 loop() 中执行
  server.on("/api/train/start", HTTP_POST, [](AsyncWebServerRequest* req) {
    Serial.printf("[Web] POST /api/train/start 来自%s\n", req->client()->remoteIP().toString().c_str());
    bool ok = hits.startTraining();
    if (ok) {
      web.announceTrainingStart(TRAINING_TOTAL_SHOTS);
      Serial.printf("[Web] 训练已开始 共%d次（语音已排队）\n", TRAINING_TOTAL_SHOTS);
    } else {
      Serial.println("[Web] 训练启动失败（可能已在运行中）");
    }
    AsyncWebServerResponse* resp = req->beginResponse(200, "application/json", "{\"ok\":true}");
    resp->addHeader("Access-Control-Allow-Origin", "*");
    req->send(resp);
    web.broadcastState();
  });

  // POST /api/train/finish 手动结束训练
  server.on("/api/train/finish", HTTP_POST, [](AsyncWebServerRequest* req) {
    Serial.printf("[Web] POST /api/train/finish 来自%s\n", req->client()->remoteIP().toString().c_str());
    if (hits.isTrainingActive()) {
      hits.finishTraining();
      web.announceTrainingEnd(hits.getTrainTotalScore(), hits.getTrainHitCount());
      Serial.printf("[Web] 训练已手动结束 总分%d 命中%d（语音已排队）\n", hits.getTrainTotalScore(), hits.getTrainHitCount());
    } else {
      Serial.println("[Web] 无训练进行中，忽略结束请求");
    }
    AsyncWebServerResponse* resp = req->beginResponse(200, "application/json", "{\"ok\":true}");
    resp->addHeader("Access-Control-Allow-Origin", "*");
    req->send(resp);
    web.broadcastState();
  });

  // GET /api/export.csv 导出 CSV 数据（Excel 可直接打开）
  server.on("/api/export.csv", HTTP_GET, [](AsyncWebServerRequest* req) {
    String csv = hits.getExportCSV();
    AsyncWebServerResponse* response = req->beginResponse(200, "text/csv; charset=utf-8", csv);
    response->addHeader("Content-Disposition", "attachment; filename=smarttarget_export.csv");
    req->send(response);
  });
}

// 为指定响应添加 CORS 头（DefaultHeaders 已全局设置，此方法作为补充）
void WebServerMgr::_addCORS(AsyncWebServerResponse* response) {
  response->addHeader("Access-Control-Allow-Origin", "*");
  response->addHeader("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
  response->addHeader("Access-Control-Allow-Headers", "Content-Type");
}

// 推送命中事件到所有 WebSocket 客户端
void WebServerMgr::broadcastHit(int ring, int score) {
  StaticJsonDocument<128> doc;
  doc["type"] = "hit";
  doc["ring"] = ring;
  doc["score"] = score;
  String json;
  serializeJson(doc, json);
  ws.textAll(json);
}

// 推送完整状态到所有 WebSocket 客户端
void WebServerMgr::broadcastState() {
  String stateJson;
  hits.getStateJson(stateJson);
  // 将状态 JSON 包裹为 {"type":"state","data":<stateJson>}
  String json = "{\"type\":\"state\",\"data\":";
  json += stateJson;
  json += "}";
  ws.textAll(json);
}

// 定期调用：清理已断开的 WebSocket 客户端 + 处理待播报
void WebServerMgr::loop() {
  ws.cleanupClients();
  _processPendingAnnouncements();
}

bool WebServerMgr::hasClient() {
  return ws.count() > 0;
}

// 处理待播报队列：在主循环上下文执行 TTS（含 delay 阻塞等待）
// 顺序播报，避免多条语音相互覆盖
void WebServerMgr::_processPendingAnnouncements() {
  if (_pendingClientConnected) {
    _pendingClientConnected = false;
    Serial.println("[Web] 执行排队播报：训练界面连接成功");
    tts.speakClientConnected();
  }
  if (_pendingTrainStart) {
    _pendingTrainStart = false;
    Serial.printf("[Web] 执行排队播报：训练开始 共%d次\n", _pendingTrainStartShots);
    tts.speakTrainingStart(_pendingTrainStartShots);
  }
  if (_pendingTrainEnd) {
    _pendingTrainEnd = false;
    Serial.printf("[Web] 执行排队播报：训练结束 总分%d 命中%d\n", _pendingTrainEndScore, _pendingTrainEndHits);
    tts.speakTrainingEnd(_pendingTrainEndScore, _pendingTrainEndHits);
  }
}

// 标志位设置方法（可在 async_tcp 任务中安全调用，无阻塞）
void WebServerMgr::announceClientConnected() {
  _pendingClientConnected = true;
}
void WebServerMgr::announceTrainingStart(int totalShots) {
  _pendingTrainStartShots = totalShots;
  _pendingTrainStart = true;
}
void WebServerMgr::announceTrainingEnd(int totalScore, int hitCount) {
  _pendingTrainEndScore = totalScore;
  _pendingTrainEndHits = hitCount;
  _pendingTrainEnd = true;
}
