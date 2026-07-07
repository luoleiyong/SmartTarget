/**
 * hit_detector.cpp - 命中检测与训练模式管理实现
 *
 * 实现要点：
 *   - ISR 锁存触发标志（_irqFired[]），主循环 scan() 消费，避免 TTS 阻塞期丢失命中
 *   - 冷却期内保留 ISR 标志（不清除），冷却结束后继续消费
 *   - 去抖确认：候选触发需持续 80ms 才记录为命中
 *   - 单次命中只取一环（最高分优先），避免相邻环误判
 *   - 训练模式：10 次射击，每次 5 秒，命中或超时进入下一次
 *
 * 依赖：driver/gpio.h（关闭 JTAG 下拉）
 */
#include "hit_detector.h"
#include "driver/gpio.h"  // gpio_pulldown_dis / gpio_pullup_en（修复 JTAG 下拉冲突）

// 全局实例
HitDetector hits;

// ===== GPIO 中断捕获（TTS 阻塞期间仍能记录触发）=====
static volatile bool _irqFired[5] = {false};  // 各环是否有 ISR 触发
static void IRAM_ATTR _switchISR(void* arg) {
  int r = (int)arg;
  if (!_irqFired[r]) _irqFired[r] = true;  // 锁存触发标志，主循环 scan() 消费
}

// ==================== 初始化 ====================

void HitDetector::init() {
  Serial.println("[命中] 初始化限位开关阵列...");
  // 遍历 5 个环，配置每个非 -1 的引脚为上拉输入（NO 接法，触发=LOW）
  for (int r = 0; r < 5; r++) {
    for (int c = 0; c < 4; c++) {
      int pin = RING_PINS[r][c];
      if (pin != -1) {
        pinMode(pin, INPUT_PULLUP);

        // ESP32-S3 部分引脚（如 GPIO6=MTCK）默认使能 JTAG 下拉电阻，
        // 与 INPUT_PULLUP 冲突导致电平恒为 LOW→持续误触发。
        // 用 ESP-IDF GPIO API 显式关闭下拉、使能上拉，覆盖芯片默认配置。
        // 注：GPIO6 即使关闭下拉仍可能受 JTAG 硬件干扰，已从环 3 引脚中移除。
        gpio_pulldown_dis((gpio_num_t)pin);
        gpio_pullup_en((gpio_num_t)pin);

        // 注册 FALLING 边沿中断 — TTS 阻塞期间也能捕获弹丸撞击
        attachInterruptArg(pin, _switchISR, (void*)(intptr_t)r, FALLING);

        Serial.printf("[命中] 环%d 引脚GPIO%d 已配置INPUT_PULLUP + 中断\n", r + 1, pin);
      }
    }
  }

  // 初始化候选触发状态
  for (int i = 0; i < 5; i++) {
    _candidateActive[i]   = false;
    _candidateStartMs[i]  = 0;
  }
  _lastScanMs      = 0;
  _cooldownUntilMs = 0;

  // 重置内部状态
  _playerCount = 0;
  _currentIndex = 0;

  // 添加默认选手"选手1"并切换到索引 0
  addPlayer(String("选手1"));
  _currentIndex = 0;
  Serial.println("[命中] 初始化完成，共配置15个开关，默认选手：选手1");
}

// ==================== 扫描开关 ====================

// 对目标环所有开关连续5次读取(间隔1ms)，任一开关全部LOW返回true
bool HitDetector::_ringTriggered(int r) {
  int count = RING_COUNTS[r];
  for (int s = 0; s < count; s++) {
    int pin = RING_PINS[r][s];
    if (pin < 0) continue;
    // 连续 5 次读到 LOW 才确认触发（1ms 间隔，总共 4ms 稳定窗口）
    bool allLow = true;
    for (int k = 0; k < 5; k++) {
      if (digitalRead(pin) != LOW) {
        allLow = false;
        break;
      }
      delayMicroseconds(1000);
    }
    if (allLow) return true;
  }
  return false;
}

