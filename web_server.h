/**
 * web_server.h - HTTP + WebSocket 服务器接口
 *
 * 模块职责：
 *   - HTTP REST API（选手管理、训练控制、状态查询、CSV 导出）
 *   - WebSocket 实时推送（命中事件、状态变更）
 *   - 连接页 HTML（/）+ QR 码 SVG（/qr）
 *   - 语音播报队列（异步标志位，主循环消费）
 *
 * 关键 API：
 *   - init(): 注册路由并启动服务器（端口 80）
 *   - loop(): 清理 WS 客户端 + 处理待播报
 *   - broadcastHit(ring, score): 推送命中事件
 *   - broadcastState(): 推送完整状态
 *   - hasClient(): 是否有 WS 客户端连接
 *
 * 端口：HTTP 与 WebSocket 共用 80（AsyncWebSocket 附加到 AsyncWebServer）
 */
#ifndef WEB_SERVER_H
#define WEB_SERVER_H

#include <Arduino.h>
#include <ESPAsyncWebServer.h>

class WebServerMgr {
public:
  void init();               // 启动 HTTP + WebSocket 服务器
  void broadcastHit(int ring, int score);  // 推送命中事件
  void broadcastState();     // 推送完整状态
  void loop();               // WebSocket 清理 + 处理待播报
  bool hasClient();          // 是否有 WebSocket 客户端连接
  void announceClientConnected();                        // 待播报：训练界面连接成功
  void announceTrainingStart(int totalShots);            // 待播报：训练开始
  void announceTrainingEnd(int totalScore, int hitCount);// 待播报：训练结束
private:
  void _setupRoutes();       // 注册路由
  void _addCORS(AsyncWebServerResponse* response); // 添加 CORS 头
  void _processPendingAnnouncements(); // 处理待播报队列
  // 待播报标志位（volatile 因跨任务设置）
  volatile bool _pendingClientConnected = false;
  volatile bool _pendingTrainStart = false;
  volatile int  _pendingTrainStartShots = 0;
  volatile bool _pendingTrainEnd = false;
  volatile int  _pendingTrainEndScore = 0;
  volatile int  _pendingTrainEndHits = 0;
};

extern WebServerMgr web;

#endif
