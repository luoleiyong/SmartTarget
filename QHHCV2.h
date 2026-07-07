/**
 * QHHCV2.h - 齐护 QHHCV2 TTS 模块底层协议定义
 *
 * 来源：齐护科技官方库
 * 用途：定义 QHHCV2 模块的协议常量与数据类型
 */


#include <stdio.h>
#include <Arduino.h>
#ifndef QHHCV2_cpp
#define QHHCV2_cpp

#define CODING_GB2312 0
#define CODING_GBK 1
#define CODING_BIG5 2
#define CODING_UTF16LE 3
#define CODING_UTF8 4



class QHHCV2
{
    Stream *_serial;
public:
    void begin(Stream &stream);
    void HC(uint8_t coding, String text, bool order = false, int timeout = 0);
    void PLAY(uint8_t type);
    bool waitFinish(int timeout = 0);
};


#endif