int HitDetector::scan() {
  unsigned long now = millis();

  // 冷却期内忽略新触发，但保留 ISR 标志（不清除），冷却结束后继续消费
  if (now < _cooldownUntilMs) {
    return 0;
  }

  // 按 SENSOR_SCAN_MS 节流，避免过密轮询
  if (now - _lastScanMs < SENSOR_SCAN_MS) {
    return 0;
  }
  _lastScanMs = now;

  // 优先检查 GPIO 中断标志（TTS 阻塞期间 ISR 也能捕获触发）
  // 中断触发后直接激活候选，无需再轮询 _ringTriggered
  for (int r = 0; r < 5; r++) {
    if (_irqFired[r]) {
      _irqFired[r] = false;  // 消费标志
      if (!_candidateActive[r]) {
        _candidateActive[r]   = true;
        _candidateStartMs[r]  = now;
        Serial.printf("[IRQ] 环%d 中断触发，进入候选（去抖 %dms）\n",
                      r + 1, (int)DEBOUNCE_MS);
      }
    }
  }

  // 轮询补充：持续按压的开关（中断只捕获边沿，长按需要轮询确认）
  for (int r = 0; r < 5; r++) {
    bool trig = _ringTriggered(r);
    if (trig && !_candidateActive[r]) {
      _candidateActive[r]   = true;
      _candidateStartMs[r]  = now;
      Serial.printf("[候选] 环%d 进入候选触发（去抖 %dms）\n",
                    r + 1, (int)DEBOUNCE_MS);
    }
    // 不再清除候选：即使开关已释放，80ms 后仍确认命中
  }

  // 确认命中：从分值最高环（中心）向外扫描，首个达到去抖时长的环胜出
  for (int r = 0; r < 5; r++) {
    if (_candidateActive[r] && (now - _candidateStartMs[r] >= (unsigned long)DEBOUNCE_MS)) {
      int hitRing = r + 1;   // 转为 1..5

      // 清除所有候选，单次命中只取一环，避免相邻环误判
      for (int i = 0; i < 5; i++) {
        _candidateActive[i] = false;
      }
      _cooldownUntilMs = now + COOLDOWN_MS_EXT;   // 进入冷却

      Serial.printf("[命中] 第%d环 +%d分（冷却 %dms）\n",
                    hitRing, RING_SCORES[r], (int)COOLDOWN_MS_EXT);
      return hitRing;
    }
  }

  // 全部未触发
  return 0;
}

// ==================== 记录命中 ====================

bool HitDetector::recordHit(int ring) {
  // 环号范围校验（1-5）
  if (ring < 1 || ring > 5) {
    Serial.printf("[命中] 环号非法：%d\n", ring);
    return false;
  }

  // 获取当前选手
  Player *p = getCurrentPlayer();
  if (p == nullptr) {
    Serial.println("[命中] 无效选手");
    return false;
  }

  int score = RING_SCORES[ring - 1];

  // 更新分数与各环计数
  p->score += score;
  p->ringCounts[ring - 1]++;
  p->totalHits++;

  // 更新历史最佳峰值（undo/reset 不回滚）
  bool newBest = false;
  if (p->score > p->bestScore) {
    p->bestScore = p->score;
    newBest = true;
  }

  // 追加历史记录
  _appendHistory(*p, ring, score);

  Serial.printf("[命中] 记录成功 选手:%s 环%d 得%d分 累计%d分 总命中%d 最佳%d\n",
                p->name.c_str(), ring, score, p->score, p->totalHits, p->bestScore);
  if (newBest) {
    Serial.printf("[命中] 新历史最佳！%d分\n", p->bestScore);
  }

  // 训练模式：累加本轮训练分数/命中数/射击序号
  // 命中后重置 _shotStartTime，为下一次射击重新计时
  if (_trainState == TRAIN_RUNNING) {
    _trainTotalScore += score;
    _trainHitCount++;
    _shotIndex++;
    _shotStartTime = millis();
    Serial.printf("[训练] 第%d次命中 环%d 得%d分 本轮总分%d 命中%d\n",
                  _shotIndex, ring, score, _trainTotalScore, _trainHitCount);
    if (_shotIndex >= TRAINING_TOTAL_SHOTS) {
      finishTraining();
    }
  }

  return true;
}

