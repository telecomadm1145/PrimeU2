// svc_gdi.cpp — LCD / GDI 图形原语、虚拟 LCD / DC、光标、图标与位图字体文本渲染 HLE handler
// 基于 PRIME_OS.ROM (20250915) 帧缓冲、DC 状态与内置点阵字体逆向规范实现
#include "svc_common.h"

#include "LCD.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_set>
#include <vector>

namespace {

std::mutex g_gdi_mtx;

constexpr int LCD_W = 320;
constexpr int LCD_H = 240;

// ================================================================
//  ROM 内置 ASCII 点阵字库 (PRIME_OS.ROM 20250915)
//  - kRomFont8x16: 0x300835E8..0x30083BE8 (96 chars: 0x20..0x7F, 8x16)
//  - kRomFont6x7 : 0x30083BE8..0x30083E88 (96 chars: 0x20..0x7F, 6x7)
// ================================================================

static constexpr uint8_t kRomFont8x16[96][16] = {
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, // 0x20 ' '
    {0x00, 0x00, 0x18, 0x3C, 0x3C, 0x3C, 0x18, 0x18, 0x18, 0x00, 0x18, 0x18, 0x00, 0x00, 0x00, 0x00}, // 0x21 '!'
    {0x00, 0x66, 0x66, 0x66, 0x24, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, // 0x22 '"'
    {0x00, 0x00, 0x00, 0x6C, 0x6C, 0xFE, 0x6C, 0x6C, 0x6C, 0xFE, 0x6C, 0x6C, 0x00, 0x00, 0x00, 0x00}, // 0x23 '#'
    {0x18, 0x18, 0x7C, 0xC6, 0xC2, 0xC0, 0x7C, 0x06, 0x06, 0x86, 0xC6, 0x7C, 0x18, 0x18, 0x00, 0x00}, // 0x24 '$'
    {0x00, 0x00, 0x00, 0x00, 0xC2, 0xC6, 0x0C, 0x18, 0x30, 0x60, 0xC6, 0x86, 0x00, 0x00, 0x00, 0x00}, // 0x25 '%'
    {0x00, 0x00, 0x38, 0x6C, 0x6C, 0x38, 0x76, 0xDC, 0xCC, 0xCC, 0xCC, 0x76, 0x00, 0x00, 0x00, 0x00}, // 0x26 '&'
    {0x00, 0x30, 0x30, 0x30, 0x60, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, // 0x27 '''
    {0x00, 0x00, 0x0C, 0x18, 0x30, 0x30, 0x30, 0x30, 0x30, 0x30, 0x18, 0x0C, 0x00, 0x00, 0x00, 0x00}, // 0x28 '('
    {0x00, 0x00, 0x30, 0x18, 0x0C, 0x0C, 0x0C, 0x0C, 0x0C, 0x0C, 0x18, 0x30, 0x00, 0x00, 0x00, 0x00}, // 0x29 ')'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x66, 0x3C, 0xFF, 0x3C, 0x66, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, // 0x2A '*'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x18, 0x18, 0x7E, 0x18, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, // 0x2B '+'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x18, 0x18, 0x18, 0x30, 0x00, 0x00, 0x00}, // 0x2C ','
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFE, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, // 0x2D '-'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x18, 0x18, 0x00, 0x00, 0x00, 0x00}, // 0x2E '.'
    {0x00, 0x00, 0x00, 0x00, 0x02, 0x06, 0x0C, 0x18, 0x30, 0x60, 0xC0, 0x80, 0x00, 0x00, 0x00, 0x00}, // 0x2F '/'
    {0x00, 0x00, 0x38, 0x6C, 0xC6, 0xC6, 0xD6, 0xD6, 0xC6, 0xC6, 0x6C, 0x38, 0x00, 0x00, 0x00, 0x00}, // 0x30 '0'
    {0x00, 0x00, 0x18, 0x38, 0x78, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x7E, 0x00, 0x00, 0x00, 0x00}, // 0x31 '1'
    {0x00, 0x00, 0x7C, 0xC6, 0x06, 0x0C, 0x18, 0x30, 0x60, 0xC0, 0xC6, 0xFE, 0x00, 0x00, 0x00, 0x00}, // 0x32 '2'
    {0x00, 0x00, 0x7C, 0xC6, 0x06, 0x06, 0x3C, 0x06, 0x06, 0x06, 0xC6, 0x7C, 0x00, 0x00, 0x00, 0x00}, // 0x33 '3'
    {0x00, 0x00, 0x0C, 0x1C, 0x3C, 0x6C, 0xCC, 0xFE, 0x0C, 0x0C, 0x0C, 0x1E, 0x00, 0x00, 0x00, 0x00}, // 0x34 '4'
    {0x00, 0x00, 0xFE, 0xC0, 0xC0, 0xC0, 0xFC, 0x06, 0x06, 0x06, 0xC6, 0x7C, 0x00, 0x00, 0x00, 0x00}, // 0x35 '5'
    {0x00, 0x00, 0x38, 0x60, 0xC0, 0xC0, 0xFC, 0xC6, 0xC6, 0xC6, 0xC6, 0x7C, 0x00, 0x00, 0x00, 0x00}, // 0x36 '6'
    {0x00, 0x00, 0xFE, 0xC6, 0x06, 0x06, 0x0C, 0x18, 0x30, 0x30, 0x30, 0x30, 0x00, 0x00, 0x00, 0x00}, // 0x37 '7'
    {0x00, 0x00, 0x7C, 0xC6, 0xC6, 0xC6, 0x7C, 0xC6, 0xC6, 0xC6, 0xC6, 0x7C, 0x00, 0x00, 0x00, 0x00}, // 0x38 '8'
    {0x00, 0x00, 0x7C, 0xC6, 0xC6, 0xC6, 0x7E, 0x06, 0x06, 0x06, 0x0C, 0x78, 0x00, 0x00, 0x00, 0x00}, // 0x39 '9'
    {0x00, 0x00, 0x00, 0x00, 0x18, 0x18, 0x00, 0x00, 0x00, 0x18, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00}, // 0x3A ':'
    {0x00, 0x00, 0x00, 0x00, 0x18, 0x18, 0x00, 0x00, 0x00, 0x18, 0x18, 0x30, 0x00, 0x00, 0x00, 0x00}, // 0x3B ';'
    {0x00, 0x00, 0x00, 0x06, 0x0C, 0x18, 0x30, 0x60, 0x30, 0x18, 0x0C, 0x06, 0x00, 0x00, 0x00, 0x00}, // 0x3C '<'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x7E, 0x00, 0x00, 0x7E, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, // 0x3D '='
    {0x00, 0x00, 0x00, 0x60, 0x30, 0x18, 0x0C, 0x06, 0x0C, 0x18, 0x30, 0x60, 0x00, 0x00, 0x00, 0x00}, // 0x3E '>'
    {0x00, 0x00, 0x7C, 0xC6, 0xC6, 0x0C, 0x18, 0x18, 0x18, 0x00, 0x18, 0x18, 0x00, 0x00, 0x00, 0x00}, // 0x3F '?'
    {0x00, 0x00, 0x00, 0x7C, 0xC6, 0xC6, 0xDE, 0xDE, 0xDE, 0xDC, 0xC0, 0x7C, 0x00, 0x00, 0x00, 0x00}, // 0x40 '@'
    {0x00, 0x00, 0x10, 0x38, 0x6C, 0xC6, 0xC6, 0xFE, 0xC6, 0xC6, 0xC6, 0xC6, 0x00, 0x00, 0x00, 0x00}, // 0x41 'A'
    {0x00, 0x00, 0xFC, 0x66, 0x66, 0x66, 0x7C, 0x66, 0x66, 0x66, 0x66, 0xFC, 0x00, 0x00, 0x00, 0x00}, // 0x42 'B'
    {0x00, 0x00, 0x3C, 0x66, 0xC2, 0xC0, 0xC0, 0xC0, 0xC0, 0xC2, 0x66, 0x3C, 0x00, 0x00, 0x00, 0x00}, // 0x43 'C'
    {0x00, 0x00, 0xF8, 0x6C, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x6C, 0xF8, 0x00, 0x00, 0x00, 0x00}, // 0x44 'D'
    {0x00, 0x00, 0xFE, 0x66, 0x62, 0x68, 0x78, 0x68, 0x60, 0x62, 0x66, 0xFE, 0x00, 0x00, 0x00, 0x00}, // 0x45 'E'
    {0x00, 0x00, 0xFE, 0x66, 0x62, 0x68, 0x78, 0x68, 0x60, 0x60, 0x60, 0xF0, 0x00, 0x00, 0x00, 0x00}, // 0x46 'F'
    {0x00, 0x00, 0x3C, 0x66, 0xC2, 0xC0, 0xC0, 0xDE, 0xC6, 0xC6, 0x66, 0x3A, 0x00, 0x00, 0x00, 0x00}, // 0x47 'G'
    {0x00, 0x00, 0xC6, 0xC6, 0xC6, 0xC6, 0xFE, 0xC6, 0xC6, 0xC6, 0xC6, 0xC6, 0x00, 0x00, 0x00, 0x00}, // 0x48 'H'
    {0x00, 0x00, 0x3C, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x3C, 0x00, 0x00, 0x00, 0x00}, // 0x49 'I'
    {0x00, 0x00, 0x1E, 0x0C, 0x0C, 0x0C, 0x0C, 0x0C, 0xCC, 0xCC, 0xCC, 0x78, 0x00, 0x00, 0x00, 0x00}, // 0x4A 'J'
    {0x00, 0x00, 0xE6, 0x66, 0x66, 0x6C, 0x78, 0x78, 0x6C, 0x66, 0x66, 0xE6, 0x00, 0x00, 0x00, 0x00}, // 0x4B 'K'
    {0x00, 0x00, 0xF0, 0x60, 0x60, 0x60, 0x60, 0x60, 0x60, 0x62, 0x66, 0xFE, 0x00, 0x00, 0x00, 0x00}, // 0x4C 'L'
    {0x00, 0x00, 0xC6, 0xEE, 0xFE, 0xFE, 0xD6, 0xC6, 0xC6, 0xC6, 0xC6, 0xC6, 0x00, 0x00, 0x00, 0x00}, // 0x4D 'M'
    {0x00, 0x00, 0xC6, 0xE6, 0xF6, 0xFE, 0xDE, 0xCE, 0xC6, 0xC6, 0xC6, 0xC6, 0x00, 0x00, 0x00, 0x00}, // 0x4E 'N'
    {0x00, 0x00, 0x7C, 0xC6, 0xC6, 0xC6, 0xC6, 0xC6, 0xC6, 0xC6, 0xC6, 0x7C, 0x00, 0x00, 0x00, 0x00}, // 0x4F 'O'
    {0x00, 0x00, 0xFC, 0x66, 0x66, 0x66, 0x7C, 0x60, 0x60, 0x60, 0x60, 0xF0, 0x00, 0x00, 0x00, 0x00}, // 0x50 'P'
    {0x00, 0x00, 0x7C, 0xC6, 0xC6, 0xC6, 0xC6, 0xC6, 0xC6, 0xD6, 0xDE, 0x7C, 0x0C, 0x0E, 0x00, 0x00}, // 0x51 'Q'
    {0x00, 0x00, 0xFC, 0x66, 0x66, 0x66, 0x7C, 0x6C, 0x66, 0x66, 0x66, 0xE6, 0x00, 0x00, 0x00, 0x00}, // 0x52 'R'
    {0x00, 0x00, 0x7C, 0xC6, 0xC6, 0x60, 0x38, 0x0C, 0x06, 0xC6, 0xC6, 0x7C, 0x00, 0x00, 0x00, 0x00}, // 0x53 'S'
    {0x00, 0x00, 0x7E, 0x7E, 0x5A, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x3C, 0x00, 0x00, 0x00, 0x00}, // 0x54 'T'
    {0x00, 0x00, 0xC6, 0xC6, 0xC6, 0xC6, 0xC6, 0xC6, 0xC6, 0xC6, 0xC6, 0x7C, 0x00, 0x00, 0x00, 0x00}, // 0x55 'U'
    {0x00, 0x00, 0xC6, 0xC6, 0xC6, 0xC6, 0xC6, 0xC6, 0xC6, 0x6C, 0x38, 0x10, 0x00, 0x00, 0x00, 0x00}, // 0x56 'V'
    {0x00, 0x00, 0xC6, 0xC6, 0xC6, 0xC6, 0xD6, 0xD6, 0xD6, 0xFE, 0xEE, 0x6C, 0x00, 0x00, 0x00, 0x00}, // 0x57 'W'
    {0x00, 0x00, 0xC6, 0xC6, 0x6C, 0x7C, 0x38, 0x38, 0x7C, 0x6C, 0xC6, 0xC6, 0x00, 0x00, 0x00, 0x00}, // 0x58 'X'
    {0x00, 0x00, 0x66, 0x66, 0x66, 0x66, 0x3C, 0x18, 0x18, 0x18, 0x18, 0x3C, 0x00, 0x00, 0x00, 0x00}, // 0x59 'Y'
    {0x00, 0x00, 0xFE, 0xC6, 0x86, 0x0C, 0x18, 0x30, 0x60, 0xC2, 0xC6, 0xFE, 0x00, 0x00, 0x00, 0x00}, // 0x5A 'Z'
    {0x00, 0x00, 0x3C, 0x30, 0x30, 0x30, 0x30, 0x30, 0x30, 0x30, 0x30, 0x3C, 0x00, 0x00, 0x00, 0x00}, // 0x5B '['
    {0x00, 0x00, 0x00, 0x80, 0xC0, 0xE0, 0x70, 0x38, 0x1C, 0x0E, 0x06, 0x02, 0x00, 0x00, 0x00, 0x00}, // 0x5C 'bslash'
    {0x00, 0x00, 0x3C, 0x0C, 0x0C, 0x0C, 0x0C, 0x0C, 0x0C, 0x0C, 0x0C, 0x3C, 0x00, 0x00, 0x00, 0x00}, // 0x5D ']'
    {0x10, 0x38, 0x6C, 0xC6, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, // 0x5E '^'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0x00, 0x00}, // 0x5F '_'
    {0x30, 0x30, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, // 0x60 '`'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x78, 0x0C, 0x7C, 0xCC, 0xCC, 0xCC, 0x76, 0x00, 0x00, 0x00, 0x00}, // 0x61 'a'
    {0x00, 0x00, 0xE0, 0x60, 0x60, 0x78, 0x6C, 0x66, 0x66, 0x66, 0x66, 0x7C, 0x00, 0x00, 0x00, 0x00}, // 0x62 'b'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x7C, 0xC6, 0xC0, 0xC0, 0xC0, 0xC6, 0x7C, 0x00, 0x00, 0x00, 0x00}, // 0x63 'c'
    {0x00, 0x00, 0x1C, 0x0C, 0x0C, 0x3C, 0x6C, 0xCC, 0xCC, 0xCC, 0xCC, 0x76, 0x00, 0x00, 0x00, 0x00}, // 0x64 'd'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x7C, 0xC6, 0xFE, 0xC0, 0xC0, 0xC6, 0x7C, 0x00, 0x00, 0x00, 0x00}, // 0x65 'e'
    {0x00, 0x00, 0x38, 0x6C, 0x64, 0x60, 0xF0, 0x60, 0x60, 0x60, 0x60, 0xF0, 0x00, 0x00, 0x00, 0x00}, // 0x66 'f'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x76, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0x7C, 0x0C, 0xCC, 0x78, 0x00}, // 0x67 'g'
    {0x00, 0x00, 0xE0, 0x60, 0x60, 0x6C, 0x76, 0x66, 0x66, 0x66, 0x66, 0xE6, 0x00, 0x00, 0x00, 0x00}, // 0x68 'h'
    {0x00, 0x00, 0x18, 0x18, 0x00, 0x38, 0x18, 0x18, 0x18, 0x18, 0x18, 0x3C, 0x00, 0x00, 0x00, 0x00}, // 0x69 'i'
    {0x00, 0x00, 0x06, 0x06, 0x00, 0x0E, 0x06, 0x06, 0x06, 0x06, 0x06, 0x06, 0x66, 0x66, 0x3C, 0x00}, // 0x6A 'j'
    {0x00, 0x00, 0xE0, 0x60, 0x60, 0x66, 0x6C, 0x78, 0x78, 0x6C, 0x66, 0xE6, 0x00, 0x00, 0x00, 0x00}, // 0x6B 'k'
    {0x00, 0x00, 0x38, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x3C, 0x00, 0x00, 0x00, 0x00}, // 0x6C 'l'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0xEC, 0xFE, 0xD6, 0xD6, 0xD6, 0xD6, 0xC6, 0x00, 0x00, 0x00, 0x00}, // 0x6D 'm'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0xDC, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x00, 0x00, 0x00, 0x00}, // 0x6E 'n'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x7C, 0xC6, 0xC6, 0xC6, 0xC6, 0xC6, 0x7C, 0x00, 0x00, 0x00, 0x00}, // 0x6F 'o'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0xDC, 0x66, 0x66, 0x66, 0x66, 0x66, 0x7C, 0x60, 0x60, 0xF0, 0x00}, // 0x70 'p'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x76, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0x7C, 0x0C, 0x0C, 0x1E, 0x00}, // 0x71 'q'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0xDC, 0x76, 0x66, 0x60, 0x60, 0x60, 0xF0, 0x00, 0x00, 0x00, 0x00}, // 0x72 'r'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x7C, 0xC6, 0x60, 0x38, 0x0C, 0xC6, 0x7C, 0x00, 0x00, 0x00, 0x00}, // 0x73 's'
    {0x00, 0x00, 0x10, 0x30, 0x30, 0xFC, 0x30, 0x30, 0x30, 0x30, 0x36, 0x1C, 0x00, 0x00, 0x00, 0x00}, // 0x74 't'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0x76, 0x00, 0x00, 0x00, 0x00}, // 0x75 'u'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x66, 0x66, 0x66, 0x66, 0x66, 0x3C, 0x18, 0x00, 0x00, 0x00, 0x00}, // 0x76 'v'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0xC6, 0xC6, 0xD6, 0xD6, 0xD6, 0xFE, 0x6C, 0x00, 0x00, 0x00, 0x00}, // 0x77 'w'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0xC6, 0x6C, 0x38, 0x38, 0x38, 0x6C, 0xC6, 0x00, 0x00, 0x00, 0x00}, // 0x78 'x'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0xC6, 0xC6, 0xC6, 0xC6, 0xC6, 0xC6, 0x7E, 0x06, 0x0C, 0xF8, 0x00}, // 0x79 'y'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0xFE, 0xCC, 0x18, 0x30, 0x60, 0xC6, 0xFE, 0x00, 0x00, 0x00, 0x00}, // 0x7A 'z'
    {0x00, 0x00, 0x0E, 0x18, 0x18, 0x18, 0x70, 0x18, 0x18, 0x18, 0x18, 0x0E, 0x00, 0x00, 0x00, 0x00}, // 0x7B '{'
    {0x00, 0x00, 0x18, 0x18, 0x18, 0x18, 0x00, 0x18, 0x18, 0x18, 0x18, 0x18, 0x00, 0x00, 0x00, 0x00}, // 0x7C '|'
    {0x00, 0x00, 0x70, 0x18, 0x18, 0x18, 0x0E, 0x18, 0x18, 0x18, 0x18, 0x70, 0x00, 0x00, 0x00, 0x00}, // 0x7D '}'
    {0x00, 0x00, 0x76, 0xDC, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, // 0x7E '~'
    {0x00, 0x00, 0x00, 0x00, 0x10, 0x38, 0x6C, 0xC6, 0xC6, 0xC6, 0xFE, 0x00, 0x00, 0x00, 0x00, 0x00}, // 0x7F 'DEL'
};

static constexpr uint8_t kRomFont6x7[96][7] = {
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, // 0x20 ' '
    {0x40, 0xE0, 0xE0, 0x40, 0x40, 0x00, 0x40}, // 0x21 '!'
    {0x50, 0x50, 0xA0, 0x00, 0x00, 0x00, 0x00}, // 0x22 '"'
    {0x50, 0xF0, 0x50, 0xA0, 0xF0, 0xA0, 0x00}, // 0x23 '#'
    {0x20, 0x70, 0xA8, 0x60, 0x30, 0xA8, 0x70}, // 0x24 '$'
    {0x40, 0xA8, 0x50, 0x20, 0x50, 0xA8, 0x10}, // 0x25 '%'
    {0x50, 0xA0, 0x40, 0x60, 0xA8, 0x90, 0x68}, // 0x26 '&'
    {0x40, 0x40, 0x80, 0x00, 0x00, 0x00, 0x00}, // 0x27 '''
    {0x20, 0x40, 0x80, 0x80, 0x80, 0x40, 0x20}, // 0x28 '('
    {0x80, 0x40, 0x20, 0x20, 0x20, 0x40, 0x80}, // 0x29 ')'
    {0x20, 0xA8, 0x70, 0x70, 0xA8, 0x20, 0x00}, // 0x2A '*'
    {0x00, 0x20, 0x20, 0xF8, 0x20, 0x20, 0x00}, // 0x2B '+'
    {0x00, 0x00, 0x00, 0x00, 0x20, 0x20, 0x40}, // 0x2C ','
    {0x00, 0x00, 0x00, 0xF8, 0x00, 0x00, 0x00}, // 0x2D '-'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x60, 0x60}, // 0x2E '.'
    {0x10, 0x10, 0x20, 0x20, 0x40, 0x40, 0x80}, // 0x2F '/'
    {0x60, 0x90, 0x90, 0x90, 0x90, 0x90, 0x60}, // 0x30 '0'
    {0x20, 0x60, 0x20, 0x20, 0x20, 0x20, 0x70}, // 0x31 '1'
    {0x60, 0x90, 0x10, 0x20, 0x40, 0x80, 0xF0}, // 0x32 '2'
    {0x60, 0x90, 0x10, 0x60, 0x10, 0x90, 0x60}, // 0x33 '3'
    {0x10, 0x30, 0x50, 0x90, 0xF8, 0x10, 0x10}, // 0x34 '4'
    {0xF0, 0x80, 0xE0, 0x10, 0x10, 0x90, 0x60}, // 0x35 '5'
    {0x60, 0x90, 0x80, 0xE0, 0x90, 0x90, 0x60}, // 0x36 '6'
    {0xF0, 0x90, 0x20, 0x40, 0x40, 0x40, 0x40}, // 0x37 '7'
    {0x60, 0x90, 0x90, 0x60, 0x90, 0x90, 0x60}, // 0x38 '8'
    {0x60, 0x90, 0x90, 0x70, 0x10, 0x90, 0x60}, // 0x39 '9'
    {0x60, 0x60, 0x00, 0x00, 0x60, 0x60, 0x00}, // 0x3A ':'
    {0x60, 0x60, 0x00, 0x00, 0x60, 0x60, 0x80}, // 0x3B ';'
    {0x10, 0x20, 0x40, 0x80, 0x40, 0x20, 0x10}, // 0x3C '<'
    {0x00, 0xF8, 0x00, 0x00, 0xF8, 0x00, 0x00}, // 0x3D '='
    {0x80, 0x40, 0x20, 0x10, 0x20, 0x40, 0x80}, // 0x3E '>'
    {0x70, 0x88, 0x10, 0x20, 0x20, 0x00, 0x20}, // 0x3F '?'
    {0x30, 0x48, 0xA8, 0xD0, 0xA0, 0x88, 0x70}, // 0x40 '@'
    {0x00, 0x40, 0x60, 0x90, 0xF0, 0x90, 0x90}, // 0x41 'A'
    {0xE0, 0x90, 0x90, 0xE0, 0x90, 0x90, 0xE0}, // 0x42 'B'
    {0x60, 0x90, 0x90, 0x80, 0x80, 0x90, 0x60}, // 0x43 'C'
    {0xC0, 0xA0, 0x90, 0x90, 0x90, 0xA0, 0xC0}, // 0x44 'D'
    {0xF0, 0x80, 0x80, 0xE0, 0x80, 0x80, 0xF0}, // 0x45 'E'
    {0xF0, 0x80, 0x80, 0xE0, 0x80, 0x80, 0x80}, // 0x46 'F'
    {0x60, 0x90, 0x80, 0xB0, 0x90, 0x90, 0x60}, // 0x47 'G'
    {0x90, 0x90, 0x90, 0xF0, 0x90, 0x90, 0x90}, // 0x48 'H'
    {0x70, 0x20, 0x20, 0x20, 0x20, 0x20, 0x70}, // 0x49 'I'
    {0x10, 0x10, 0x10, 0x10, 0x90, 0x90, 0x60}, // 0x4A 'J'
    {0x90, 0xA0, 0xA0, 0xC0, 0xA0, 0xA0, 0x90}, // 0x4B 'K'
    {0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0xF0}, // 0x4C 'L'
    {0x88, 0xD8, 0xD8, 0xA8, 0xA8, 0x88, 0x88}, // 0x4D 'M'
    {0x90, 0x90, 0xD0, 0xB0, 0x90, 0x90, 0x90}, // 0x4E 'N'
    {0x70, 0x88, 0x88, 0x88, 0x88, 0x88, 0x70}, // 0x4F 'O'
    {0xE0, 0x90, 0x90, 0x90, 0xE0, 0x80, 0x80}, // 0x50 'P'
    {0x70, 0x88, 0x88, 0x88, 0xA8, 0x70, 0x08}, // 0x51 'Q'
    {0xE0, 0x90, 0x90, 0xE0, 0xA0, 0x90, 0x90}, // 0x52 'R'
    {0x60, 0x90, 0x80, 0x60, 0x10, 0x90, 0x60}, // 0x53 'S'
    {0xF8, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20}, // 0x54 'T'
    {0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x60}, // 0x55 'U'
    {0x88, 0x88, 0x88, 0x50, 0x50, 0x20, 0x20}, // 0x56 'V'
    {0x88, 0x88, 0xA8, 0xA8, 0xA8, 0x50, 0x50}, // 0x57 'W'
    {0x88, 0x88, 0x50, 0x20, 0x50, 0x88, 0x88}, // 0x58 'X'
    {0x88, 0x88, 0x50, 0x50, 0x20, 0x20, 0x20}, // 0x59 'Y'
    {0xF0, 0x10, 0x20, 0x20, 0x40, 0x80, 0xF0}, // 0x5A 'Z'
    {0xE0, 0x80, 0x80, 0x80, 0x80, 0x80, 0xE0}, // 0x5B '['
    {0x80, 0x80, 0x40, 0x40, 0x20, 0x20, 0x10}, // 0x5C 'bslash'
    {0xE0, 0x20, 0x20, 0x20, 0x20, 0x20, 0xE0}, // 0x5D ']'
    {0x20, 0x50, 0x88, 0x00, 0x00, 0x00, 0x00}, // 0x5E '^'
    {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xF8}, // 0x5F '_'
    {0x80, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00}, // 0x60 '`'
    {0x00, 0x60, 0x10, 0x70, 0x90, 0x90, 0x70}, // 0x61 'a'
    {0x80, 0x80, 0xA0, 0xD0, 0x90, 0x90, 0xE0}, // 0x62 'b'
    {0x00, 0x00, 0x60, 0x90, 0x80, 0x90, 0x60}, // 0x63 'c'
    {0x10, 0x10, 0x50, 0xB0, 0x90, 0x90, 0x70}, // 0x64 'd'
    {0x00, 0x00, 0x60, 0x90, 0xF0, 0x80, 0x70}, // 0x65 'e'
    {0x30, 0x40, 0xF0, 0x40, 0x40, 0x40, 0x40}, // 0x66 'f'
    {0x00, 0x70, 0x90, 0x90, 0x70, 0x10, 0xE0}, // 0x67 'g'
    {0x80, 0x80, 0xA0, 0xD0, 0x90, 0x90, 0x90}, // 0x68 'h'
    {0x40, 0x00, 0x40, 0x40, 0x40, 0x40, 0x40}, // 0x69 'i'
    {0x20, 0x00, 0x60, 0x20, 0x20, 0x20, 0xC0}, // 0x6A 'j'
    {0x80, 0x80, 0x90, 0xA0, 0xC0, 0xA0, 0x90}, // 0x6B 'k'
    {0x40, 0x40, 0x40, 0x40, 0x40, 0x40, 0x40}, // 0x6C 'l'
    {0x00, 0x00, 0x50, 0xA8, 0xA8, 0xA8, 0xA8}, // 0x6D 'm'
    {0x00, 0x00, 0xE0, 0x90, 0x90, 0x90, 0x90}, // 0x6E 'n'
    {0x00, 0x00, 0x60, 0x90, 0x90, 0x90, 0x60}, // 0x6F 'o'
    {0x00, 0x00, 0xE0, 0x90, 0x90, 0xE0, 0x80}, // 0x70 'p'
    {0x00, 0x00, 0x70, 0x90, 0x90, 0x70, 0x10}, // 0x71 'q'
    {0x00, 0x00, 0xB0, 0xC0, 0x80, 0x80, 0x80}, // 0x72 'r'
    {0x00, 0x00, 0x70, 0x80, 0x60, 0x10, 0xE0}, // 0x73 's'
    {0x40, 0x40, 0xF0, 0x40, 0x40, 0x40, 0x30}, // 0x74 't'
    {0x00, 0x00, 0x90, 0x90, 0x90, 0x90, 0x60}, // 0x75 'u'
    {0x00, 0x00, 0x88, 0x88, 0x50, 0x50, 0x20}, // 0x76 'v'
    {0x00, 0x00, 0x88, 0xA8, 0xA8, 0x50, 0x50}, // 0x77 'w'
    {0x00, 0x00, 0x88, 0x50, 0x20, 0x50, 0x88}, // 0x78 'x'
    {0x00, 0x90, 0x90, 0x90, 0x70, 0x10, 0xE0}, // 0x79 'y'
    {0x00, 0x00, 0xF0, 0x20, 0x40, 0x80, 0xF0}, // 0x7A 'z'
    {0x60, 0x40, 0x40, 0x80, 0x40, 0x40, 0x60}, // 0x7B '{'
    {0x40, 0x40, 0x40, 0x00, 0x40, 0x40, 0x40}, // 0x7C '|'
    {0xC0, 0x40, 0x40, 0x20, 0x40, 0x40, 0xC0}, // 0x7D '}'
    {0x00, 0x00, 0x60, 0x98, 0x00, 0x00, 0x00}, // 0x7E '~'
    {0x00, 0x00, 0x00, 0x20, 0x50, 0x88, 0xF8}, // 0x7F 'DEL'
};

// ROM 0x300C4CEE / 0x300C4CA4 / 0x300C4D38: 37 built-in font slots (0x00..0x24)
static constexpr uint16_t kFontHeightTbl[37] = {
    8,  8,  8,  8,  12, 12, 12, 12, 16, 16, 16, 16, 20, 20, 20, 20, 16, 8,  16,
    16, 12, 8,  8,  8,  8,  12, 12, 12, 12, 16, 16, 16, 16, 20, 20, 20, 20};
static constexpr uint16_t kFontWidthTbl[37] = {
    8,  8,  8,  8,  12, 12, 12, 12, 16, 16, 16, 16, 20, 20, 20, 20, 8,  8,  16,
    16, 12, 8,  8,  8,  8,  12, 12, 12, 12, 16, 16, 16, 16, 20, 20, 20, 20};
static constexpr uint16_t kFontTypeAliasTbl[37] = {
    0x25, 0x26, 0x27, 0x28, 0x25, 0x26, 0x27, 0x28, 0x25, 0x26, 0x27, 0x28, 0x25,
    0x26, 0x27, 0x28, 0x25, 0x25, 0x25, 0x26, 0x25, 0x25, 0x26, 0x27, 0x28, 0x25,
    0x26, 0x27, 0x28, 0x25, 0x26, 0x27, 0x28, 0x25, 0x26, 0x27, 0x28};

#pragma pack(push, 1)
struct GuestLCD {
  VirtPtr lcdMagicPtr;       // +0x00
  uint32_t secondBufferStart;// +0x04
  uint32_t bufferSize;       // +0x08
  uint32_t bkColor;          // +0x0C
  uint32_t transparentColor; // +0x10
  uint32_t unk14;            // +0x14
  uint32_t fgColor;          // +0x18
  uint8_t pad1c[0x18];       // +0x1C..0x33
  uint8_t fontData[0x28];    // +0x34..0x5B
  uint8_t cursorCopy[0x10];  // +0x5C..0x6B
  int16_t clipLeft;          // +0x6C
  int16_t clipTop;           // +0x6E
  int16_t clipRight;         // +0x70
  int16_t clipBottom;        // +0x72
  uint8_t pad74[0x0C];       // +0x74..0x7F
  uint32_t cursorPtr;        // +0x80
  uint16_t xRes;             // +0x84
  uint16_t yRes;             // +0x86
  uint8_t pad88[0x78];       // +0x88..0xFF
};
static_assert(sizeof(GuestLCD) == 0x100, "GuestLCD header must be 0x100 bytes");

struct GuestFontStruct {
  uint16_t fontType;  // +0x00
  uint16_t height;    // +0x02
  uint16_t width;     // +0x04
  uint16_t reserved6; // +0x06
  uint16_t charSpace; // +0x08
  uint16_t style;     // +0x0A
  uint16_t lang;      // +0x0C
  uint8_t extra[26];  // +0x0E..0x27
};
static_assert(sizeof(GuestFontStruct) == 0x28, "GuestFontStruct must be 40 bytes");

struct LoaderFileDesc {
  VirtPtr cart;
  VirtPtr parent_fd;
  uint32_t subfile_base;
  uint32_t size;
  uint32_t subfile_offset;
  int16_t unk_0x14;
  int16_t unk_0x16;
  uint32_t unk_0x18;
  uint32_t unk_0x1c;
};
#pragma pack(pop)

struct GdiState {
  uint32_t fgColor = 0x00000000;
  uint32_t bkColor = 0x00FFFFFF;
  uint32_t transparentColor = 0x00000000;
  uint32_t penStyle = 0xFFFFFFFF;
  int16_t penStyleId = 0;
  int16_t penSize = 1;
  int16_t clipLeft = 0;
  int16_t clipTop = 0;
  int16_t clipRight = LCD_W - 1;
  int16_t clipBottom = LCD_H - 1;

  // Virtual LCD & DC tracking
  VirtPtr realLcdHandle = 0;
  VirtPtr virtualLcdHandle = 0;
  VirtPtr activeLcdHandle = 0;
  VirtPtr realDcMagicOverride = 0;
  std::unordered_set<VirtPtr> virtualLcds;
  int32_t videoDevice = 0;
  int32_t supportDoubleLcd = -1;

  // Font & Printf cursor state
  uint16_t fontType = 0x10; // Default 8x16 ROM font
  uint16_t fontHeight = 16;
  uint16_t fontWidth = 8;
  uint16_t fontCharSpace = 0;
  uint16_t fontStyle = 0;
  uint16_t fontLang = 0x800;
  int32_t printX = 0;
  int32_t printY = 0;

  // Cursor state
  int16_t cursorX = 0;
  int16_t cursorY = 0;
  int16_t cursorW = 2;
  int16_t cursorH = 12;
  int16_t cursorType = 0;
  int16_t cursorLockCount = 0;
} g_gdi;

struct ActiveSurface {
  uint32_t *fb = nullptr;
  int width = 0;
  int height = 0;
  int stridePx = 0;
};

void EnsureLcdHandlesInit() {
  if (!g_gdi.realLcdHandle)
    g_gdi.realLcdHandle = sLCDHandler->GetActiveLCDPtr();
  if (!g_gdi.activeLcdHandle)
    g_gdi.activeLcdHandle = g_gdi.realLcdHandle;
}

bool IsRealLcdHandle(VirtPtr vp) {
  if (!vp)
    return false;
  EnsureLcdHandlesInit();
  if (vp == g_gdi.realLcdHandle || vp == sLCDHandler->GetActiveLCDPtr())
    return true;
  LCD *real = sLCDHandler->GetActiveLCD();
  if (real) {
    if (vp == static_cast<VirtPtr>(reinterpret_cast<uintptr_t>(real->itself)))
      return true;
    VirtPtr realMagic =
        static_cast<VirtPtr>(reinterpret_cast<uintptr_t>(real->LCDMagicPtr));
    if (vp == realMagic)
      return true;
  }
  return false;
}

LCD_MAGIC *ResolveLcdMagic(VirtPtr vp, int *outStrideBytes = nullptr) {
  if (!vp)
    return nullptr;
  EnsureLcdHandlesInit();
  LCD *real = sLCDHandler->GetActiveLCD();
  VirtPtr realMagicVp =
      real ? static_cast<VirtPtr>(reinterpret_cast<uintptr_t>(real->LCDMagicPtr))
           : 0;

  if (IsRealLcdHandle(vp)) {
    if (g_gdi.realDcMagicOverride && vp != realMagicVp) {
      auto *ov = __GET(LCD_MAGIC *, g_gdi.realDcMagicOverride);
      if (ov) {
        if (outStrideBytes)
          *outStrideBytes =
              ov->unk2_640 ? static_cast<int>(ov->unk2_640)
                           : (((ov->x_res * (ov->pixel_bits ? ov->pixel_bits : 32) + 31) / 32) * 4);
        return ov;
      }
    }
    if (real) {
      if (outStrideBytes)
        *outStrideBytes = LCD_W * 4;
      return &real->LcdMagic;
    }
    return nullptr;
  }

  auto *hdr = __GET(LCD_MAGIC *, vp);
  if (!hdr)
    return nullptr;
  if (hdr->SomeVal == 0x5850) {
    if (outStrideBytes) {
      if (real && vp == realMagicVp) {
        *outStrideBytes = LCD_W * 4;
      } else {
        int bpp = hdr->pixel_bits ? static_cast<int>(hdr->pixel_bits) : 32;
        *outStrideBytes = hdr->unk2_640
                              ? static_cast<int>(hdr->unk2_640)
                              : (((hdr->x_res * bpp + 31) / 32) * 4);
      }
    }
    return hdr;
  }

  // Otherwise treat vp as a guest LCD* whose first field is LCD_MAGIC*
  VirtPtr innerVp = *reinterpret_cast<VirtPtr *>(hdr);
  if (!innerVp)
    return nullptr;
  auto *innerHdr = __GET(LCD_MAGIC *, innerVp);
  if (!innerHdr)
    return nullptr;
  if (outStrideBytes) {
    if (real && innerVp == realMagicVp) {
      *outStrideBytes = LCD_W * 4;
    } else {
      int bpp = innerHdr->pixel_bits ? static_cast<int>(innerHdr->pixel_bits) : 32;
      *outStrideBytes = innerHdr->unk2_640
                            ? static_cast<int>(innerHdr->unk2_640)
                            : (((innerHdr->x_res * bpp + 31) / 32) * 4);
    }
  }
  return innerHdr;
}

uint8_t *GetMagicPixelData(LCD_MAGIC *hdr, VirtPtr magicVpFallback = 0) {
  if (!hdr)
    return nullptr;
  LCD *real = sLCDHandler->GetActiveLCD();
  if (real && hdr == &real->LcdMagic)
    return reinterpret_cast<uint8_t *>(real->buffer);
  if (hdr->window1_bufferstart)
    return __GET(uint8_t *, hdr->window1_bufferstart);
  uint32_t bpp = hdr->pixel_bits;
  uint32_t palBytes = (bpp > 0 && bpp <= 8) ? ((1u << bpp) << 2) : 0u;
  (void)magicVpFallback;
  return reinterpret_cast<uint8_t *>(hdr + 1) + palBytes;
}

ActiveSurface GetActiveSurface() {
  EnsureLcdHandlesInit();
  LCD *real = sLCDHandler->GetActiveLCD();
  if (!real)
    return {};

  if (!g_gdi.activeLcdHandle || IsRealLcdHandle(g_gdi.activeLcdHandle)) {
    if (g_gdi.realDcMagicOverride) {
      int strideBytes = 0;
      LCD_MAGIC *ov = ResolveLcdMagic(g_gdi.realDcMagicOverride, &strideBytes);
      if (ov && ov->x_res > 0 && ov->y_res > 0) {
        uint8_t *px = GetMagicPixelData(ov);
        if (px) {
          return {reinterpret_cast<uint32_t *>(px), ov->x_res, ov->y_res,
                  std::max(1, strideBytes / 4)};
        }
      }
    }
    return {reinterpret_cast<uint32_t *>(real->buffer), LCD_W, LCD_H, LCD_W};
  }

  int strideBytes = 0;
  LCD_MAGIC *hdr = ResolveLcdMagic(g_gdi.activeLcdHandle, &strideBytes);
  if (hdr && hdr->x_res > 0 && hdr->y_res > 0) {
    uint8_t *px = GetMagicPixelData(hdr);
    if (px) {
      return {reinterpret_cast<uint32_t *>(px), hdr->x_res, hdr->y_res,
              std::max(1, strideBytes / 4)};
    }
  }
  return {reinterpret_cast<uint32_t *>(real->buffer), LCD_W, LCD_H, LCD_W};
}

inline void PutPixelClipped(const ActiveSurface &surf, int x, int y,
                            uint32_t color) {
  if (!surf.fb)
    return;
  if (x < g_gdi.clipLeft || x > g_gdi.clipRight || y < g_gdi.clipTop ||
      y > g_gdi.clipBottom)
    return;
  if (x < 0 || x >= surf.width || y < 0 || y >= surf.height)
    return;
  surf.fb[y * surf.stridePx + x] = 0xFF000000u | (color & 0x00FFFFFFu);
}

inline void PutPenDot(const ActiveSurface &surf, int cx, int cy,
                      uint32_t color) {
  int ps = g_gdi.penSize;
  if (ps <= 1) {
    PutPixelClipped(surf, cx, cy, color);
    return;
  }
  int halfBefore = (ps - 1) / 2;
  int halfAfter = ps / 2;
  for (int dy = -halfBefore; dy <= halfAfter; ++dy) {
    for (int dx = -halfBefore; dx <= halfAfter; ++dx) {
      PutPixelClipped(surf, cx + dx, cy + dy, color);
    }
  }
}

void DrawLineInternal(const ActiveSurface &surf, int x0, int y0, int x1, int y1,
                      uint32_t color) {
  int dx = std::abs(x1 - x0);
  int sx = (x0 < x1) ? 1 : -1;
  int dy = -std::abs(y1 - y0);
  int sy = (y0 < y1) ? 1 : -1;
  int err = dx + dy;
  for (;;) {
    PutPenDot(surf, x0, y0, color);
    if (x0 == x1 && y0 == y1)
      break;
    int e2 = 2 * err;
    if (e2 >= dy) {
      err += dy;
      x0 += sx;
    }
    if (e2 <= dx) {
      err += dx;
      y0 += sy;
    }
  }
}

void FillRectInternal(const ActiveSurface &surf, int x0, int y0, int x1, int y1,
                      uint32_t color) {
  if (!surf.fb)
    return;
  if (x0 > x1)
    std::swap(x0, x1);
  if (y0 > y1)
    std::swap(y0, y1);
  x0 = std::max<int>({x0, g_gdi.clipLeft, 0});
  y0 = std::max<int>({y0, g_gdi.clipTop, 0});
  x1 = std::min<int>({x1, g_gdi.clipRight, surf.width - 1});
  y1 = std::min<int>({y1, g_gdi.clipBottom, surf.height - 1});
  if (x0 > x1 || y0 > y1)
    return;

  uint32_t px = 0xFF000000u | (color & 0x00FFFFFFu);
  for (int y = y0; y <= y1; ++y) {
    uint32_t *row = surf.fb + y * surf.stridePx;
    for (int x = x0; x <= x1; ++x)
      row[x] = px;
  }
}

void DrawHLineClipped(const ActiveSurface &surf, int x0, int x1, int y,
                      uint32_t color) {
  if (!surf.fb || y < g_gdi.clipTop || y > g_gdi.clipBottom || y < 0 ||
      y >= surf.height)
    return;
  if (x0 > x1)
    std::swap(x0, x1);
  x0 = std::max<int>({x0, g_gdi.clipLeft, 0});
  x1 = std::min<int>({x1, g_gdi.clipRight, surf.width - 1});
  if (x0 > x1)
    return;
  uint32_t px = 0xFF000000u | (color & 0x00FFFFFFu);
  uint32_t *row = surf.fb + y * surf.stridePx;
  for (int x = x0; x <= x1; ++x)
    row[x] = px;
}

void XorRectInternal(const ActiveSurface &surf, int x0, int y0, int x1, int y1,
                     uint32_t xorColor) {
  if (!surf.fb)
    return;
  if (x0 > x1)
    std::swap(x0, x1);
  if (y0 > y1)
    std::swap(y0, y1);
  x0 = std::max<int>({x0, g_gdi.clipLeft, 0});
  y0 = std::max<int>({y0, g_gdi.clipTop, 0});
  x1 = std::min<int>({x1, g_gdi.clipRight, surf.width - 1});
  y1 = std::min<int>({y1, g_gdi.clipBottom, surf.height - 1});
  if (x0 > x1 || y0 > y1)
    return;
  uint32_t mask = xorColor & 0x00FFFFFFu;
  for (int y = y0; y <= y1; ++y) {
    uint32_t *row = surf.fb + y * surf.stridePx;
    for (int x = x0; x <= x1; ++x)
      row[x] = ((row[x] ^ mask) & 0x00FFFFFFu) | 0xFF000000u;
  }
}

uint32_t CalcImageSizeExtBytes(int w, int h, int bpp) {
  if (w <= 0 || h <= 0 || bpp <= 0)
    return static_cast<uint32_t>(sizeof(LCD_MAGIC));
  uint32_t palBytes = (bpp <= 8) ? ((1u << bpp) << 2) : 0u;
  uint32_t stride =
      static_cast<uint32_t>(((static_cast<uint64_t>(w) * bpp + 31) / 32) * 4);
  return static_cast<uint32_t>(sizeof(LCD_MAGIC)) + palBytes +
         stride * static_cast<uint32_t>(h);
}

uint32_t ReadSourcePixelARGB(const LCD_MAGIC *srcHdr, const uint8_t *srcBase,
                             int srcStrideBytes, int sx, int sy,
                             bool *outIsTransparent = nullptr) {
  if (outIsTransparent)
    *outIsTransparent = false;
  int bpp = srcHdr->pixel_bits ? static_cast<int>(srcHdr->pixel_bits) : 32;
  const uint8_t *row = srcBase + sy * srcStrideBytes;
  if (bpp == 32) {
    return *reinterpret_cast<const uint32_t *>(row + sx * 4);
  }
  if (bpp == 24) {
    const uint8_t *p = row + sx * 3;
    return 0xFF000000u | static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16);
  }
  if (bpp == 16) {
    uint16_t v = *reinterpret_cast<const uint16_t *>(row + sx * 2);
    uint32_t r = ((v >> 11) & 0x1Fu) * 255u / 31u;
    uint32_t g = ((v >> 5) & 0x3Fu) * 255u / 63u;
    uint32_t b = (v & 0x1Fu) * 255u / 31u;
    return 0xFF000000u | (r << 16) | (g << 8) | b;
  }
  if (bpp == 12) {
    int byteOff = (sx * 3) / 2;
    uint32_t rgb444 = 0;
    if ((sx & 1) == 0) {
      rgb444 = row[byteOff] | ((row[byteOff + 1] & 0x0Fu) << 8);
    } else {
      rgb444 = (row[byteOff] >> 4) | (row[byteOff + 1] << 4);
    }
    uint32_t r = ((rgb444 >> 8) & 0xFu) * 17u;
    uint32_t g = ((rgb444 >> 4) & 0xFu) * 17u;
    uint32_t b = (rgb444 & 0xFu) * 17u;
    return 0xFF000000u | (r << 16) | (g << 8) | b;
  }
  const uint32_t *pal =
      srcHdr->unk1_0 ? __GET(const uint32_t *, srcHdr->unk1_0) : nullptr;
  uint32_t idx = 0;
  if (bpp == 8) {
    idx = row[sx];
  } else if (bpp == 4) {
    uint8_t b = row[sx >> 1];
    idx = (sx & 1) ? (b & 0x0Fu) : (b >> 4);
  } else if (bpp == 1) {
    uint8_t b = row[sx >> 3];
    idx = (b >> (7 - (sx & 7))) & 1u;
  }
  if (pal)
    return 0xFF000000u | (pal[idx] & 0x00FFFFFFu);
  if (bpp == 1)
    return 0xFF000000u |
           ((idx ? g_gdi.fgColor : g_gdi.bkColor) & 0x00FFFFFFu);
  return 0xFF000000u;
}

void BlitSurface(LCD_MAGIC *dstHdr, int dstStrideBytes, int dx, int dy, int w,
                 int h, LCD_MAGIC *srcHdr, int srcStrideBytes, int sx, int sy,
                 int rop, bool clipToGdi) {
  if (!dstHdr || !srcHdr || w <= 0 || h <= 0)
    return;
  uint8_t *dstBase = GetMagicPixelData(dstHdr);
  const uint8_t *srcBase = GetMagicPixelData(srcHdr);
  if (!dstBase || !srcBase)
    return;

  int dstW = dstHdr->x_res;
  int dstH = dstHdr->y_res;
  int srcW = srcHdr->x_res;
  int srcH = srcHdr->y_res;
  if (dstW <= 0 || dstH <= 0 || srcW <= 0 || srcH <= 0)
    return;

  if (dx < 0) {
    w += dx;
    sx -= dx;
    dx = 0;
  }
  if (dy < 0) {
    h += dy;
    sy -= dy;
    dy = 0;
  }
  if (sx < 0) {
    w += sx;
    dx -= sx;
    sx = 0;
  }
  if (sy < 0) {
    h += sy;
    dy -= sy;
    sy = 0;
  }
  if (dx + w > dstW)
    w = dstW - dx;
  if (dy + h > dstH)
    h = dstH - dy;
  if (sx + w > srcW)
    w = srcW - sx;
  if (sy + h > srcH)
    h = srcH - sy;
  if (w <= 0 || h <= 0)
    return;

  int dstBpp = dstHdr->pixel_bits ? static_cast<int>(dstHdr->pixel_bits) : 32;
  int dstStridePx = dstStrideBytes / 4;
  uint32_t *dstPxBase = reinterpret_cast<uint32_t *>(dstBase);

  uint8_t constAlpha = 0xFF;
  if (rop == 15) {
    uint32_t p0 = ReadSourcePixelARGB(srcHdr, srcBase, srcStrideBytes, sx, sy);
    constAlpha = static_cast<uint8_t>((p0 >> 24) & 0xFFu);
  }

  // Handle overlapping copy inside the same 32bpp surface
  bool sameBuf = (dstBase == srcBase && dstBpp == 32 &&
                  srcHdr->pixel_bits == 32 && rop == 0);
  int yStart = 0, yEnd = h, yStep = 1;
  int xStart = 0, xEnd = w, xStep = 1;
  if (sameBuf && dy > sy) {
    yStart = h - 1;
    yEnd = -1;
    yStep = -1;
  }
  if (sameBuf && dy == sy && dx > sx) {
    xStart = w - 1;
    xEnd = -1;
    xStep = -1;
  }

  uint32_t transp = g_gdi.transparentColor & 0x00FFFFFFu;

  for (int row = yStart; row != yEnd; row += yStep) {
    int ty = dy + row;
    if (clipToGdi && (ty < g_gdi.clipTop || ty > g_gdi.clipBottom))
      continue;
    uint32_t *dstRow =
        (dstBpp == 32) ? (dstPxBase + ty * dstStridePx) : nullptr;
    for (int col = xStart; col != xEnd; col += xStep) {
      int tx = dx + col;
      if (clipToGdi && (tx < g_gdi.clipLeft || tx > g_gdi.clipRight))
        continue;
      if (!dstRow)
        continue;

      uint32_t spx =
          ReadSourcePixelARGB(srcHdr, srcBase, srcStrideBytes, sx + col, sy + row);
      uint8_t alpha = static_cast<uint8_t>((spx >> 24) & 0xFFu);
      uint32_t srgb = spx & 0x00FFFFFFu;
      uint32_t drgb = dstRow[tx] & 0x00FFFFFFu;
      uint32_t out = drgb;

      switch (rop) {
      case 0: // SRCCOPY
        out = srgb;
        break;
      case 1: // Transparent color key
        if (srgb == transp)
          continue;
        out = srgb;
        break;
      case 2: // SRCAND
        out = drgb & srgb;
        break;
      case 3: // SRCPAINT (OR)
        out = drgb | srgb;
        break;
      case 4: // SRCINVERT (XOR)
        out = drgb ^ srgb;
        break;
      case 14: // 0x0E: Alpha + transparent key
        if (alpha == 0xFF) {
          if (srgb == transp)
            continue;
          out = srgb;
        } else {
          int sr = (srgb >> 16) & 0xFF, sg = (srgb >> 8) & 0xFF, sb = srgb & 0xFF;
          int dr = (drgb >> 16) & 0xFF, dg = (drgb >> 8) & 0xFF, db = drgb & 0xFF;
          int rr = dr + (((sr - dr) * alpha) >> 8);
          int rg = dg + (((sg - dg) * alpha) >> 8);
          int rb = db + (((sb - db) * alpha) >> 8);
          out = (static_cast<uint32_t>(rr & 0xFF) << 16) |
                (static_cast<uint32_t>(rg & 0xFF) << 8) |
                static_cast<uint32_t>(rb & 0xFF);
        }
        break;
      case 15: { // 0x0F: Constant alpha
        int sr = (srgb >> 16) & 0xFF, sg = (srgb >> 8) & 0xFF, sb = srgb & 0xFF;
        int dr = (drgb >> 16) & 0xFF, dg = (drgb >> 8) & 0xFF, db = drgb & 0xFF;
        int rr = dr + (((sr - dr) * constAlpha) >> 8);
        int rg = dg + (((sg - dg) * constAlpha) >> 8);
        int rb = db + (((sb - db) * constAlpha) >> 8);
        out = (static_cast<uint32_t>(rr & 0xFF) << 16) |
              (static_cast<uint32_t>(rg & 0xFF) << 8) |
              static_cast<uint32_t>(rb & 0xFF);
        break;
      }
      case 16: { // 0x10: Per-pixel alpha
        int sr = (srgb >> 16) & 0xFF, sg = (srgb >> 8) & 0xFF, sb = srgb & 0xFF;
        int dr = (drgb >> 16) & 0xFF, dg = (drgb >> 8) & 0xFF, db = drgb & 0xFF;
        int rr = dr + (((sr - dr) * alpha) >> 8);
        int rg = dg + (((sg - dg) * alpha) >> 8);
        int rb = db + (((sb - db) * alpha) >> 8);
        out = (static_cast<uint32_t>(rr & 0xFF) << 16) |
              (static_cast<uint32_t>(rg & 0xFF) << 8) |
              static_cast<uint32_t>(rb & 0xFF);
        break;
      }
      default:
        out = srgb;
        break;
      }
      dstRow[tx] = 0xFF000000u | out;
    }
  }
}

// ================================================================
//  字体度量与点阵渲染辅助函数
// ================================================================

void GetFontMetricsForType(uint32_t fontType, uint16_t &outHeight,
                           uint16_t &outCellWidth) {
  if (fontType < 37) {
    outHeight = kFontHeightTbl[fontType];
    outCellWidth = kFontWidthTbl[fontType];
    return;
  }
  if (fontType >= 0x25 && fontType <= 0x28) {
    outHeight = g_gdi.fontHeight ? g_gdi.fontHeight : 16;
    outCellWidth = outHeight;
    return;
  }
  if (fontType == g_gdi.fontType && g_gdi.fontHeight > 0) {
    outHeight = g_gdi.fontHeight;
    outCellWidth = g_gdi.fontWidth ? g_gdi.fontWidth : g_gdi.fontHeight;
    return;
  }
  outHeight = 16;
  outCellWidth = 8;
}

int GetCharWidthForFont(uint16_t ch, uint32_t fontType, uint16_t height,
                        uint16_t cellWidth) {
  if (ch == 0)
    return 0;
  if (fontType == 0x11) {
    return (ch <= 0xFFu) ? 6 : 8;
  }
  if (fontType == 0x10) {
    return (ch <= 0xFFu) ? 8 : 16;
  }
  if (ch <= 0xFFu) {
    if (height <= 8)
      return 6;
    if (cellWidth > 0 && cellWidth < height)
      return cellWidth;
    return std::max<int>(4, height / 2);
  }
  return height > 0 ? height : 16;
}

void DrawCharInternal(const ActiveSurface &surf, int x, int y, uint16_t ch,
                      uint32_t mode, int &outAdvance) {
  uint16_t fontH = g_gdi.fontHeight ? g_gdi.fontHeight : 16;
  uint16_t cellW = g_gdi.fontWidth ? g_gdi.fontWidth : 8;
  int charW = GetCharWidthForFont(ch, g_gdi.fontType, fontH, cellW);
  outAdvance = charW;
  if (!surf.fb || charW <= 0 || fontH == 0)
    return;

  uint32_t rop = mode & 0x3Fu;
  bool transparent = (rop == 0x0Eu); // ROM 0x0E = transparent
  bool invert = (rop == 1u);
  bool xorMode = (rop == 4u);
  bool underline = (mode & 0x40u) != 0;

  uint32_t fg = g_gdi.fgColor & 0x00FFFFFFu;
  uint32_t bk = g_gdi.bkColor & 0x00FFFFFFu;
  if (invert) {
    fg ^= 0x00FFFFFFu;
    bk ^= 0x00FFFFFFu;
  }

  if (ch <= 0xFFu) {
    uint16_t glyphCh = (ch >= 0x20u && ch <= 0x7Fu) ? ch : 0x20u;
    if (ch == 0x2026u)
      glyphCh = '.';
    int idx = static_cast<int>(glyphCh - 0x20u);

    if (fontH <= 8) {
      // Native ROM 6x7 glyph in (charW x fontH) cell
      for (int row = 0; row < fontH; ++row) {
        uint8_t bits = (row < 7) ? kRomFont6x7[idx][row] : 0;
        int ty = y + row;
        if (ty < g_gdi.clipTop || ty > g_gdi.clipBottom || ty < 0 ||
            ty >= surf.height)
          continue;
        for (int col = 0; col < charW; ++col) {
          int tx = x + col;
          if (tx < g_gdi.clipLeft || tx > g_gdi.clipRight || tx < 0 ||
              tx >= surf.width)
            continue;
          bool on = (col < 6) && ((bits & (0x80u >> col)) != 0);
          if (on) {
            if (xorMode)
              surf.fb[ty * surf.stridePx + tx] =
                  ((surf.fb[ty * surf.stridePx + tx] ^ fg) & 0x00FFFFFFu) |
                  0xFF000000u;
            else
              surf.fb[ty * surf.stridePx + tx] = 0xFF000000u | fg;
          } else if (!transparent && !xorMode) {
            surf.fb[ty * surf.stridePx + tx] = 0xFF000000u | bk;
          }
        }
      }
    } else if (fontH == 16 && charW == 8) {
      // Native ROM 8x16 glyph
      for (int row = 0; row < 16; ++row) {
        uint8_t bits = kRomFont8x16[idx][row];
        int ty = y + row;
        if (ty < g_gdi.clipTop || ty > g_gdi.clipBottom || ty < 0 ||
            ty >= surf.height)
          continue;
        for (int col = 0; col < 8; ++col) {
          int tx = x + col;
          if (tx < g_gdi.clipLeft || tx > g_gdi.clipRight || tx < 0 ||
              tx >= surf.width)
            continue;
          bool on = (bits & (0x80u >> col)) != 0;
          if (on) {
            if (xorMode)
              surf.fb[ty * surf.stridePx + tx] =
                  ((surf.fb[ty * surf.stridePx + tx] ^ fg) & 0x00FFFFFFu) |
                  0xFF000000u;
            else
              surf.fb[ty * surf.stridePx + tx] = 0xFF000000u | fg;
          } else if (!transparent && !xorMode) {
            surf.fb[ty * surf.stridePx + tx] = 0xFF000000u | bk;
          }
        }
      }
    } else {
      // Scaled ROM 8x16 glyph (e.g. 12px / 20px)
      for (int row = 0; row < fontH; ++row) {
        int srcRow = (row * 16) / fontH;
        uint8_t bits = kRomFont8x16[idx][srcRow];
        int ty = y + row;
        if (ty < g_gdi.clipTop || ty > g_gdi.clipBottom || ty < 0 ||
            ty >= surf.height)
          continue;
        for (int col = 0; col < charW; ++col) {
          int srcCol = (col * 8) / charW;
          int tx = x + col;
          if (tx < g_gdi.clipLeft || tx > g_gdi.clipRight || tx < 0 ||
              tx >= surf.width)
            continue;
          bool on = (bits & (0x80u >> srcCol)) != 0;
          if (on) {
            if (xorMode)
              surf.fb[ty * surf.stridePx + tx] =
                  ((surf.fb[ty * surf.stridePx + tx] ^ fg) & 0x00FFFFFFu) |
                  0xFF000000u;
            else
              surf.fb[ty * surf.stridePx + tx] = 0xFF000000u | fg;
          } else if (!transparent && !xorMode) {
            surf.fb[ty * surf.stridePx + tx] = 0xFF000000u | bk;
          }
        }
      }
    }
  } else if (ch == 0x2026u) {
    // Ellipsis '…'
    for (int row = 0; row < fontH; ++row) {
      int ty = y + row;
      if (ty < g_gdi.clipTop || ty > g_gdi.clipBottom || ty < 0 ||
          ty >= surf.height)
        continue;
      bool dotRow = (row >= fontH - 4 && row <= fontH - 3);
      for (int col = 0; col < charW; ++col) {
        int tx = x + col;
        if (tx < g_gdi.clipLeft || tx > g_gdi.clipRight || tx < 0 ||
            tx >= surf.width)
          continue;
        bool on = dotRow && (col == 1 || col == charW / 2 || col == charW - 2);
        if (on)
          surf.fb[ty * surf.stridePx + tx] = 0xFF000000u | fg;
        else if (!transparent && !xorMode)
          surf.fb[ty * surf.stridePx + tx] = 0xFF000000u | bk;
      }
    }
  } else {
    // Wide / non-ASCII fallback box outline
    for (int row = 0; row < fontH; ++row) {
      int ty = y + row;
      if (ty < g_gdi.clipTop || ty > g_gdi.clipBottom || ty < 0 ||
          ty >= surf.height)
        continue;
      for (int col = 0; col < charW; ++col) {
        int tx = x + col;
        if (tx < g_gdi.clipLeft || tx > g_gdi.clipRight || tx < 0 ||
            tx >= surf.width)
          continue;
        bool border =
            (row == 1 || row == fontH - 2 || col == 1 || col == charW - 2) &&
            (row >= 1 && row <= fontH - 2 && col >= 1 && col <= charW - 2);
        if (border)
          surf.fb[ty * surf.stridePx + tx] = 0xFF000000u | fg;
        else if (!transparent && !xorMode)
          surf.fb[ty * surf.stridePx + tx] = 0xFF000000u | bk;
      }
    }
  }

  if (underline && charW >= 2) {
    DrawHLineClipped(surf, x, x + charW - 2, y + fontH - 1, fg);
  }
}

std::vector<uint16_t> ReadGuestText(VirtPtr strVp, uint32_t mode) {
  std::vector<uint16_t> out;
  if (!strVp)
    return out;
  if ((mode & 0xB00u) != 0) {
    const char *s = __GET(const char *, strVp);
    if (!s)
      return out;
    const uint8_t *p = reinterpret_cast<const uint8_t *>(s);
    while (*p) {
      if (*p < 0x80u) {
        out.push_back(*p++);
      } else if ((*p & 0xE0u) == 0xC0u && (p[1] & 0xC0u) == 0x80u) {
        uint16_t cp =
            static_cast<uint16_t>(((p[0] & 0x1Fu) << 6) | (p[1] & 0x3Fu));
        out.push_back(cp);
        p += 2;
      } else if ((*p & 0xF0u) == 0xE0u && (p[1] & 0xC0u) == 0x80u &&
                 (p[2] & 0xC0u) == 0x80u) {
        uint16_t cp = static_cast<uint16_t>(
            ((p[0] & 0x0Fu) << 12) | ((p[1] & 0x3Fu) << 6) | (p[2] & 0x3Fu));
        out.push_back(cp);
        p += 3;
      } else {
        out.push_back(*p++);
      }
    }
  } else {
    const uint16_t *ws = __GET(const uint16_t *, strVp);
    if (!ws)
      return out;
    while (*ws)
      out.push_back(*ws++);
  }
  return out;
}

// ================================================================
//  Guest ARM AAPCS 变参格式化 (Printf / PrintfXY)
// ================================================================

struct GuestVaList {
  uint32_t regs[4]{};
  int regCount = 0;
  int regBaseIndex = 0;
  int idx = 0;
  uint32_t sp = 0;

  uint32_t next32() {
    if (idx < regCount)
      return regs[idx++];
    int stackIdx = idx - regCount;
    idx++;
    uint32_t *p =
        __GET(uint32_t *, sp + 8u + static_cast<uint32_t>(stackIdx) * 4u);
    return p ? *p : 0;
  }

  uint64_t next64() {
    int absSlot = regBaseIndex + idx;
    if (absSlot & 1)
      next32();
    uint64_t lo = next32();
    uint64_t hi = next32();
    return lo | (hi << 32);
  }
};

std::string FormatGuestPrintf(const char *fmt, GuestVaList &va) {
  std::string result;
  if (!fmt)
    return result;

  while (*fmt) {
    if (*fmt != '%') {
      result.push_back(*fmt++);
      continue;
    }
    const char *specStart = fmt++;
    if (*fmt == '%') {
      result.push_back('%');
      ++fmt;
      continue;
    }

    // Flags
    while (*fmt == '-' || *fmt == '+' || *fmt == ' ' || *fmt == '#' ||
           *fmt == '0')
      ++fmt;

    // Width
    bool dynWidth = false;
    int widthVal = 0;
    if (*fmt == '*') {
      dynWidth = true;
      widthVal = static_cast<int32_t>(va.next32());
      ++fmt;
    } else {
      while (*fmt >= '0' && *fmt <= '9')
        ++fmt;
    }

    // Precision
    bool dynPrec = false;
    int precVal = 0;
    if (*fmt == '.') {
      ++fmt;
      if (*fmt == '*') {
        dynPrec = true;
        precVal = static_cast<int32_t>(va.next32());
        ++fmt;
      } else {
        while (*fmt >= '0' && *fmt <= '9')
          ++fmt;
      }
    }

    // Length modifier
    int lenMod = 0; // 0=none, 1=h, 2=hh, 3=l, 4=ll, 5=z
    if (*fmt == 'h') {
      ++fmt;
      if (*fmt == 'h') {
        lenMod = 2;
        ++fmt;
      } else {
        lenMod = 1;
      }
    } else if (*fmt == 'l') {
      ++fmt;
      if (*fmt == 'l') {
        lenMod = 4;
        ++fmt;
      } else {
        lenMod = 3;
      }
    } else if (*fmt == 'z' || *fmt == 't') {
      lenMod = 5;
      ++fmt;
    }

    char conv = *fmt;
    if (!conv)
      break;
    ++fmt;

    std::string singleFmt(specStart, fmt);
    char buf[512];
    buf[0] = '\0';

    auto formatScalar = [&](auto val) {
      if (dynWidth && dynPrec)
        std::snprintf(buf, sizeof(buf), singleFmt.c_str(), widthVal, precVal,
                      val);
      else if (dynWidth)
        std::snprintf(buf, sizeof(buf), singleFmt.c_str(), widthVal, val);
      else if (dynPrec)
        std::snprintf(buf, sizeof(buf), singleFmt.c_str(), precVal, val);
      else
        std::snprintf(buf, sizeof(buf), singleFmt.c_str(), val);
    };

    switch (conv) {
    case 'd':
    case 'i':
      if (lenMod == 4) {
        formatScalar(static_cast<long long>(va.next64()));
      } else {
        int32_t v = static_cast<int32_t>(va.next32());
        if (lenMod == 3)
          formatScalar(static_cast<long>(v));
        else
          formatScalar(static_cast<int>(v));
      }
      result += buf;
      break;
    case 'u':
    case 'o':
    case 'x':
    case 'X':
      if (lenMod == 4) {
        formatScalar(static_cast<unsigned long long>(va.next64()));
      } else {
        uint32_t v = va.next32();
        if (lenMod == 3)
          formatScalar(static_cast<unsigned long>(v));
        else
          formatScalar(static_cast<unsigned int>(v));
      }
      result += buf;
      break;
    case 'p': {
      uint32_t v = va.next32();
      std::snprintf(buf, sizeof(buf), "0x%08X", v);
      result += buf;
      break;
    }
    case 'c': {
      int ch = static_cast<int>(va.next32() & 0xFFu);
      formatScalar(ch);
      result += buf;
      break;
    }
    case 's': {
      VirtPtr vp = va.next32();
      const char *s = vp ? __GET(const char *, vp) : nullptr;
      if (!s)
        s = "(null)";
      if (dynWidth || dynPrec) {
        if (dynWidth && dynPrec)
          std::snprintf(buf, sizeof(buf), singleFmt.c_str(), widthVal, precVal,
                        s);
        else if (dynWidth)
          std::snprintf(buf, sizeof(buf), singleFmt.c_str(), widthVal, s);
        else
          std::snprintf(buf, sizeof(buf), singleFmt.c_str(), precVal, s);
        result += buf;
      } else {
        // Use snprintf into a larger buffer if needed
        std::vector<char> sbuf(std::strlen(s) + 64);
        std::snprintf(sbuf.data(), sbuf.size(), singleFmt.c_str(), s);
        result += sbuf.data();
      }
      break;
    }
    case 'f':
    case 'F':
    case 'e':
    case 'E':
    case 'g':
    case 'G':
    case 'a':
    case 'A': {
      uint64_t raw = va.next64();
      double d = 0.0;
      std::memcpy(&d, &raw, sizeof(d));
      formatScalar(d);
      result += buf;
      break;
    }
    case 'n':
      va.next32();
      break;
    default:
      result += singleFmt;
      break;
    }
  }
  return result;
}

void PrintfScrollLine(const ActiveSurface &surf, int fontH) {
  if (!surf.fb || fontH <= 0 || fontH >= surf.height)
    return;
  int rowsToMove = surf.height - fontH;
  for (int y = 0; y < rowsToMove; ++y) {
    std::memcpy(surf.fb + y * surf.stridePx,
                surf.fb + (y + fontH) * surf.stridePx,
                static_cast<size_t>(surf.width) * sizeof(uint32_t));
  }
  uint32_t bkPx = 0xFF000000u | (g_gdi.bkColor & 0x00FFFFFFu);
  for (int y = rowsToMove; y < surf.height; ++y) {
    uint32_t *row = surf.fb + y * surf.stridePx;
    for (int x = 0; x < surf.width; ++x)
      row[x] = bkPx;
  }
}

void PrintfNewline(const ActiveSurface &surf) {
  int fontH = g_gdi.fontHeight ? g_gdi.fontHeight : 16;
  g_gdi.printX = 0;
  g_gdi.printY += fontH;
  int maxY = surf.height > 0 ? surf.height : LCD_H;
  if (g_gdi.printY + fontH > maxY) {
    PrintfScrollLine(surf, fontH);
    g_gdi.printY = std::max(0, maxY - fontH);
  }
}

void PrintfPutChar(const ActiveSurface &surf, uint8_t ch) {
  int fontH = g_gdi.fontHeight ? g_gdi.fontHeight : 16;
  int maxX = surf.width > 0 ? surf.width - 1 : LCD_W - 1;
  if (ch == '\n') {
    PrintfNewline(surf);
    return;
  }
  if (ch == '\t') {
    g_gdi.printX = (g_gdi.printX + 16) & ~15;
    if (g_gdi.printX > maxX)
      PrintfNewline(surf);
    return;
  }
  if (ch == '\r') {
    g_gdi.printX = 0;
    if (surf.fb) {
      uint32_t bkPx = 0xFF000000u | (g_gdi.bkColor & 0x00FFFFFFu);
      for (int row = 0; row < fontH; ++row) {
        int ty = g_gdi.printY + row;
        if (ty >= 0 && ty < surf.height) {
          uint32_t *dstRow = surf.fb + ty * surf.stridePx;
          for (int x = 0; x < surf.width; ++x)
            dstRow[x] = bkPx;
        }
      }
    }
    return;
  }
  if (ch == '\f') {
    g_gdi.printX = 0;
    g_gdi.printY = 0;
    return;
  }
  uint16_t cellW = g_gdi.fontWidth ? g_gdi.fontWidth : 8;
  int cw = GetCharWidthForFont(ch, g_gdi.fontType, fontH, cellW);
  if (g_gdi.printX + cw > maxX)
    PrintfNewline(surf);
  int adv = 0;
  DrawCharInternal(surf, g_gdi.printX, g_gdi.printY, ch, 0, adv);
  g_gdi.printX += adv;
}

} // namespace

// ================================================================
//  颜色 / 画笔 / 裁剪区状态
// ================================================================

uint32_t rgbSetBkColor(SystemServiceArguments *args) {
  std::lock_guard lk(g_gdi_mtx);
  uint32_t prev = g_gdi.bkColor;
  g_gdi.bkColor = args->r0;
  return prev;
}

uint32_t rgbSetColor(SystemServiceArguments *args) {
  std::lock_guard lk(g_gdi_mtx);
  uint32_t prev = g_gdi.fgColor;
  g_gdi.fgColor = args->r0;
  return prev;
}

uint32_t rgbGetBkColor(SystemServiceArguments *) {
  std::lock_guard lk(g_gdi_mtx);
  return g_gdi.bkColor;
}

uint32_t rgbGetColor(SystemServiceArguments *) {
  std::lock_guard lk(g_gdi_mtx);
  return g_gdi.fgColor;
}

uint32_t SetTransparentColor(SystemServiceArguments *args) {
  std::lock_guard lk(g_gdi_mtx);
  uint32_t prev = g_gdi.transparentColor;
  g_gdi.transparentColor = args->r0;
  return prev;
}

uint32_t GetTransparentColor(SystemServiceArguments *) {
  std::lock_guard lk(g_gdi_mtx);
  return g_gdi.transparentColor;
}

uint32_t SetPenStyle(SystemServiceArguments *args) {
  std::lock_guard lk(g_gdi_mtx);
  int16_t prevId = g_gdi.penStyleId;
  uint32_t prevMask = g_gdi.penStyle;
  int styleId = static_cast<int>(args->r0);
  uint32_t *customMaskPtr = args->r1 ? __GET(uint32_t *, args->r1) : nullptr;
  if (styleId < 0x100) {
    static constexpr uint32_t kPresetMasks[4] = {0xFFFFFFFFu, 0xAAAAAAAAu,
                                                 0xCCCCCCCCu, 0xF0F0F0F0u};
    g_gdi.penStyle = kPresetMasks[styleId & 3];
  } else if (customMaskPtr) {
    g_gdi.penStyle = *customMaskPtr;
  }
  g_gdi.penStyleId = static_cast<int16_t>(styleId);
  if (customMaskPtr)
    *customMaskPtr = prevMask;
  return static_cast<uint32_t>(static_cast<int32_t>(prevId));
}

uint32_t GetPenStyle(SystemServiceArguments *args) {
  std::lock_guard lk(g_gdi_mtx);
  if (args->r0) {
    if (uint32_t *p = __GET(uint32_t *, args->r0))
      *p = g_gdi.penStyle;
  }
  return static_cast<uint32_t>(static_cast<int32_t>(g_gdi.penStyleId));
}

uint32_t GetPenSize(SystemServiceArguments *) {
  std::lock_guard lk(g_gdi_mtx);
  return static_cast<uint32_t>(static_cast<int32_t>(g_gdi.penSize));
}

uint32_t SetPenSize(SystemServiceArguments *args) {
  std::lock_guard lk(g_gdi_mtx);
  int16_t prev = g_gdi.penSize;
  int32_t sz = static_cast<int32_t>(args->r0);
  g_gdi.penSize = static_cast<int16_t>(sz <= 0 ? 1 : sz);
  return static_cast<uint32_t>(static_cast<int32_t>(prev));
}

uint32_t SetDrawArea(SystemServiceArguments *args) {
  int left = static_cast<int32_t>(args->r0);
  int top = static_cast<int32_t>(args->r1);
  int right = static_cast<int32_t>(args->r2);
  int bottom = static_cast<int32_t>(args->r3);
  if (left < 0 || top < 0)
    return 0;
  std::lock_guard lk(g_gdi_mtx);
  ActiveSurface surf = GetActiveSurface();
  int maxW = (surf.width > 0 ? surf.width : LCD_W) - 1;
  int maxH = (surf.height > 0 ? surf.height : LCD_H) - 1;
  if (right > maxW)
    right = maxW;
  if (bottom > maxH)
    bottom = maxH;
  if (right < left || bottom < top)
    return 0;
  g_gdi.clipLeft = static_cast<int16_t>(left);
  g_gdi.clipTop = static_cast<int16_t>(top);
  g_gdi.clipRight = static_cast<int16_t>(right);
  g_gdi.clipBottom = static_cast<int16_t>(bottom);
  return 0;
}

uint32_t GetDrawArea(SystemServiceArguments *args) {
  std::lock_guard lk(g_gdi_mtx);
  if (auto *p = args->r0 ? __GET(int16_t *, args->r0) : nullptr)
    *p = g_gdi.clipLeft;
  if (auto *p = args->r1 ? __GET(int16_t *, args->r1) : nullptr)
    *p = g_gdi.clipTop;
  if (auto *p = args->r2 ? __GET(int16_t *, args->r2) : nullptr)
    *p = g_gdi.clipRight;
  if (auto *p = args->r3 ? __GET(int16_t *, args->r3) : nullptr)
    *p = g_gdi.clipBottom;
  return 0;
}

// ================================================================
//  像素 / 线条 / 几何图元
// ================================================================

uint32_t GetPixel(SystemServiceArguments *args) {
  int x = static_cast<int16_t>(args->r0);
  int y = static_cast<int16_t>(args->r1);
  std::lock_guard lk(g_gdi_mtx);
  ActiveSurface surf = GetActiveSurface();
  if (!surf.fb || x < 0 || x >= surf.width || y < 0 || y >= surf.height)
    return 0;
  return surf.fb[y * surf.stridePx + x] & 0x00FFFFFFu;
}

uint32_t SetPixel(SystemServiceArguments *args) {
  int x = static_cast<int16_t>(args->r0);
  int y = static_cast<int16_t>(args->r1);
  uint32_t color = args->r2;
  std::lock_guard lk(g_gdi_mtx);
  ActiveSurface surf = GetActiveSurface();
  PutPixelClipped(surf, x, y, color);
  return 0xFF000000u | (color & 0x00FFFFFFu);
}

uint32_t DrawLine(SystemServiceArguments *args) {
  int x0 = static_cast<int16_t>(args->r0);
  int y0 = static_cast<int16_t>(args->r1);
  int x1 = static_cast<int16_t>(args->r2);
  int y1 = static_cast<int16_t>(args->r3);
  uint32_t color = *__GET(uint32_t *, args->sp + 8);
  std::lock_guard lk(g_gdi_mtx);
  DrawLineInternal(GetActiveSurface(), x0, y0, x1, y1, color);
  return 0;
}

uint32_t DrawRect(SystemServiceArguments *args) {
  int x0 = static_cast<int16_t>(args->r0);
  int y0 = static_cast<int16_t>(args->r1);
  int x1 = static_cast<int16_t>(args->r2);
  int y1 = static_cast<int16_t>(args->r3);
  uint32_t color = *__GET(uint32_t *, args->sp + 8);
  if (x0 > x1)
    std::swap(x0, x1);
  if (y0 > y1)
    std::swap(y0, y1);
  std::lock_guard lk(g_gdi_mtx);
  ActiveSurface surf = GetActiveSurface();
  DrawLineInternal(surf, x0, y0, x1, y0, color);
  DrawLineInternal(surf, x1, y0, x1, y1, color);
  DrawLineInternal(surf, x1, y1, x0, y1, color);
  DrawLineInternal(surf, x0, y1, x0, y0, color);
  return 0;
}

uint32_t FillRect(SystemServiceArguments *args) {
  int x0 = static_cast<int16_t>(args->r0);
  int y0 = static_cast<int16_t>(args->r1);
  int x1 = static_cast<int16_t>(args->r2);
  int y1 = static_cast<int16_t>(args->r3);
  uint32_t color = *__GET(uint32_t *, args->sp + 8);
  std::lock_guard lk(g_gdi_mtx);
  FillRectInternal(GetActiveSurface(), x0, y0, x1, y1, color);
  return 0;
}

uint32_t __fillrect(SystemServiceArguments *args) {
  // r0 = LCD_MAGIC* (optional target; 0 or active LCD uses active surface)
  // r1=x0, r2=y0, r3=x1, [sp+8]=y1, [sp+12]=color
  VirtPtr targetVp = args->r0;
  int x0 = static_cast<int16_t>(args->r1);
  int y0 = static_cast<int16_t>(args->r2);
  int x1 = static_cast<int16_t>(args->r3);
  int y1 = static_cast<int16_t>(*__GET(uint32_t *, args->sp + 8));
  uint32_t color = *__GET(uint32_t *, args->sp + 12);
  std::lock_guard lk(g_gdi_mtx);
  ActiveSurface surf = GetActiveSurface();
  if (targetVp) {
    int strideBytes = 0;
    LCD_MAGIC *hdr = ResolveLcdMagic(targetVp, &strideBytes);
    if (hdr && hdr->x_res > 0 && hdr->y_res > 0) {
      uint8_t *px = GetMagicPixelData(hdr);
      if (px && (hdr->pixel_bits == 32 || hdr->pixel_bits == 0)) {
        surf = {reinterpret_cast<uint32_t *>(px), hdr->x_res, hdr->y_res,
                std::max(1, strideBytes / 4)};
      }
    }
  }
  FillRectInternal(surf, x0, y0, x1, y1, color);
  return 0;
}

uint32_t DrawRoundRect(SystemServiceArguments *args) {
  int x0 = static_cast<int16_t>(args->r0);
  int y0 = static_cast<int16_t>(args->r1);
  int x1 = static_cast<int16_t>(args->r2);
  int y1 = static_cast<int16_t>(args->r3);
  int rx = static_cast<int16_t>(*__GET(uint32_t *, args->sp + 8));
  int ry = static_cast<int16_t>(*__GET(uint32_t *, args->sp + 12));
  uint32_t color = *__GET(uint32_t *, args->sp + 16);
  if (x0 > x1)
    std::swap(x0, x1);
  if (y0 > y1)
    std::swap(y0, y1);
  rx = std::clamp(rx, 0, (x1 - x0) / 2);
  ry = std::clamp(ry, 0, (y1 - y0) / 2);

  std::lock_guard lk(g_gdi_mtx);
  ActiveSurface surf = GetActiveSurface();
  DrawLineInternal(surf, x0 + rx, y0, x1 - rx, y0, color);
  DrawLineInternal(surf, x0 + rx, y1, x1 - rx, y1, color);
  DrawLineInternal(surf, x0, y0 + ry, x0, y1 - ry, color);
  DrawLineInternal(surf, x1, y0 + ry, x1, y1 - ry, color);
  if (rx > 0 && ry > 0) {
    int steps = std::max(rx, ry) * 2;
    for (int i = 0; i <= steps; ++i) {
      double theta = (3.14159265358979323846 * 0.5) * i / steps;
      int dx = static_cast<int>(std::lround(rx * std::cos(theta)));
      int dy = static_cast<int>(std::lround(ry * std::sin(theta)));
      PutPenDot(surf, x0 + rx - dx, y0 + ry - dy, color);
      PutPenDot(surf, x1 - rx + dx, y0 + ry - dy, color);
      PutPenDot(surf, x0 + rx - dx, y1 - ry + dy, color);
      PutPenDot(surf, x1 - rx + dx, y1 - ry + dy, color);
    }
  }
  return 0;
}

uint32_t DrawCircle(SystemServiceArguments *args) {
  int cx = static_cast<int16_t>(args->r0);
  int cy = static_cast<int16_t>(args->r1);
  int r = static_cast<int16_t>(args->r2);
  uint32_t color = args->r3;
  if (r <= 0)
    return 0;

  std::lock_guard lk(g_gdi_mtx);
  ActiveSurface surf = GetActiveSurface();
  int x = r, y = 0, err = 1 - r;
  while (x >= y) {
    PutPenDot(surf, cx + x, cy + y, color);
    PutPenDot(surf, cx + y, cy + x, color);
    PutPenDot(surf, cx - y, cy + x, color);
    PutPenDot(surf, cx - x, cy + y, color);
    PutPenDot(surf, cx - x, cy - y, color);
    PutPenDot(surf, cx - y, cy - x, color);
    PutPenDot(surf, cx + y, cy - x, color);
    PutPenDot(surf, cx + x, cy - y, color);
    ++y;
    if (err < 0)
      err += 2 * y + 1;
    else {
      --x;
      err += 2 * (y - x) + 1;
    }
  }
  return 0;
}

uint32_t FillCircle(SystemServiceArguments *args) {
  int cx = static_cast<int16_t>(args->r0);
  int cy = static_cast<int16_t>(args->r1);
  int r = static_cast<int16_t>(args->r2);
  uint32_t color = args->r3;
  if (r <= 0)
    return 0;

  std::lock_guard lk(g_gdi_mtx);
  ActiveSurface surf = GetActiveSurface();
  int x = r, y = 0, err = 1 - r;
  while (x >= y) {
    DrawHLineClipped(surf, cx - x, cx + x, cy + y, color);
    DrawHLineClipped(surf, cx - x, cx + x, cy - y, color);
    DrawHLineClipped(surf, cx - y, cx + y, cy + x, color);
    DrawHLineClipped(surf, cx - y, cx + y, cy - x, color);
    ++y;
    if (err < 0)
      err += 2 * y + 1;
    else {
      --x;
      err += 2 * (y - x) + 1;
    }
  }
  return 0;
}

uint32_t DrawEllipse(SystemServiceArguments *args) {
  int cx = static_cast<int16_t>(args->r0);
  int cy = static_cast<int16_t>(args->r1);
  int rx = static_cast<int16_t>(args->r2);
  int ry = static_cast<int16_t>(args->r3);
  uint32_t color = *__GET(uint32_t *, args->sp + 8);
  if (rx <= 0 || ry <= 0)
    return 0;

  std::lock_guard lk(g_gdi_mtx);
  ActiveSurface surf = GetActiveSurface();
  double rx2 = static_cast<double>(rx) * rx;
  double ry2 = static_cast<double>(ry) * ry;
  int x = 0, y = ry;
  double dx = 0, dy = 2.0 * rx2 * y;
  double d1 = ry2 - rx2 * ry + 0.25 * rx2;
  while (dx < dy) {
    PutPenDot(surf, cx + x, cy + y, color);
    PutPenDot(surf, cx - x, cy + y, color);
    PutPenDot(surf, cx + x, cy - y, color);
    PutPenDot(surf, cx - x, cy - y, color);
    ++x;
    dx += 2.0 * ry2;
    if (d1 < 0) {
      d1 += dx + ry2;
    } else {
      --y;
      dy -= 2.0 * rx2;
      d1 += dx - dy + ry2;
    }
  }
  double d2 = ry2 * (x + 0.5) * (x + 0.5) + rx2 * (y - 1.0) * (y - 1.0) -
              rx2 * ry2;
  while (y >= 0) {
    PutPenDot(surf, cx + x, cy + y, color);
    PutPenDot(surf, cx - x, cy + y, color);
    PutPenDot(surf, cx + x, cy - y, color);
    PutPenDot(surf, cx - x, cy - y, color);
    --y;
    dy -= 2.0 * rx2;
    if (d2 > 0) {
      d2 += rx2 - dy;
    } else {
      ++x;
      dx += 2.0 * ry2;
      d2 += dx - dy + rx2;
    }
  }
  return 0;
}

uint32_t FillEllipse(SystemServiceArguments *args) {
  int cx = static_cast<int16_t>(args->r0);
  int cy = static_cast<int16_t>(args->r1);
  int rx = static_cast<int16_t>(args->r2);
  int ry = static_cast<int16_t>(args->r3);
  uint32_t color = *__GET(uint32_t *, args->sp + 8);
  if (rx <= 0 || ry <= 0)
    return 0;

  std::lock_guard lk(g_gdi_mtx);
  ActiveSurface surf = GetActiveSurface();
  for (int dy = -ry; dy <= ry; ++dy) {
    double ratio = static_cast<double>(dy) / ry;
    int span = static_cast<int>(
        std::floor(rx * std::sqrt(std::max(0.0, 1.0 - ratio * ratio))));
    DrawHLineClipped(surf, cx - span, cx + span, cy + dy, color);
  }
  return 0;
}

// ================================================================
//  清屏 / 反色 / 滚动
// ================================================================

uint32_t ClearScreen(SystemServiceArguments *args) {
  int mode = static_cast<int32_t>(args->r0);
  std::lock_guard lk(g_gdi_mtx);
  uint32_t color = (mode == 0) ? g_gdi.bkColor : g_gdi.fgColor;
  FillRectInternal(GetActiveSurface(), g_gdi.clipLeft, g_gdi.clipTop,
                   g_gdi.clipRight, g_gdi.clipBottom, color);
  return 0;
}

uint32_t ClearSetArea(SystemServiceArguments *args) {
  int x0 = static_cast<int16_t>(args->r0);
  int y0 = static_cast<int16_t>(args->r1);
  int x1 = static_cast<int16_t>(args->r2);
  int y1 = static_cast<int16_t>(args->r3);
  int useFg = static_cast<int32_t>(*__GET(uint32_t *, args->sp + 8));
  std::lock_guard lk(g_gdi_mtx);
  uint32_t color = (useFg == 0) ? g_gdi.bkColor : g_gdi.fgColor;
  FillRectInternal(GetActiveSurface(), x0, y0, x1, y1, color);
  return 0;
}

uint32_t InverseSetArea(SystemServiceArguments *args) {
  int x0 = static_cast<int16_t>(args->r0);
  int y0 = static_cast<int16_t>(args->r1);
  int x1 = static_cast<int16_t>(args->r2);
  int y1 = static_cast<int16_t>(args->r3);
  std::lock_guard lk(g_gdi_mtx);
  XorRectInternal(GetActiveSurface(), x0, y0, x1, y1, 0x00FFFFFFu);
  return 0;
}

uint32_t InverseSetAreaArc(SystemServiceArguments *args) {
  int x0 = static_cast<int16_t>(args->r0);
  int y0 = static_cast<int16_t>(args->r1);
  int x1 = static_cast<int16_t>(args->r2);
  int y1 = static_cast<int16_t>(args->r3);
  if (x0 > x1)
    std::swap(x0, x1);
  if (y0 > y1)
    std::swap(y0, y1);

  std::lock_guard lk(g_gdi_mtx);
  ActiveSurface surf = GetActiveSurface();
  if (!surf.fb)
    return 0;
  if (x1 - x0 < 8 || y1 - y0 < 8) {
    XorRectInternal(surf, x0, y0, x1, y1, 0x00FFFFFFu);
    return 0;
  }
  // ROM 0x3003965C: 9 disjoint slabs with 4px rounded corner inset
  XorRectInternal(surf, x0, y0 + 4, x0, y1 - 4, 0x00FFFFFFu);
  XorRectInternal(surf, x0 + 1, y0 + 2, x0 + 1, y1 - 2, 0x00FFFFFFu);
  XorRectInternal(surf, x0 + 2, y0 + 1, x0 + 2, y1 - 1, 0x00FFFFFFu);
  XorRectInternal(surf, x0 + 3, y0 + 1, x0 + 3, y1 - 1, 0x00FFFFFFu);
  XorRectInternal(surf, x1, y0 + 4, x1, y1 - 4, 0x00FFFFFFu);
  XorRectInternal(surf, x1 - 1, y0 + 2, x1 - 1, y1 - 2, 0x00FFFFFFu);
  XorRectInternal(surf, x1 - 2, y0 + 1, x1 - 2, y1 - 1, 0x00FFFFFFu);
  XorRectInternal(surf, x1 - 3, y0 + 1, x1 - 3, y1 - 1, 0x00FFFFFFu);
  XorRectInternal(surf, x0 + 4, y0, x1 - 4, y1, 0x00FFFFFFu);
  return 0;
}

uint32_t InverseSetAreaColor(SystemServiceArguments *args) {
  int x0 = static_cast<int16_t>(args->r0);
  int y0 = static_cast<int16_t>(args->r1);
  int x1 = static_cast<int16_t>(args->r2);
  int y1 = static_cast<int16_t>(args->r3);
  uint32_t color = *__GET(uint32_t *, args->sp + 8);
  std::lock_guard lk(g_gdi_mtx);
  XorRectInternal(GetActiveSurface(), x0, y0, x1, y1, color);
  return 0;
}

uint32_t InverseSetAreaArcColor(SystemServiceArguments *args) {
  int x0 = static_cast<int16_t>(args->r0);
  int y0 = static_cast<int16_t>(args->r1);
  int x1 = static_cast<int16_t>(args->r2);
  int y1 = static_cast<int16_t>(args->r3);
  uint32_t color = *__GET(uint32_t *, args->sp + 8);
  if (x0 > x1)
    std::swap(x0, x1);
  if (y0 > y1)
    std::swap(y0, y1);

  std::lock_guard lk(g_gdi_mtx);
  ActiveSurface surf = GetActiveSurface();
  if (!surf.fb)
    return 0;
  if (x1 - x0 < 2 || y1 - y0 < 2) {
    XorRectInternal(surf, x0, y0, x1, y1, color);
    return 0;
  }
  // ROM 0x300397FC: 1px chamfered rounded rect XORed with color
  XorRectInternal(surf, x0, y0 + 1, x0, y1 - 1, color);
  XorRectInternal(surf, x1, y0 + 1, x1, y1 - 1, color);
  XorRectInternal(surf, x0 + 1, y0, x1 - 1, y1, color);
  return 0;
}

uint32_t ScrollUp(SystemServiceArguments *args) {
  int x0 = static_cast<int16_t>(args->r0);
  int y0 = static_cast<int16_t>(args->r1);
  int x1 = static_cast<int16_t>(args->r2);
  int y1 = static_cast<int16_t>(args->r3);
  int n = static_cast<int32_t>(*__GET(uint32_t *, args->sp + 8));
  if (n <= 0)
    return 0;
  if (x0 > x1)
    std::swap(x0, x1);
  if (y0 > y1)
    std::swap(y0, y1);

  std::lock_guard lk(g_gdi_mtx);
  ActiveSurface surf = GetActiveSurface();
  if (!surf.fb)
    return 0;
  x0 = std::max<int>({x0, g_gdi.clipLeft, 0});
  y0 = std::max<int>({y0, g_gdi.clipTop, 0});
  x1 = std::min<int>({x1, g_gdi.clipRight, surf.width - 1});
  y1 = std::min<int>({y1, g_gdi.clipBottom, surf.height - 1});
  if (x0 > x1 || y0 > y1)
    return 0;

  int h = y1 - y0 + 1;
  int w = x1 - x0 + 1;
  if (n >= h) {
    FillRectInternal(surf, x0, y0, x1, y1, g_gdi.bkColor);
    return 0;
  }
  for (int y = y0; y <= y1 - n; ++y)
    memcpy(surf.fb + y * surf.stridePx + x0,
           surf.fb + (y + n) * surf.stridePx + x0, w * sizeof(uint32_t));
  FillRectInternal(surf, x0, y1 - n + 1, x1, y1, g_gdi.bkColor);
  return 0;
}

uint32_t ScrollDown(SystemServiceArguments *args) {
  int x0 = static_cast<int16_t>(args->r0);
  int y0 = static_cast<int16_t>(args->r1);
  int x1 = static_cast<int16_t>(args->r2);
  int y1 = static_cast<int16_t>(args->r3);
  int n = static_cast<int32_t>(*__GET(uint32_t *, args->sp + 8));
  if (n <= 0)
    return 0;
  if (x0 > x1)
    std::swap(x0, x1);
  if (y0 > y1)
    std::swap(y0, y1);

  std::lock_guard lk(g_gdi_mtx);
  ActiveSurface surf = GetActiveSurface();
  if (!surf.fb)
    return 0;
  x0 = std::max<int>({x0, g_gdi.clipLeft, 0});
  y0 = std::max<int>({y0, g_gdi.clipTop, 0});
  x1 = std::min<int>({x1, g_gdi.clipRight, surf.width - 1});
  y1 = std::min<int>({y1, g_gdi.clipBottom, surf.height - 1});
  if (x0 > x1 || y0 > y1)
    return 0;

  int h = y1 - y0 + 1;
  int w = x1 - x0 + 1;
  if (n >= h) {
    FillRectInternal(surf, x0, y0, x1, y1, g_gdi.bkColor);
    return 0;
  }
  for (int y = y1; y >= y0 + n; --y)
    memcpy(surf.fb + y * surf.stridePx + x0,
           surf.fb + (y - n) * surf.stridePx + x0, w * sizeof(uint32_t));
  FillRectInternal(surf, x0, y0, x1, y0 + n - 1, g_gdi.bkColor);
  return 0;
}

uint32_t ScrollLeft(SystemServiceArguments *args) {
  int x0 = static_cast<int16_t>(args->r0);
  int y0 = static_cast<int16_t>(args->r1);
  int x1 = static_cast<int16_t>(args->r2);
  int y1 = static_cast<int16_t>(args->r3);
  int n = static_cast<int32_t>(*__GET(uint32_t *, args->sp + 8));
  if (n <= 0)
    return 0;
  if (x0 > x1)
    std::swap(x0, x1);
  if (y0 > y1)
    std::swap(y0, y1);

  std::lock_guard lk(g_gdi_mtx);
  ActiveSurface surf = GetActiveSurface();
  if (!surf.fb)
    return 0;
  x0 = std::max<int>({x0, g_gdi.clipLeft, 0});
  y0 = std::max<int>({y0, g_gdi.clipTop, 0});
  x1 = std::min<int>({x1, g_gdi.clipRight, surf.width - 1});
  y1 = std::min<int>({y1, g_gdi.clipBottom, surf.height - 1});
  if (x0 > x1 || y0 > y1)
    return 0;

  int w = x1 - x0 + 1;
  if (n >= w) {
    FillRectInternal(surf, x0, y0, x1, y1, g_gdi.bkColor);
    return 0;
  }
  for (int y = y0; y <= y1; ++y)
    memmove(surf.fb + y * surf.stridePx + x0,
            surf.fb + y * surf.stridePx + x0 + n, (w - n) * sizeof(uint32_t));
  FillRectInternal(surf, x1 - n + 1, y0, x1, y1, g_gdi.bkColor);
  return 0;
}

uint32_t ScrollRight(SystemServiceArguments *args) {
  int x0 = static_cast<int16_t>(args->r0);
  int y0 = static_cast<int16_t>(args->r1);
  int x1 = static_cast<int16_t>(args->r2);
  int y1 = static_cast<int16_t>(args->r3);
  int n = static_cast<int32_t>(*__GET(uint32_t *, args->sp + 8));
  if (n <= 0)
    return 0;
  if (x0 > x1)
    std::swap(x0, x1);
  if (y0 > y1)
    std::swap(y0, y1);

  std::lock_guard lk(g_gdi_mtx);
  ActiveSurface surf = GetActiveSurface();
  if (!surf.fb)
    return 0;
  x0 = std::max<int>({x0, g_gdi.clipLeft, 0});
  y0 = std::max<int>({y0, g_gdi.clipTop, 0});
  x1 = std::min<int>({x1, g_gdi.clipRight, surf.width - 1});
  y1 = std::min<int>({y1, g_gdi.clipBottom, surf.height - 1});
  if (x0 > x1 || y0 > y1)
    return 0;

  int w = x1 - x0 + 1;
  if (n >= w) {
    FillRectInternal(surf, x0, y0, x1, y1, g_gdi.bkColor);
    return 0;
  }
  for (int y = y0; y <= y1; ++y)
    memmove(surf.fb + y * surf.stridePx + x0 + n,
            surf.fb + y * surf.stridePx + x0, (w - n) * sizeof(uint32_t));
  FillRectInternal(surf, x0, y0, x0 + n - 1, y1, g_gdi.bkColor);
  return 0;
}

// ================================================================
//  Virtual LCD / DC 对象管理 / BitBlt
//  (注: GetActiveLCD 已定义在 svc_system.cpp 中)
// ================================================================

uint32_t GetRealLCD(SystemServiceArguments *) {
  std::lock_guard lk(g_gdi_mtx);
  EnsureLcdHandlesInit();
  return g_gdi.realLcdHandle;
}

uint32_t SetRealLCD(SystemServiceArguments *args) {
  std::lock_guard lk(g_gdi_mtx);
  EnsureLcdHandlesInit();
  VirtPtr prev = g_gdi.realLcdHandle;
  if (args->r0 != 0)
    g_gdi.realLcdHandle = args->r0;
  return prev;
}

uint32_t SetActiveLCD(SystemServiceArguments *args) {
  std::lock_guard lk(g_gdi_mtx);
  EnsureLcdHandlesInit();
  VirtPtr prev = g_gdi.activeLcdHandle;
  if (args->r0 != 0) {
    g_gdi.activeLcdHandle = args->r0;
    int strideBytes = 0;
    if (LCD_MAGIC *hdr = ResolveLcdMagic(args->r0, &strideBytes)) {
      if (hdr->x_res > 0 && hdr->y_res > 0) {
        g_gdi.clipLeft = 0;
        g_gdi.clipTop = 0;
        g_gdi.clipRight = static_cast<int16_t>(hdr->x_res - 1);
        g_gdi.clipBottom = static_cast<int16_t>(hdr->y_res - 1);
      }
    }
  }
  return prev;
}

uint32_t CreateVirtualLCD(SystemServiceArguments *args) {
  int w = static_cast<int32_t>(args->r0);
  int h = static_cast<int32_t>(args->r1);
  int stride = static_cast<int32_t>(args->r2);
  if (w <= 0)
    w = LCD_W;
  if (h <= 0)
    h = LCD_H;
  int minStride = ((w * 32 + 31) / 32) * 4;
  if (stride < minStride)
    stride = minStride;

  uint32_t bufSize = static_cast<uint32_t>(stride) * static_cast<uint32_t>(h);
  uint32_t totalBytes =
      0x114u + bufSize + static_cast<uint32_t>(stride);
  VirtPtr vp = 0;
  if (sMemoryManager->DyanmicAlloc(&vp, totalBytes) != ERROR_OK || !vp)
    return 0;

  uint8_t *raw = __GET(uint8_t *, vp);
  std::memset(raw, 0, totalBytes);

  auto *lcd = reinterpret_cast<GuestLCD *>(raw);
  auto *magic = reinterpret_cast<LCD_MAGIC *>(raw + 0x100);
  VirtPtr magicVp = vp + 0x100u;
  VirtPtr bufVp = vp + 0x114u;

  std::lock_guard lk(g_gdi_mtx);
  lcd->lcdMagicPtr = magicVp;
  lcd->secondBufferStart = bufVp + bufSize;
  lcd->bufferSize = bufSize;
  lcd->bkColor = g_gdi.bkColor;
  lcd->transparentColor = g_gdi.transparentColor;
  lcd->fgColor = g_gdi.fgColor;
  lcd->clipLeft = 0;
  lcd->clipTop = 0;
  lcd->clipRight = static_cast<int16_t>(w - 1);
  lcd->clipBottom = static_cast<int16_t>(h - 1);
  lcd->xRes = static_cast<uint16_t>(w);
  lcd->yRes = static_cast<uint16_t>(h);

  magic->SomeVal = 0x5850;
  magic->x_res = static_cast<uint16_t>(w);
  magic->y_res = static_cast<uint16_t>(h);
  magic->pixel_bits = 32;
  magic->unk2_640 = static_cast<uint16_t>(stride);
  magic->brightness_level = sLCDHandler->brightness_level;
  magic->unk1_0 = 0;
  magic->window1_bufferstart = bufVp;

  g_gdi.virtualLcds.insert(vp);
  return vp;
}

uint32_t DeleteVirtualLCD(SystemServiceArguments *args) {
  VirtPtr vp = args->r0;
  if (!vp)
    return 0;
  std::lock_guard lk(g_gdi_mtx);
  EnsureLcdHandlesInit();
  if (IsRealLcdHandle(vp))
    return 0;
  if (g_gdi.activeLcdHandle == vp) {
    g_gdi.activeLcdHandle = g_gdi.realLcdHandle;
    g_gdi.clipLeft = 0;
    g_gdi.clipTop = 0;
    g_gdi.clipRight = LCD_W - 1;
    g_gdi.clipBottom = LCD_H - 1;
  }
  if (g_gdi.virtualLcdHandle == vp)
    g_gdi.virtualLcdHandle = 0;
  g_gdi.virtualLcds.erase(vp);
  sMemoryManager->DynamicFree(vp);
  return 0;
}

uint32_t SetToRealLCD(SystemServiceArguments *args) {
  int bCopy = static_cast<int32_t>(args->r0);
  std::lock_guard lk(g_gdi_mtx);
  EnsureLcdHandlesInit();
  g_gdi.activeLcdHandle = g_gdi.realLcdHandle;
  g_gdi.clipLeft = 0;
  g_gdi.clipTop = 0;
  g_gdi.clipRight = LCD_W - 1;
  g_gdi.clipBottom = LCD_H - 1;

  if (bCopy != 0 && g_gdi.virtualLcdHandle != 0) {
    int srcStride = 0, dstStride = 0;
    LCD_MAGIC *srcHdr = ResolveLcdMagic(g_gdi.virtualLcdHandle, &srcStride);
    LCD_MAGIC *dstHdr = ResolveLcdMagic(g_gdi.realLcdHandle, &dstStride);
    if (srcHdr && dstHdr) {
      int copyW = std::min<int>(srcHdr->x_res, dstHdr->x_res);
      int copyH = std::min<int>(srcHdr->y_res, dstHdr->y_res);
      BlitSurface(dstHdr, dstStride, 0, 0, copyW, copyH, srcHdr, srcStride, 0,
                  0, 0, false);
    }
  }
  return 0;
}

uint32_t SetToVirtualLCD(SystemServiceArguments *args) {
  VirtPtr vlcd = args->r0;
  int bCopy = static_cast<int32_t>(args->r1);
  std::lock_guard lk(g_gdi_mtx);
  EnsureLcdHandlesInit();
  VirtPtr prev = g_gdi.virtualLcdHandle;
  if (vlcd != 0) {
    g_gdi.virtualLcdHandle = vlcd;
    g_gdi.activeLcdHandle = vlcd;
    int dstStride = 0;
    LCD_MAGIC *dstHdr = ResolveLcdMagic(vlcd, &dstStride);
    if (dstHdr && dstHdr->x_res > 0 && dstHdr->y_res > 0) {
      g_gdi.clipLeft = 0;
      g_gdi.clipTop = 0;
      g_gdi.clipRight = static_cast<int16_t>(dstHdr->x_res - 1);
      g_gdi.clipBottom = static_cast<int16_t>(dstHdr->y_res - 1);
      if (bCopy != 0) {
        int srcStride = 0;
        LCD_MAGIC *srcHdr = ResolveLcdMagic(g_gdi.realLcdHandle, &srcStride);
        if (srcHdr) {
          int copyW = std::min<int>(srcHdr->x_res, dstHdr->x_res);
          int copyH = std::min<int>(srcHdr->y_res, dstHdr->y_res);
          BlitSurface(dstHdr, dstStride, 0, 0, copyW, copyH, srcHdr, srcStride,
                      0, 0, 0, false);
        }
      }
    }
  }
  return prev;
}

uint32_t CreateCompatibleLCD(SystemServiceArguments *args) {
  VirtPtr srcLcdVp = args->r0;
  VirtPtr vp = 0;
  if (sMemoryManager->DyanmicAlloc(&vp, 0x100u) != ERROR_OK || !vp)
    return 0;

  auto *dst = __GET(GuestLCD *, vp);
  std::memset(dst, 0, sizeof(GuestLCD));

  std::lock_guard lk(g_gdi_mtx);
  if (srcLcdVp && !IsRealLcdHandle(srcLcdVp)) {
    if (const auto *src = __GET(const GuestLCD *, srcLcdVp))
      std::memcpy(dst, src, sizeof(GuestLCD));
  } else {
    dst->bkColor = g_gdi.bkColor;
    dst->transparentColor = g_gdi.transparentColor;
    dst->fgColor = g_gdi.fgColor;
    dst->clipLeft = 0;
    dst->clipTop = 0;
    dst->clipRight = LCD_W - 1;
    dst->clipBottom = LCD_H - 1;
    dst->xRes = LCD_W;
    dst->yRes = LCD_H;
  }
  dst->lcdMagicPtr = 0;
  dst->secondBufferStart = 0;
  dst->bufferSize = 0;
  dst->cursorPtr = 0;
  g_gdi.virtualLcds.insert(vp);
  return vp;
}

uint32_t DeleteLCD(SystemServiceArguments *args) {
  VirtPtr vp = args->r0;
  if (!vp)
    return 0;
  std::lock_guard lk(g_gdi_mtx);
  EnsureLcdHandlesInit();
  if (IsRealLcdHandle(vp))
    return 0;
  if (g_gdi.activeLcdHandle == vp) {
    g_gdi.activeLcdHandle = g_gdi.realLcdHandle;
    g_gdi.clipLeft = 0;
    g_gdi.clipTop = 0;
    g_gdi.clipRight = LCD_W - 1;
    g_gdi.clipBottom = LCD_H - 1;
  }
  if (g_gdi.virtualLcdHandle == vp)
    g_gdi.virtualLcdHandle = 0;
  g_gdi.virtualLcds.erase(vp);
  sMemoryManager->DynamicFree(vp);
  return 1;
}

uint32_t SetDCObject(SystemServiceArguments *args) {
  VirtPtr lcdVp = args->r0;
  VirtPtr objVp = args->r1;
  if (!lcdVp)
    return 0;
  std::lock_guard lk(g_gdi_mtx);
  EnsureLcdHandlesInit();

  LCD_MAGIC *objHdr = objVp ? __GET(LCD_MAGIC *, objVp) : nullptr;
  if (IsRealLcdHandle(lcdVp)) {
    LCD *real = sLCDHandler->GetActiveLCD();
    VirtPtr realMagic =
        real ? static_cast<VirtPtr>(
                   reinterpret_cast<uintptr_t>(real->LCDMagicPtr))
             : 0;
    VirtPtr prev = g_gdi.realDcMagicOverride
                       ? g_gdi.realDcMagicOverride
                       : realMagic;
    g_gdi.realDcMagicOverride = (objVp == realMagic) ? 0 : objVp;
    if (IsRealLcdHandle(g_gdi.activeLcdHandle)) {
      if (objHdr && objHdr->x_res > 0 && objHdr->y_res > 0) {
        g_gdi.clipLeft = 0;
        g_gdi.clipTop = 0;
        g_gdi.clipRight = static_cast<int16_t>(objHdr->x_res - 1);
        g_gdi.clipBottom = static_cast<int16_t>(objHdr->y_res - 1);
      } else {
        g_gdi.clipLeft = 0;
        g_gdi.clipTop = 0;
        g_gdi.clipRight = LCD_W - 1;
        g_gdi.clipBottom = LCD_H - 1;
      }
    }
    return prev;
  }

  auto *lcd = __GET(GuestLCD *, lcdVp);
  if (!lcd)
    return 0;
  VirtPtr prev = lcd->lcdMagicPtr;
  lcd->lcdMagicPtr = objVp;
  if (objHdr) {
    uint32_t stride = objHdr->unk2_640
                          ? objHdr->unk2_640
                          : (((objHdr->x_res *
                               (objHdr->pixel_bits ? objHdr->pixel_bits : 32) +
                               31u) /
                              32u) *
                             4u);
    lcd->bufferSize = stride * objHdr->y_res;
    lcd->secondBufferStart = objHdr->window1_bufferstart + lcd->bufferSize;
    lcd->xRes = objHdr->x_res;
    lcd->yRes = objHdr->y_res;
    if (objHdr->x_res > 0 && objHdr->y_res > 0) {
      lcd->clipLeft = 0;
      lcd->clipTop = 0;
      lcd->clipRight = static_cast<int16_t>(objHdr->x_res - 1);
      lcd->clipBottom = static_cast<int16_t>(objHdr->y_res - 1);
      if (g_gdi.activeLcdHandle == lcdVp) {
        g_gdi.clipLeft = lcd->clipLeft;
        g_gdi.clipTop = lcd->clipTop;
        g_gdi.clipRight = lcd->clipRight;
        g_gdi.clipBottom = lcd->clipBottom;
      }
    }
  }
  return prev;
}

uint32_t SelectLCDObject(SystemServiceArguments *args) {
  if (!args->r1)
    return 0;
  return SetDCObject(args);
}

uint32_t DeleteLCDObject(SystemServiceArguments *args) {
  if (args->r0)
    sMemoryManager->DynamicFree(args->r0);
  return 0;
}

uint32_t SetCurrentVideoDevice(SystemServiceArguments *args) {
  int32_t dev = static_cast<int32_t>(args->r0);
  std::lock_guard lk(g_gdi_mtx);
  g_gdi.videoDevice = dev;
  return (dev == 0 || dev == -1) ? 0u : 0xFFFFFFFFu;
}

uint32_t SetSupportDoubleLCD(SystemServiceArguments *args) {
  int32_t flag = static_cast<int32_t>(args->r0);
  std::lock_guard lk(g_gdi_mtx);
  g_gdi.supportDoubleLcd = flag;
  return (flag == -1) ? 0u : 0xFFFFFFFFu;
}

uint32_t _BitBlt(SystemServiceArguments *args) {
  VirtPtr dstVp = args->r0;
  int dx = static_cast<int16_t>(args->r1);
  int dy = static_cast<int16_t>(args->r2);
  int w = static_cast<int16_t>(args->r3);
  int h = static_cast<int16_t>(*__GET(uint32_t *, args->sp + 8));
  VirtPtr srcVp = *__GET(VirtPtr *, args->sp + 12);
  int sx = static_cast<int16_t>(*__GET(uint32_t *, args->sp + 16));
  int sy = static_cast<int16_t>(*__GET(uint32_t *, args->sp + 20));
  int rop = static_cast<int32_t>(*__GET(uint32_t *, args->sp + 24));

  std::lock_guard lk(g_gdi_mtx);
  int dstStride = 0, srcStride = 0;
  LCD_MAGIC *dstHdr = ResolveLcdMagic(dstVp, &dstStride);
  LCD_MAGIC *srcHdr = ResolveLcdMagic(srcVp, &srcStride);
  if (!dstHdr || !srcHdr)
    return 0;
  BlitSurface(dstHdr, dstStride, dx, dy, w, h, srcHdr, srcStride, sx, sy, rop,
              false);
  return 0;
}

uint32_t GetWindowSize(SystemServiceArguments *args) {
  int x0 = static_cast<int16_t>(args->r0);
  int y0 = static_cast<int16_t>(args->r1);
  int x1 = static_cast<int16_t>(args->r2);
  int y1 = static_cast<int16_t>(args->r3);
  int w = std::abs(x1 - x0) + 1;
  int h = std::abs(y1 - y0) + 1;
  return static_cast<uint32_t>(w * h * 4 + sizeof(LCD_MAGIC));
}

uint32_t GetMaxScrX(SystemServiceArguments *) { return LCD_W - 1; }

uint32_t GetMaxScrY(SystemServiceArguments *) { return LCD_H - 1; }

// ================================================================
//  图像 / 图标缓冲操作 (ImageData / GetImage / PutImage / Graphic / Icon)
// ================================================================

static uint32_t CalcImageSizeBytes(int w, int h) {
  if (w <= 0 || h <= 0)
    return sizeof(LCD_MAGIC);
  uint32_t stride = static_cast<uint32_t>(((w * 32 + 31) / 32) * 4);
  return sizeof(LCD_MAGIC) + stride * static_cast<uint32_t>(h);
}

uint32_t GetImageSize(SystemServiceArguments *args) {
  int w = static_cast<int16_t>(args->r0);
  int h = static_cast<int16_t>(args->r1);
  return CalcImageSizeBytes(w, h);
}

uint32_t GetImageSizeExt(SystemServiceArguments *args) {
  int w = static_cast<int16_t>(args->r0);
  int h = static_cast<int16_t>(args->r1);
  int bpp = static_cast<int32_t>(args->r2);
  return CalcImageSizeExtBytes(w, h, bpp);
}

uint32_t ImageData(SystemServiceArguments *args) {
  return args->r0 ? (args->r0 + static_cast<uint32_t>(sizeof(LCD_MAGIC))) : 0;
}

uint32_t SizeofImage(SystemServiceArguments *args) {
  if (!args->r0)
    return 0;
  auto *hdr = __GET(LCD_MAGIC *, args->r0);
  if (!hdr)
    return 0;
  return CalcImageSizeBytes(hdr->x_res, hdr->y_res);
}

uint32_t FreeImage(SystemServiceArguments *args) {
  if (args->r0)
    sMemoryManager->DynamicFree(args->r0);
  return 0;
}

uint32_t CreateCompatibleImage(SystemServiceArguments *args) {
  uint16_t w = static_cast<uint16_t>(args->r0);
  uint16_t h = static_cast<uint16_t>(args->r1);
  uint32_t sz = CalcImageSizeBytes(w, h);
  VirtPtr vp = 0;
  if (sMemoryManager->DyanmicAlloc(&vp, sz) != ERROR_OK || !vp)
    return 0;
  auto *hdr = __GET(LCD_MAGIC *, vp);
  memset(hdr, 0, sz);
  hdr->SomeVal = 0x5850;
  hdr->x_res = w;
  hdr->y_res = h;
  hdr->pixel_bits = 32;
  hdr->unk2_640 = static_cast<uint16_t>(w * 4);
  hdr->brightness_level = sLCDHandler->brightness_level;
  hdr->window1_bufferstart = vp + static_cast<uint32_t>(sizeof(LCD_MAGIC));
  return vp;
}

uint32_t GetImage(SystemServiceArguments *args) {
  int x0 = static_cast<int16_t>(args->r0);
  int y0 = static_cast<int16_t>(args->r1);
  int x1 = static_cast<int16_t>(args->r2);
  int y1 = static_cast<int16_t>(args->r3);
  VirtPtr dstVp = *__GET(VirtPtr *, args->sp + 8);
  if (!dstVp)
    return 0;
  if (x0 > x1)
    std::swap(x0, x1);
  if (y0 > y1)
    std::swap(y0, y1);
  int w = x1 - x0 + 1;
  int h = y1 - y0 + 1;
  auto *hdr = __GET(LCD_MAGIC *, dstVp);
  if (!hdr)
    return 0;
  hdr->SomeVal = 0x5850;
  hdr->x_res = static_cast<uint16_t>(w);
  hdr->y_res = static_cast<uint16_t>(h);
  hdr->pixel_bits = 32;
  hdr->unk2_640 = static_cast<uint16_t>(w * 4);
  hdr->brightness_level = sLCDHandler->brightness_level;
  hdr->window1_bufferstart = dstVp + static_cast<uint32_t>(sizeof(LCD_MAGIC));

  std::lock_guard lk(g_gdi_mtx);
  ActiveSurface surf = GetActiveSurface();
  if (!surf.fb)
    return 0;
  uint32_t *dstPx = reinterpret_cast<uint32_t *>(hdr + 1);
  for (int row = 0; row < h; ++row) {
    int sy = y0 + row;
    for (int col = 0; col < w; ++col) {
      int sx = x0 + col;
      if (sx >= 0 && sx < surf.width && sy >= 0 && sy < surf.height)
        dstPx[row * w + col] = surf.fb[sy * surf.stridePx + sx];
      else
        dstPx[row * w + col] = 0xFF000000u;
    }
  }
  return 0;
}

uint32_t PutImage(SystemServiceArguments *args) {
  int dx = static_cast<int16_t>(args->r0);
  int dy = static_cast<int16_t>(args->r1);
  VirtPtr srcVp = args->r2;
  int rop = static_cast<int32_t>(args->r3);
  if (!srcVp)
    return 0;
  int srcStride = 0;
  LCD_MAGIC *hdr = ResolveLcdMagic(srcVp, &srcStride);
  if (!hdr || hdr->x_res == 0 || hdr->y_res == 0)
    return 0;

  std::lock_guard lk(g_gdi_mtx);
  EnsureLcdHandlesInit();
  int dstStride = 0;
  LCD_MAGIC *dstHdr = ResolveLcdMagic(g_gdi.activeLcdHandle, &dstStride);
  if (!dstHdr)
    return 0;
  BlitSurface(dstHdr, dstStride, dx, dy, hdr->x_res, hdr->y_res, hdr, srcStride,
              0, 0, rop, true);
  return 0;
}

uint32_t ShowGraphic(SystemServiceArguments *args) {
  int dx = static_cast<int16_t>(args->r0);
  int dy = static_cast<int16_t>(args->r1);
  VirtPtr hdrVp = args->r2;
  int rop = static_cast<int32_t>(args->r3);
  if (!hdrVp)
    return 0xFFFFFFFFu;
  int srcStride = 0;
  LCD_MAGIC *srcHdr = ResolveLcdMagic(hdrVp, &srcStride);
  if (!srcHdr || !srcHdr->window1_bufferstart)
    return 0xFFFFFFFFu;

  std::lock_guard lk(g_gdi_mtx);
  EnsureLcdHandlesInit();
  int dstStride = 0;
  LCD_MAGIC *dstHdr = ResolveLcdMagic(g_gdi.activeLcdHandle, &dstStride);
  if (!dstHdr)
    return 0xFFFFFFFFu;
  BlitSurface(dstHdr, dstStride, dx, dy, srcHdr->x_res, srcHdr->y_res, srcHdr,
              srcStride, 0, 0, rop, true);
  return 0;
}

uint32_t SizeofGraphic(SystemServiceArguments *args) {
  if (!args->r0)
    return 0;
  auto *hdr = __GET(LCD_MAGIC *, args->r0);
  if (!hdr)
    return 0;
  uint32_t bpp = hdr->pixel_bits;
  uint32_t palBytes = (bpp > 0 && bpp <= 8) ? ((1u << bpp) << 2) : 0u;
  uint32_t stride =
      hdr->unk2_640
          ? hdr->unk2_640
          : (((static_cast<uint32_t>(hdr->x_res) * bpp + 31u) / 32u) * 4u);
  return static_cast<uint32_t>(sizeof(LCD_MAGIC)) + palBytes +
         stride * static_cast<uint32_t>(hdr->y_res);
}

uint32_t InitGraphic(SystemServiceArguments *args) {
  VirtPtr hdrVp = args->r0;
  int w = static_cast<int16_t>(args->r1);
  int h = static_cast<int16_t>(args->r2);
  int bpp = static_cast<int32_t>(args->r3);
  if (!hdrVp || w <= 0 || h <= 0 || bpp <= 0)
    return 0;
  auto *hdr = __GET(LCD_MAGIC *, hdrVp);
  if (!hdr)
    return 0;

  uint32_t palBytes = (bpp <= 8) ? ((1u << bpp) << 2) : 0u;
  uint32_t stride = static_cast<uint32_t>(((w * bpp + 31) / 32) * 4);
  hdr->SomeVal = 0x5850;
  hdr->x_res = static_cast<uint16_t>(w);
  hdr->y_res = static_cast<uint16_t>(h);
  hdr->pixel_bits = static_cast<uint16_t>(bpp);
  hdr->unk2_640 = static_cast<uint16_t>(stride);
  hdr->brightness_level = sLCDHandler->brightness_level;
  hdr->unk1_0 = (palBytes == 0) ? 0u : (hdrVp + static_cast<uint32_t>(sizeof(LCD_MAGIC)));
  hdr->window1_bufferstart =
      hdrVp + static_cast<uint32_t>(sizeof(LCD_MAGIC)) + palBytes;
  return 0;
}

uint32_t CreateIcon(SystemServiceArguments *args) {
  int w = static_cast<int16_t>(args->r0);
  int h = static_cast<int16_t>(args->r1);
  int bpp = static_cast<int32_t>(args->r2);
  if (w <= 0 || h <= 0 || bpp <= 0)
    return 0;

  uint32_t sz = CalcImageSizeExtBytes(w, h, bpp);
  VirtPtr vp = 0;
  if (sMemoryManager->DyanmicAlloc(&vp, sz) != ERROR_OK || !vp)
    return 0;
  auto *hdr = __GET(LCD_MAGIC *, vp);
  std::memset(hdr, 0, sz);

  uint32_t palBytes = (bpp <= 8) ? ((1u << bpp) << 2) : 0u;
  uint32_t stride = static_cast<uint32_t>(((w * bpp + 31) / 32) * 4);
  hdr->SomeVal = 0x5850;
  hdr->x_res = static_cast<uint16_t>(w);
  hdr->y_res = static_cast<uint16_t>(h);
  hdr->pixel_bits = static_cast<uint16_t>(bpp);
  hdr->unk2_640 = static_cast<uint16_t>(stride);
  hdr->brightness_level = sLCDHandler->brightness_level;
  hdr->unk1_0 = (palBytes == 0) ? 0u : (vp + static_cast<uint32_t>(sizeof(LCD_MAGIC)));
  hdr->window1_bufferstart =
      vp + static_cast<uint32_t>(sizeof(LCD_MAGIC)) + palBytes;
  return vp;
}

uint32_t GetIndexIconOffset(SystemServiceArguments *args) {
  int32_t idx = static_cast<int32_t>(args->r0);
  VirtPtr hFileVp = args->r1;
  if (idx < 0 || !hFileVp)
    return 0xFFFFFFFFu;
  auto *stream = __GET(LoaderFileDesc *, hFileVp);
  if (!stream)
    return 0xFFFFFFFFu;

  auto readAt = [&](uint32_t relOffset, uint32_t &outVal) -> bool {
    if (relOffset + 4u > stream->size)
      return false;
    uint32_t absOff = stream->subfile_base + relOffset;
    if (stream->cart == 0 && stream->unk_0x18 != 0) {
      const uint32_t *p = __GET(const uint32_t *, stream->unk_0x18 + absOff);
      if (!p)
        return false;
      outVal = *p;
      return true;
    }
    size_t n = VFileSystem::instance().with(
        stream->cart, [&](FILE *fp, std::wstring &) -> size_t {
          if (std::fseek(fp, static_cast<long>(absOff), SEEK_SET) != 0)
            return 0;
          return std::fread(&outVal, 1, 4, fp);
        });
    return n == 4;
  };

  uint32_t firstOffset = 0;
  if (!readAt(0, firstOffset))
    return 0xFFFFFFFFu;

  uint32_t entryOff = (static_cast<uint32_t>(idx) + 1u) * 4u;
  if (entryOff > firstOffset)
    return 0xFFFFFFFFu;

  uint32_t iconOffset = 0;
  if (!readAt(entryOff, iconOffset))
    return 0xFFFFFFFFu;
  return iconOffset;
}

// ================================================================
//  光标控制 (Cursor)
// ================================================================

uint32_t SetCursorSize(SystemServiceArguments *args) {
  int16_t w = static_cast<int16_t>(args->r0);
  int16_t h = static_cast<int16_t>(args->r1);
  std::lock_guard lk(g_gdi_mtx);
  uint32_t prev = static_cast<uint16_t>(g_gdi.cursorW) |
                  (static_cast<uint32_t>(static_cast<uint16_t>(g_gdi.cursorH))
                   << 16);
  g_gdi.cursorW = w;
  g_gdi.cursorH = h;
  return prev;
}

uint32_t GetCursorSize(SystemServiceArguments *) {
  std::lock_guard lk(g_gdi_mtx);
  return static_cast<uint16_t>(g_gdi.cursorW) |
         (static_cast<uint32_t>(static_cast<uint16_t>(g_gdi.cursorH)) << 16);
}

uint32_t SetCursorPosition(SystemServiceArguments *args) {
  int16_t x = static_cast<int16_t>(args->r0);
  int16_t y = static_cast<int16_t>(args->r1);
  std::lock_guard lk(g_gdi_mtx);
  ActiveSurface surf = GetActiveSurface();
  int maxW = surf.width > 0 ? surf.width : LCD_W;
  int maxH = surf.height > 0 ? surf.height : LCD_H;
  if (x >= 0 && x <= maxW && y >= 0 && y <= maxH) {
    g_gdi.cursorX = x;
    g_gdi.cursorY = y;
  }
  return 0;
}

uint32_t GetCursorPosition(SystemServiceArguments *args) {
  std::lock_guard lk(g_gdi_mtx);
  if (auto *px = args->r0 ? __GET(int16_t *, args->r0) : nullptr)
    *px = g_gdi.cursorX;
  if (auto *py = args->r1 ? __GET(int16_t *, args->r1) : nullptr)
    *py = g_gdi.cursorY;
  return 0;
}

uint32_t SetCursorType(SystemServiceArguments *args) {
  int16_t type = static_cast<int16_t>(args->r0);
  std::lock_guard lk(g_gdi_mtx);
  int16_t prev = g_gdi.cursorType;
  int16_t baseType = static_cast<int16_t>(type & ~0x8000);
  if (baseType == 1) {
    g_gdi.cursorW = 2;
    g_gdi.cursorH = 12;
  } else if (baseType == 2) {
    g_gdi.cursorW = 4;
    g_gdi.cursorH = 12;
  }
  g_gdi.cursorType = type;
  return static_cast<uint32_t>(static_cast<int32_t>(prev));
}

uint32_t GetCursorType(SystemServiceArguments *) {
  std::lock_guard lk(g_gdi_mtx);
  return static_cast<uint32_t>(static_cast<int32_t>(g_gdi.cursorType));
}

uint32_t CursorLock(SystemServiceArguments *) {
  std::lock_guard lk(g_gdi_mtx);
  ++g_gdi.cursorLockCount;
  return 0;
}

uint32_t CursorUnlock(SystemServiceArguments *) {
  std::lock_guard lk(g_gdi_mtx);
  if (g_gdi.cursorLockCount > 0)
    --g_gdi.cursorLockCount;
  return 0;
}

// ================================================================
//  字体与文本渲染 (Font & Text)
// ================================================================

uint32_t GetCharWidth(SystemServiceArguments *args) {
  uint16_t ch = static_cast<uint16_t>(args->r0);
  uint32_t fontType = args->r1;
  std::lock_guard lk(g_gdi_mtx);
  uint16_t h = 16, cw = 8;
  GetFontMetricsForType(fontType, h, cw);
  return static_cast<uint32_t>(GetCharWidthForFont(ch, fontType, h, cw));
}

uint32_t GetFontHeight(SystemServiceArguments *args) {
  uint32_t fontType = args->r0;
  std::lock_guard lk(g_gdi_mtx);
  uint16_t h = 16, cw = 8;
  GetFontMetricsForType(fontType, h, cw);
  return static_cast<uint32_t>(h);
}

uint32_t GetFontType(SystemServiceArguments *) {
  std::lock_guard lk(g_gdi_mtx);
  return static_cast<uint32_t>(g_gdi.fontType);
}

uint32_t SetFontType(SystemServiceArguments *args) {
  uint32_t fontType = args->r0;
  std::lock_guard lk(g_gdi_mtx);
  uint16_t prev = g_gdi.fontType;
  if (fontType < 37) {
    g_gdi.fontType = static_cast<uint16_t>(fontType);
    g_gdi.fontHeight = kFontHeightTbl[fontType];
    g_gdi.fontWidth = kFontWidthTbl[fontType];
  } else if (fontType >= 0x25 && fontType <= 0x28) {
    g_gdi.fontType = static_cast<uint16_t>(fontType);
  } else if (fontType >= 0x64 && fontType < 0xC8) {
    g_gdi.fontType = static_cast<uint16_t>(fontType);
  }
  return static_cast<uint32_t>(prev);
}

uint32_t SetFontStyle(SystemServiceArguments *args) {
  uint32_t style = args->r0;
  std::lock_guard lk(g_gdi_mtx);
  uint16_t prev = g_gdi.fontStyle;
  if (style == 0xFFu || style == 1u || style == 2u)
    return static_cast<uint32_t>(prev);
  if (style == 0x200u)
    style = 0x300u;
  if (style <= 0x800u)
    g_gdi.fontStyle = static_cast<uint16_t>(style);
  return static_cast<uint32_t>(prev);
}

uint32_t SetFont(SystemServiceArguments *args) {
  VirtPtr fVp = args->r0;
  if (!fVp)
    return 0;
  const auto *f = __GET(const GuestFontStruct *, fVp);
  if (!f)
    return 0;

  std::lock_guard lk(g_gdi_mtx);
  if (f->style != 0xFFu && f->style != 1u && f->style != 2u) {
    uint32_t s = (f->style == 0x200u) ? 0x300u : f->style;
    if (s <= 0x800u)
      g_gdi.fontStyle = static_cast<uint16_t>(s);
  }
  if (f->lang == 0 || (f->lang >= 0x800u && f->lang <= 0x805u))
    g_gdi.fontLang = f->lang ? f->lang : 0x800u;

  uint16_t ft = f->fontType;
  if (ft >= 0x25u && ft <= 0x28u) {
    uint16_t sub = static_cast<uint16_t>(ft - 0x25u);
    if (f->height == 8) {
      g_gdi.fontType = sub;
      g_gdi.fontHeight = 8;
      g_gdi.fontWidth = 8;
    } else if (f->height == 12) {
      g_gdi.fontType = static_cast<uint16_t>(4u + sub);
      g_gdi.fontHeight = 12;
      g_gdi.fontWidth = 12;
    } else if (f->height == 16) {
      g_gdi.fontType = static_cast<uint16_t>(8u + sub);
      g_gdi.fontHeight = 16;
      g_gdi.fontWidth = 16;
    } else if (f->height == 20) {
      g_gdi.fontType = static_cast<uint16_t>(12u + sub);
      g_gdi.fontHeight = 20;
      g_gdi.fontWidth = 20;
    } else {
      g_gdi.fontType = ft;
      if (f->height > 0)
        g_gdi.fontHeight = f->height;
      if (f->width > 0)
        g_gdi.fontWidth = f->width;
    }
    return fVp;
  }

  if (ft < 37) {
    g_gdi.fontType = ft;
    g_gdi.fontHeight = kFontHeightTbl[ft];
    g_gdi.fontWidth = kFontWidthTbl[ft];
  } else {
    g_gdi.fontType = ft;
    if (f->height > 0)
      g_gdi.fontHeight = f->height;
    if (f->width > 0)
      g_gdi.fontWidth = f->width;
  }
  g_gdi.fontCharSpace = f->charSpace;
  return 0;
}

uint32_t GetFont(SystemServiceArguments *args) {
  VirtPtr fVp = args->r0;
  if (!fVp)
    return 0;
  auto *f = __GET(GuestFontStruct *, fVp);
  if (!f)
    return 0;
  std::memset(f, 0, sizeof(GuestFontStruct));

  std::lock_guard lk(g_gdi_mtx);
  uint16_t ft = g_gdi.fontType;
  uint16_t h = g_gdi.fontHeight;
  uint16_t w = g_gdi.fontWidth;
  if (ft < 16) {
    f->fontType = kFontTypeAliasTbl[ft];
    f->height = h;
    f->width = w;
  } else {
    f->fontType = ft;
    f->height = h;
    f->width = w;
  }
  f->charSpace = g_gdi.fontCharSpace;
  f->style = g_gdi.fontStyle;
  f->lang = g_gdi.fontLang;
  return fVp;
}

uint32_t GetFontWidth(SystemServiceArguments *args) {
  uint16_t ch = static_cast<uint16_t>(args->r0);
  const auto *f =
      args->r1 ? __GET(const GuestFontStruct *, args->r1) : nullptr;
  uint16_t *outWidth = args->r2 ? __GET(uint16_t *, args->r2) : nullptr;

  std::lock_guard lk(g_gdi_mtx);
  uint32_t ft = f ? f->fontType : g_gdi.fontType;
  uint16_t h = 16, cw = 8;
  GetFontMetricsForType(ft, h, cw);
  if (f && f->height > 0)
    h = f->height;
  if (f && f->width > 0)
    cw = f->width;
  uint16_t w = static_cast<uint16_t>(GetCharWidthForFont(ch, ft, h, cw));
  if (outWidth)
    *outWidth = w;
  return static_cast<uint32_t>(w);
}

uint32_t GetStringLength(SystemServiceArguments *args) {
  const uint16_t *str = args->r0 ? __GET(const uint16_t *, args->r0) : nullptr;
  uint32_t fontType = args->r1;
  if (!str)
    return 0;
  std::lock_guard lk(g_gdi_mtx);
  uint16_t h = 16, cw = 8;
  GetFontMetricsForType(fontType, h, cw);
  uint32_t total = 0;
  while (*str) {
    total += static_cast<uint32_t>(GetCharWidthForFont(*str, fontType, h, cw));
    ++str;
  }
  return total & 0xFFFFu;
}

uint32_t GetStringLengthEx(SystemServiceArguments *args) {
  const uint16_t *str = args->r0 ? __GET(const uint16_t *, args->r0) : nullptr;
  const auto *f =
      args->r1 ? __GET(const GuestFontStruct *, args->r1) : nullptr;
  uint16_t *outWidth = args->r2 ? __GET(uint16_t *, args->r2) : nullptr;
  if (!str) {
    if (outWidth)
      *outWidth = 0;
    return 0;
  }
  std::lock_guard lk(g_gdi_mtx);
  uint32_t ft = f ? f->fontType : g_gdi.fontType;
  uint16_t h = 16, cw = 8;
  GetFontMetricsForType(ft, h, cw);
  if (f && f->height > 0)
    h = f->height;
  if (f && f->width > 0)
    cw = f->width;
  uint32_t total = 0;
  while (*str) {
    total += static_cast<uint32_t>(GetCharWidthForFont(*str, ft, h, cw));
    ++str;
  }
  uint16_t res = static_cast<uint16_t>(total);
  if (outWidth)
    *outWidth = res;
  return static_cast<uint32_t>(res);
}

uint32_t WriteChar(SystemServiceArguments *args) {
  int x = static_cast<int16_t>(args->r0);
  int y = static_cast<int16_t>(args->r1);
  uint16_t ch = static_cast<uint16_t>(args->r2);
  uint32_t mode = args->r3;
  std::lock_guard lk(g_gdi_mtx);
  int adv = 0;
  DrawCharInternal(GetActiveSurface(), x, y, ch, mode, adv);
  return static_cast<uint32_t>(static_cast<uint16_t>(x + adv));
}

uint32_t WriteString(SystemServiceArguments *args) {
  int x = static_cast<int16_t>(args->r0);
  int y = static_cast<int16_t>(args->r1);
  VirtPtr strVp = args->r2;
  uint32_t mode = args->r3;
  if (!strVp)
    return static_cast<uint32_t>(static_cast<uint16_t>(x));

  std::vector<uint16_t> text = ReadGuestText(strVp, mode);
  uint32_t drawMode = mode & 0xFFu;

  std::lock_guard lk(g_gdi_mtx);
  ActiveSurface surf = GetActiveSurface();
  for (uint16_t ch : text) {
    int adv = 0;
    DrawCharInternal(surf, x, y, ch, drawMode, adv);
    x += adv;
  }
  return static_cast<uint32_t>(static_cast<uint16_t>(x));
}

uint32_t WriteAlignString(SystemServiceArguments *args) {
  int x = static_cast<int16_t>(args->r0);
  int y = static_cast<int16_t>(args->r1);
  VirtPtr strVp = args->r2;
  int maxWidth = static_cast<int16_t>(args->r3);
  int align = static_cast<int32_t>(*__GET(uint32_t *, args->sp + 8));
  uint32_t mode = *__GET(uint32_t *, args->sp + 12);
  if (!strVp)
    return static_cast<uint32_t>(static_cast<uint16_t>(x));

  std::vector<uint16_t> text = ReadGuestText(strVp, mode);
  if (text.empty())
    return static_cast<uint32_t>(static_cast<uint16_t>(x));
  uint32_t drawMode = mode & 0xFFu;

  std::lock_guard lk(g_gdi_mtx);
  ActiveSurface surf = GetActiveSurface();
  uint16_t h = g_gdi.fontHeight ? g_gdi.fontHeight : 16;
  uint16_t cw = g_gdi.fontWidth ? g_gdi.fontWidth : 8;

  int totalW = 0;
  for (uint16_t ch : text)
    totalW += GetCharWidthForFont(ch, g_gdi.fontType, h, cw);

  bool truncated = false;
  if (maxWidth > 0 && totalW > maxWidth) {
    int ellipsisW = GetCharWidthForFont(0x2026u, g_gdi.fontType, h, cw);
    if (ellipsisW > maxWidth)
      return static_cast<uint32_t>(static_cast<uint16_t>(x));
    int acc = ellipsisW;
    size_t keep = 0;
    while (keep < text.size()) {
      int w = GetCharWidthForFont(text[keep], g_gdi.fontType, h, cw);
      if (acc + w > maxWidth)
        break;
      acc += w;
      ++keep;
    }
    text.resize(keep);
    text.push_back(0x2026u);
    totalW = acc;
    truncated = true;
  }

  // ROM 0x30032888: align=0 left, align=1 right (x - w), align=2 center (x - w/2)
  int drawX = x;
  if (align == 1)
    drawX = x - totalW;
  else if (align == 2)
    drawX = x - totalW / 2;

  (void)truncated;
  for (uint16_t ch : text) {
    int adv = 0;
    DrawCharInternal(surf, drawX, y, ch, drawMode, adv);
    drawX += adv;
  }
  return static_cast<uint32_t>(static_cast<uint16_t>(drawX));
}

uint32_t WriteStringInWindow(SystemServiceArguments *) {
  // Stub in PRIME_OS.ROM (0x3007AB0C): returns 0
  return 0;
}

uint32_t WriteStringInWindowEx(SystemServiceArguments *) {
  // Stub in PRIME_OS.ROM (0x3007AB14): returns 0
  return 0;
}

uint32_t Printf(SystemServiceArguments *args) {
  const char *fmt = args->r0 ? __GET(const char *, args->r0) : nullptr;
  if (!fmt)
    return 0;
  GuestVaList va;
  va.regs[0] = args->r1;
  va.regs[1] = args->r2;
  va.regs[2] = args->r3;
  va.regCount = 3;
  va.regBaseIndex = 1;
  va.sp = args->sp;
  std::string text = FormatGuestPrintf(fmt, va);

  std::lock_guard lk(g_gdi_mtx);
  ActiveSurface surf = GetActiveSurface();
  for (unsigned char ch : text)
    PrintfPutChar(surf, ch);
  return 0;
}

uint32_t PrintfXY(SystemServiceArguments *args) {
  int x = static_cast<int16_t>(args->r0);
  int y = static_cast<int16_t>(args->r1);
  const char *fmt = args->r2 ? __GET(const char *, args->r2) : nullptr;
  if (!fmt)
    return 0;
  GuestVaList va;
  va.regs[0] = args->r3;
  va.regCount = 1;
  va.regBaseIndex = 3;
  va.sp = args->sp;
  std::string text = FormatGuestPrintf(fmt, va);

  std::lock_guard lk(g_gdi_mtx);
  ActiveSurface surf = GetActiveSurface();
  g_gdi.printX = x;
  g_gdi.printY = y;
  for (unsigned char ch : text) {
    int adv = 0;
    DrawCharInternal(surf, g_gdi.printX, g_gdi.printY, ch, 0, adv);
    g_gdi.printX += adv;
  }
  return 0;
}
