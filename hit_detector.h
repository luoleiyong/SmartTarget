/**
 * hit_detector.h - 命中检测与训练模式管理接口
 *
 * 模块职责：
 *   - 限位开关阵列扫描（5 环 × 4 开关，去抖 80ms）
 *   - GPIO 中断捕获（TTS 阻塞期间仍能记录触发）
 *   - 命中记录、分数累计、各环计数
 *   - 选手管理（最多 20 人，切换/清零/撤销）
 *   - 训练模式状态机（IDLE → RUNNING → FINISHED）
 *   - JSON/CSV 数据导出
 *
 * 关键 API：
 *   - init(): 初始化引脚与中断
 *   - scan(): 主循环调用，返回命中的环号（1-5，0=未命中）
 *   - recordHit(ring): 记录命中并更新分数
 *   - startTraining()/finishTraining(): 训练模式控制
 *   - getStateJson(out): 输出完整状态 JSON
 *
 * 硬件依赖：RING_PINS（见 config.h），INPUT_PULLUP + FALLING 中断
 */
#ifndef HIT_DETECTOR_H
#define HIT_DETECTOR_H

#include <Arduino.h>
#include "config.h"

// 单次命中记录
struct HitRecord {
  int ring;              // 环号 1-5
  int score;             // 分值
  unsigned long timestamp; // 毫秒时间戳
};

// 选手数据
struct Player {
  String name;
  int score;             // 当前累计分数
  int ringCounts[5];     // 各环命中次数
  int totalHits;         // 总命中数
  int bestScore;         // 历史最佳峰值（undo/reset 不回滚）
  HitRecord history[HIT_HISTORY_SIZE]; // 命中历史环形缓冲
  int historyCount;      // 已记录数量
  int historyHead;       // 下一条写入位置
};

// 训练模式状态机
enum TrainingState { TRAIN_IDLE, TRAIN_RUNNING, TRAIN_FINISHED };

class HitDetector {
public:
  void init();                  // 初始化开关引脚 + 默认选手
  int scan();                   // 扫描开关，返回触发的最高环号(1-5)或0（无触发/冷却中）
  bool recordHit(int ring);     // 记录命中（含冷却检查），返回是否成功记录
  void undoLastHit();           // 撤销上次命中（回滚分数/各环/总命中，bestScore 不回滚）
  void resetCurrentPlayer();    // 清零当前选手（保留 bestScore）
  void clearAllPlayers();       // 清空所有选手数据（含 bestScore）
  bool addPlayer(String name);  // 添加选手，返回是否成功
  bool switchPlayer(int index); // 切换选手，返回是否成功
  Player* getCurrentPlayer();   // 获取当前选手指针
  Player* getPlayer(int index); // 按索引获取选手
  int getPlayerCount();         // 选手数量
  int getCurrentIndex();        // 当前选手索引
  void getStateJson(String &out);  // 完整状态 JSON
  void getPlayersJson(String &out);// 选手列表 JSON
  String getExportCSV();        // CSV 导出（含 BOM）

  // ===== 训练模式 =====
  bool startTraining();            // 进入 running，重置训练计数器
  void finishTraining();           // 进入 finished
  bool isTrainingActive();         // 是否处于 running
  int getTrainState();             // 返回 _trainState（0/1/2）
  int getShotIndex();              // 当前射击序号（0-9）
  int getRemainingShots();         // 剩余次数 = 10 - shotIndex
  int getTrainTotalScore();        // 本轮训练总分
  int getTrainHitCount();          // 本轮命中次数
  unsigned long getShotStartTime();// 当前射击开始时间
  bool checkShotTimeout();         // 检查当前射击是否超时（5 秒）
  void recordMiss();               // 记录脱靶（shotIndex++，本轮命中数不变）
  void resetShotTimer();           // 重置射击计时器（TTS 播报后调用，避免 TTS 阻塞吃掉时间窗口）
private:
  Player _players[MAX_PLAYERS];
  int _playerCount = 0;
  int _currentIndex = 0;

  // ===== 限位开关去抖状态 =====
  bool _candidateActive[5];           // 各环候选触发状态
  unsigned long _candidateStartMs[5]; // 候选触发开始时间
  unsigned long _lastScanMs;          // 上次扫描时间
  unsigned long _cooldownUntilMs;     // 冷却结束时间

  // ===== 训练模式状态字段 =====
  TrainingState _trainState = TRAIN_IDLE;
  int _shotIndex = 0;
  int _trainTotalScore = 0;
  int _trainHitCount = 0;
  unsigned long _shotStartTime = 0;
  bool _ringTriggered(int ring);              // 对目标环所有开关连续5次读取，全部LOW返回true
  void _resetPlayer(Player &p, String name); // 重置选手数据（保留 bestScore=false 时清零）
  void _resetPlayerData(Player &p);          // 仅清零当前会话（保留 bestScore）
  void _appendHistory(Player &p, int ring, int score); // 追加历史记录
  void _playerToJson(Player &p, String &out); // 单选手 JSON
};

extern HitDetector hits;

#endif