// ==================== 训练模式 ====================

bool HitDetector::startTraining() {
  _cooldownUntilMs = 0;  // 清除旧冷却，确保首发射击不受影响
  _trainState = TRAIN_RUNNING;
  _shotIndex = 0;
  _trainTotalScore = 0;
  _trainHitCount = 0;
  _shotStartTime = millis();
  // 清零当前选手分数（保留 bestScore）
  resetCurrentPlayer();
  Serial.println("[训练] 训练开始");
  return true;
}

void HitDetector::finishTraining() {
  _trainState = TRAIN_FINISHED;
  Serial.printf("[训练] 训练结束 总分%d 命中%d\n", _trainTotalScore, _trainHitCount);
}

bool HitDetector::isTrainingActive() {
  return _trainState == TRAIN_RUNNING;
}

int HitDetector::getTrainState() {
  return (int)_trainState;
}

int HitDetector::getShotIndex() {
  return _shotIndex;
}

int HitDetector::getRemainingShots() {
  int rem = TRAINING_TOTAL_SHOTS - _shotIndex;
  return rem < 0 ? 0 : rem;
}

int HitDetector::getTrainTotalScore() {
  return _trainTotalScore;
}

int HitDetector::getTrainHitCount() {
  return _trainHitCount;
}

unsigned long HitDetector::getShotStartTime() {
  return _shotStartTime;
}

bool HitDetector::checkShotTimeout() {
  if (_trainState != TRAIN_RUNNING) {
    return false;
  }
  return (millis() - _shotStartTime) > SHOT_TIME_LIMIT_MS;
}

void HitDetector::recordMiss() {
  _shotIndex++;
  _shotStartTime = millis();
  Serial.printf("[训练] 第%d次脱靶\n", _shotIndex);
  if (_shotIndex >= TRAINING_TOTAL_SHOTS) {
    finishTraining();
  }
}

// 重置射击计时器 — 在 TTS 阻塞播报完成后调用，
// 避免 TTS 的长时间 delay() 吃掉 5 秒射击时间窗口
void HitDetector::resetShotTimer() {
  if (_trainState == TRAIN_RUNNING) {
    _shotStartTime = millis();
    Serial.printf("[训练] 射击计时器已重置 shotIndex=%d\n", _shotIndex);
  }
}

// ==================== 撤销上次命中 ====================

void HitDetector::undoLastHit() {
  Player *p = getCurrentPlayer();
  if (p == nullptr || p->historyCount == 0) {
    Serial.println("[命中] 撤销失败：无历史记录");
    return;
  }

  // 计算最后一条记录的索引（环形缓冲）
  int lastIdx = (p->historyHead - 1 + HIT_HISTORY_SIZE) % HIT_HISTORY_SIZE;
  HitRecord rec = p->history[lastIdx];

  // 回滚分数/各环/总命中
  p->score -= rec.score;
  p->ringCounts[rec.ring - 1]--;
  p->totalHits--;

  // 历史指针回退一位，数量减一
  p->historyHead = lastIdx;
  p->historyCount--;

  Serial.printf("[命中] 撤销成功 回滚环%d 扣%d分 当前%d分 总命中%d（最佳%d不回滚）\n",
                rec.ring, rec.score, p->score, p->totalHits, p->bestScore);
}

// ==================== 清零当前选手 ====================

