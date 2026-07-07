/**
 * QHHCV2.cpp - 齐护 QHHCV2 TTS 模块底层协议实现
 *
 * 来源：齐护科技官方库
 * 注意：本项目实际使用 qhhc_tts.cpp 封装，此文件为底层依赖
 */
#include "QHHCV2.h"

void QHHCV2::begin(Stream &stream)
{
    _serial = &stream;
    delay(100);
}

void QHHCV2::HC(uint8_t coding, String text, bool order, int timeout)
{
    while (_serial->available() > 0)
    {
        _serial->read();
    }
    int text_len = text.length() + 2;
    _serial->write(0xFD);
    _serial->write(text_len >> 8);
    _serial->write(text_len);
    _serial->write(0x01);
    _serial->write(coding);
    _serial->print(text);
    if(order)
        waitFinish(timeout);
}


void QHHCV2::PLAY(uint8_t type)
{
    byte FS_array[] = {0xFD, 0x00, 0x01, 0x00};
    FS_array[3] = type;
    for (int i = 0; i < 4; i++)
    {
        _serial->write(FS_array[i]);

    }
}

bool QHHCV2::waitFinish(int timeout)
{
    //V2.1发送文本完成后等待完成信号
    unsigned long startTime = millis();
    while(true)
    {
        if(timeout != 0 && millis() - startTime > timeout)
            break;
        if(_serial->available())
        {
            if(_serial->read() == 0x4F)
                return true;
        }
    }
    return false;
}