void HitDetector::resetCurrentPlayer() {
  Player *p = getCurrentPlayer();
  if (p == nullptr) {
    return;
  }
  // 仅清零当前会话数据，保留 bestScore 与 name
  _resetPlayerData(*p);
}

// ==================== 清空所有选手 ====================

void HitDetector::clearAllPlayers() {
  Serial.println("[命中] 清空所有选手数据");
  _playerCount = 0;
  _currentIndex = 0;
  _cooldownUntilMs = 0;
  // 重新添加默认选手"选手1"
  addPlayer(String("选手1"));
  _currentIndex = 0;
}

// ==================== 选手管理 ====================

bool HitDetector::addPlayer(String name) {
  if (_playerCount >= MAX_PLAYERS) {
    Serial.printf("[命中] 添加选手失败：已达上限%d\n", MAX_PLAYERS);
    return false;
  }
  _resetPlayer(_players[_playerCount], name);
  _playerCount++;
  Serial.printf("[命中] 添加选手:%s 当前共%d人\n", name.c_str(), _playerCount);
  return true;
}

bool HitDetector::switchPlayer(int index) {
  if (index < 0 || index >= _playerCount) {
    Serial.printf("[命中] 切换选手失败：索引%d非法\n", index);
    return false;
  }
  _currentIndex = index;
  Serial.printf("[命中] 切换到选手:%s（索引%d）\n", _players[_currentIndex].name.c_str(), index);
  return true;
}

Player* HitDetector::getCurrentPlayer() {
  if (_playerCount == 0 || _currentIndex < 0 || _currentIndex >= _playerCount) {
    return nullptr;
  }
  return &_players[_currentIndex];
}

Player* HitDetector::getPlayer(int index) {
  if (index < 0 || index >= _playerCount) {
    return nullptr;
  }
  return &_players[index];
}

int HitDetector::getPlayerCount() {
  return _playerCount;
}

int HitDetector::getCurrentIndex() {
  return _currentIndex;
}

// ==================== 私有：选手数据重置 ====================

void HitDetector::_resetPlayer(Player &p, String name) {
  p.name = name;
  p.score = 0;
  for (int i = 0; i < 5; i++) {
    p.ringCounts[i] = 0;
  }
  p.totalHits = 0;
  p.bestScore = 0;
  p.historyCount = 0;
  p.historyHead = 0;
}

void HitDetector::_resetPlayerData(Player &p) {
  // 仅清零当前会话数据，保留 name 与 bestScore
  p.score = 0;
  for (int i = 0; i < 5; i++) {
    p.ringCounts[i] = 0;
  }
  p.totalHits = 0;
  p.historyCount = 0;
  p.historyHead = 0;
}

// ==================== 私有：追加历史记录 ====================

void HitDetector::_appendHistory(Player &p, int ring, int score) {
  // 写入当前位置
  p.history[p.historyHead].ring = ring;
  p.history[p.historyHead].score = score;
  p.history[p.historyHead].timestamp = millis();

  // 指针前移（环形）
  p.historyHead = (p.historyHead + 1) % HIT_HISTORY_SIZE;

  // 数量上限为缓冲大小
  if (p.historyCount < HIT_HISTORY_SIZE) {
    p.historyCount++;
  }
}

// ==================== JSON 输出 ====================

// 转义 JSON 字符串中的特殊字符
static void _jsonEscapeString(const String &src, String &out) {
  for (unsigned int i = 0; i < src.length(); i++) {
    char ch = src.charAt(i);
    switch (ch) {
      case '"':  out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n";  break;
      case '\r': out += "\\r";  break;
      case '\t': out += "\\t";  break;
      default:   out += ch;     break;
    }
  }
}

// 单选手精简 JSON（用于选手列表）
void HitDetector::_playerToJson(Player &p, String &out) {
  out += "{\"name\":\"";
  _jsonEscapeString(p.name, out);
  out += "\",\"score\":";
  out += String(p.score);
  out += ",\"bestScore\":";
  out += String(p.bestScore);
  out += ",\"totalHits\":";
  out += String(p.totalHits);
  out += "}";
}

// 完整状态 JSON（当前选手 + 历史）
void HitDetector::getStateJson(String &out) {
  out = "";

  Player *p = getCurrentPlayer();
  if (p == nullptr) {
    out = "{\"player\":\"\",\"index\":0,\"score\":0,\"bestScore\":0,\"totalHits\":0,\"ringCounts\":[0,0,0,0,0],\"history\":[],\"trainState\":0,\"shotIndex\":0,\"remainingShots\":10,\"trainTotalScore\":0,\"trainHitCount\":0,\"shotStartTime\":0}";
    return;
  }

  out += "{\"player\":\"";
  _jsonEscapeString(p->name, out);
  out += "\",\"index\":";
  out += String(_currentIndex);
  out += ",\"score\":";
  out += String(p->score);
  out += ",\"bestScore\":";
  out += String(p->bestScore);
  out += ",\"totalHits\":";
  out += String(p->totalHits);

  // 各环命中次数数组
  out += ",\"ringCounts\":[";
  for (int i = 0; i < 5; i++) {
    if (i > 0) out += ",";
    out += String(p->ringCounts[i]);
  }
  out += "]";

  // 历史记录（按时间顺序：最旧到最新）
  out += ",\"history\":[";
  if (p->historyCount > 0) {
    // 计算最旧记录的索引
    int start = (p->historyHead - p->historyCount + HIT_HISTORY_SIZE) % HIT_HISTORY_SIZE;
    for (int i = 0; i < p->historyCount; i++) {
      int idx = (start + i) % HIT_HISTORY_SIZE;
      if (i > 0) out += ",";
      out += "{\"ring\":";
      out += String(p->history[idx].ring);
      out += ",\"score\":";
      out += String(p->history[idx].score);
      out += ",\"ts\":";
      out += String(p->history[idx].timestamp);
      out += "}";
    }
  }
  out += "]";

  // 训练模式状态字段
  out += ",\"trainState\":";
  out += String((int)_trainState);
  out += ",\"shotIndex\":";
  out += String(_shotIndex);
  out += ",\"remainingShots\":";
  out += String(getRemainingShots());
  out += ",\"trainTotalScore\":";
  out += String(_trainTotalScore);
  out += ",\"trainHitCount\":";
  out += String(_trainHitCount);
  out += ",\"shotStartTime\":";
  out += String(_shotStartTime);
  out += "}";
}

// 选手列表 JSON
void HitDetector::getPlayersJson(String &out) {
  out = "[";
  for (int i = 0; i < _playerCount; i++) {
    if (i > 0) out += ",";
    _playerToJson(_players[i], out);
  }
  out += "]";
}

// ==================== CSV 导出 ====================

String HitDetector::getExportCSV() {
  String out;

  // UTF-8 BOM（便于 Excel 正确识别中文）
  out += "\xEF\xBB\xBF";

  // 表头
  out += "选手,总分,最佳分,总命中,环1,环2,环3,环4,环5\r\n";

  // 每行一个选手
  for (int i = 0; i < _playerCount; i++) {
    Player &p = _players[i];
    // CSV 注入防护：姓名以 = + - @ 开头时加单引号前缀，防止 Excel 公式注入
    if (p.name.length() > 0) {
      char c = p.name.charAt(0);
      if (c == '=' || c == '+' || c == '-' || c == '@') {
        out += '\'';
      }
    }
    out += p.name;
    out += ",";
    out += String(p.score);
    out += ",";
    out += String(p.bestScore);
    out += ",";
    out += String(p.totalHits);
    for (int r = 0; r < 5; r++) {
      out += ",";
      out += String(p.ringCounts[r]);
    }
    out += "\r\n";
  }

  return out;
}
