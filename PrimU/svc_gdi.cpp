// svc_gdi.cpp — LCD / GDI 图形原语 HLE handler
// 基于 PRIME_OS.ROM (20250915) 帧缓冲与 DC 状态逆向规范实现
#include "svc_common.h"

#include "LCD.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>

namespace {

std::mutex g_gdi_mtx;

constexpr int LCD_W = 320;
constexpr int LCD_H = 240;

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
} g_gdi;

inline uint32_t *GetFb() {
  LCD *lcd = sLCDHandler->GetActiveLCD();
  if (!lcd)
    return nullptr;
  return reinterpret_cast<uint32_t *>(lcd->buffer);
}

inline void PutPixelClipped(uint32_t *fb, int x, int y, uint32_t color) {
  if (!fb)
    return;
  if (x < g_gdi.clipLeft || x > g_gdi.clipRight || y < g_gdi.clipTop ||
      y > g_gdi.clipBottom)
    return;
  if (x < 0 || x >= LCD_W || y < 0 || y >= LCD_H)
    return;
  fb[y * LCD_W + x] = 0xFF000000u | (color & 0x00FFFFFFu);
}

inline void PutPenDot(uint32_t *fb, int cx, int cy, uint32_t color) {
  int ps = g_gdi.penSize;
  if (ps <= 1) {
    PutPixelClipped(fb, cx, cy, color);
    return;
  }
  int halfBefore = (ps - 1) / 2;
  int halfAfter = ps / 2;
  for (int dy = -halfBefore; dy <= halfAfter; ++dy) {
    for (int dx = -halfBefore; dx <= halfAfter; ++dx) {
      PutPixelClipped(fb, cx + dx, cy + dy, color);
    }
  }
}

void DrawLineInternal(uint32_t *fb, int x0, int y0, int x1, int y1,
                      uint32_t color) {
  int dx = std::abs(x1 - x0);
  int sx = (x0 < x1) ? 1 : -1;
  int dy = -std::abs(y1 - y0);
  int sy = (y0 < y1) ? 1 : -1;
  int err = dx + dy;
  for (;;) {
    PutPenDot(fb, x0, y0, color);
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

void FillRectInternal(uint32_t *fb, int x0, int y0, int x1, int y1,
                      uint32_t color) {
  if (!fb)
    return;
  if (x0 > x1)
    std::swap(x0, x1);
  if (y0 > y1)
    std::swap(y0, y1);
  x0 = std::max<int>(x0, g_gdi.clipLeft);
  y0 = std::max<int>(y0, g_gdi.clipTop);
  x1 = std::min<int>(x1, g_gdi.clipRight);
  y1 = std::min<int>(y1, g_gdi.clipBottom);
  if (x0 > x1 || y0 > y1)
    return;

  uint32_t px = 0xFF000000u | (color & 0x00FFFFFFu);
  for (int y = y0; y <= y1; ++y) {
    uint32_t *row = fb + y * LCD_W;
    for (int x = x0; x <= x1; ++x)
      row[x] = px;
  }
}

void DrawHLineClipped(uint32_t *fb, int x0, int x1, int y, uint32_t color) {
  if (!fb || y < g_gdi.clipTop || y > g_gdi.clipBottom)
    return;
  if (x0 > x1)
    std::swap(x0, x1);
  x0 = std::max<int>(x0, g_gdi.clipLeft);
  x1 = std::min<int>(x1, g_gdi.clipRight);
  if (x0 > x1)
    return;
  uint32_t px = 0xFF000000u | (color & 0x00FFFFFFu);
  uint32_t *row = fb + y * LCD_W;
  for (int x = x0; x <= x1; ++x)
    row[x] = px;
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
  if (right >= LCD_W)
    right = LCD_W - 1;
  if (bottom >= LCD_H)
    bottom = LCD_H - 1;
  if (right < left || bottom < top)
    return 0;
  std::lock_guard lk(g_gdi_mtx);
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
  if (x < 0 || x >= LCD_W || y < 0 || y >= LCD_H)
    return 0;
  std::lock_guard lk(g_gdi_mtx);
  uint32_t *fb = GetFb();
  if (!fb)
    return 0;
  return fb[y * LCD_W + x] & 0x00FFFFFFu;
}

uint32_t SetPixel(SystemServiceArguments *args) {
  int x = static_cast<int16_t>(args->r0);
  int y = static_cast<int16_t>(args->r1);
  uint32_t color = args->r2;
  std::lock_guard lk(g_gdi_mtx);
  uint32_t *fb = GetFb();
  PutPixelClipped(fb, x, y, color);
  return 0xFF000000u | (color & 0x00FFFFFFu);
}

uint32_t DrawLine(SystemServiceArguments *args) {
  int x0 = static_cast<int16_t>(args->r0);
  int y0 = static_cast<int16_t>(args->r1);
  int x1 = static_cast<int16_t>(args->r2);
  int y1 = static_cast<int16_t>(args->r3);
  uint32_t color = *__GET(uint32_t *, args->sp + 8);
  std::lock_guard lk(g_gdi_mtx);
  DrawLineInternal(GetFb(), x0, y0, x1, y1, color);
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
  uint32_t *fb = GetFb();
  DrawLineInternal(fb, x0, y0, x1, y0, color);
  DrawLineInternal(fb, x1, y0, x1, y1, color);
  DrawLineInternal(fb, x1, y1, x0, y1, color);
  DrawLineInternal(fb, x0, y1, x0, y0, color);
  return 0;
}

uint32_t FillRect(SystemServiceArguments *args) {
  int x0 = static_cast<int16_t>(args->r0);
  int y0 = static_cast<int16_t>(args->r1);
  int x1 = static_cast<int16_t>(args->r2);
  int y1 = static_cast<int16_t>(args->r3);
  uint32_t color = *__GET(uint32_t *, args->sp + 8);
  std::lock_guard lk(g_gdi_mtx);
  FillRectInternal(GetFb(), x0, y0, x1, y1, color);
  return 0;
}

uint32_t __fillrect(SystemServiceArguments *args) {
  // r0 = LCD_MAGIC* (ignored when targeting active LCD), r1=x0, r2=y0, r3=x1,
  // [sp+8]=y1, [sp+12]=color
  int x0 = static_cast<int16_t>(args->r1);
  int y0 = static_cast<int16_t>(args->r2);
  int x1 = static_cast<int16_t>(args->r3);
  int y1 = static_cast<int16_t>(*__GET(uint32_t *, args->sp + 8));
  uint32_t color = *__GET(uint32_t *, args->sp + 12);
  std::lock_guard lk(g_gdi_mtx);
  FillRectInternal(GetFb(), x0, y0, x1, y1, color);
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
  uint32_t *fb = GetFb();
  DrawLineInternal(fb, x0 + rx, y0, x1 - rx, y0, color);
  DrawLineInternal(fb, x0 + rx, y1, x1 - rx, y1, color);
  DrawLineInternal(fb, x0, y0 + ry, x0, y1 - ry, color);
  DrawLineInternal(fb, x1, y0 + ry, x1, y1 - ry, color);
  if (rx > 0 && ry > 0) {
    int steps = std::max(rx, ry) * 2;
    for (int i = 0; i <= steps; ++i) {
      double theta = (3.14159265358979323846 * 0.5) * i / steps;
      int dx = static_cast<int>(std::lround(rx * std::cos(theta)));
      int dy = static_cast<int>(std::lround(ry * std::sin(theta)));
      PutPenDot(fb, x0 + rx - dx, y0 + ry - dy, color);
      PutPenDot(fb, x1 - rx + dx, y0 + ry - dy, color);
      PutPenDot(fb, x0 + rx - dx, y1 - ry + dy, color);
      PutPenDot(fb, x1 - rx + dx, y1 - ry + dy, color);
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
  uint32_t *fb = GetFb();
  int x = r, y = 0, err = 1 - r;
  while (x >= y) {
    PutPenDot(fb, cx + x, cy + y, color);
    PutPenDot(fb, cx + y, cy + x, color);
    PutPenDot(fb, cx - y, cy + x, color);
    PutPenDot(fb, cx - x, cy + y, color);
    PutPenDot(fb, cx - x, cy - y, color);
    PutPenDot(fb, cx - y, cy - x, color);
    PutPenDot(fb, cx + y, cy - x, color);
    PutPenDot(fb, cx + x, cy - y, color);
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
  uint32_t *fb = GetFb();
  int x = r, y = 0, err = 1 - r;
  while (x >= y) {
    DrawHLineClipped(fb, cx - x, cx + x, cy + y, color);
    DrawHLineClipped(fb, cx - x, cx + x, cy - y, color);
    DrawHLineClipped(fb, cx - y, cx + y, cy + x, color);
    DrawHLineClipped(fb, cx - y, cx + y, cy - x, color);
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
  uint32_t *fb = GetFb();
  double rx2 = static_cast<double>(rx) * rx;
  double ry2 = static_cast<double>(ry) * ry;
  int x = 0, y = ry;
  double dx = 0, dy = 2.0 * rx2 * y;
  double d1 = ry2 - rx2 * ry + 0.25 * rx2;
  while (dx < dy) {
    PutPenDot(fb, cx + x, cy + y, color);
    PutPenDot(fb, cx - x, cy + y, color);
    PutPenDot(fb, cx + x, cy - y, color);
    PutPenDot(fb, cx - x, cy - y, color);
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
    PutPenDot(fb, cx + x, cy + y, color);
    PutPenDot(fb, cx - x, cy + y, color);
    PutPenDot(fb, cx + x, cy - y, color);
    PutPenDot(fb, cx - x, cy - y, color);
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
  uint32_t *fb = GetFb();
  for (int dy = -ry; dy <= ry; ++dy) {
    double ratio = static_cast<double>(dy) / ry;
    int span = static_cast<int>(
        std::floor(rx * std::sqrt(std::max(0.0, 1.0 - ratio * ratio))));
    DrawHLineClipped(fb, cx - span, cx + span, cy + dy, color);
  }
  return 0;
}

// ================================================================
//  清屏 / 反色 / 滚动 / LCD 信息
// ================================================================

uint32_t ClearScreen(SystemServiceArguments *args) {
  int mode = static_cast<int32_t>(args->r0);
  std::lock_guard lk(g_gdi_mtx);
  uint32_t color = (mode == 0) ? g_gdi.bkColor : g_gdi.fgColor;
  FillRectInternal(GetFb(), g_gdi.clipLeft, g_gdi.clipTop, g_gdi.clipRight,
                   g_gdi.clipBottom, color);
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
  FillRectInternal(GetFb(), x0, y0, x1, y1, color);
  return 0;
}

uint32_t InverseSetArea(SystemServiceArguments *args) {
  int x0 = static_cast<int16_t>(args->r0);
  int y0 = static_cast<int16_t>(args->r1);
  int x1 = static_cast<int16_t>(args->r2);
  int y1 = static_cast<int16_t>(args->r3);
  if (x0 > x1)
    std::swap(x0, x1);
  if (y0 > y1)
    std::swap(y0, y1);

  std::lock_guard lk(g_gdi_mtx);
  uint32_t *fb = GetFb();
  if (!fb)
    return 0;
  x0 = std::max<int>(x0, g_gdi.clipLeft);
  y0 = std::max<int>(y0, g_gdi.clipTop);
  x1 = std::min<int>(x1, g_gdi.clipRight);
  y1 = std::min<int>(y1, g_gdi.clipBottom);
  for (int y = y0; y <= y1; ++y) {
    uint32_t *row = fb + y * LCD_W;
    for (int x = x0; x <= x1; ++x)
      row[x] = (row[x] ^ 0x00FFFFFFu) | 0xFF000000u;
  }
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
  uint32_t *fb = GetFb();
  if (!fb)
    return 0;
  x0 = std::max<int>(x0, g_gdi.clipLeft);
  y0 = std::max<int>(y0, g_gdi.clipTop);
  x1 = std::min<int>(x1, g_gdi.clipRight);
  y1 = std::min<int>(y1, g_gdi.clipBottom);
  if (x0 > x1 || y0 > y1)
    return 0;

  int h = y1 - y0 + 1;
  int w = x1 - x0 + 1;
  if (n >= h) {
    FillRectInternal(fb, x0, y0, x1, y1, g_gdi.bkColor);
    return 0;
  }
  for (int y = y0; y <= y1 - n; ++y)
    memcpy(fb + y * LCD_W + x0, fb + (y + n) * LCD_W + x0,
           w * sizeof(uint32_t));
  FillRectInternal(fb, x0, y1 - n + 1, x1, y1, g_gdi.bkColor);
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
  uint32_t *fb = GetFb();
  if (!fb)
    return 0;
  x0 = std::max<int>(x0, g_gdi.clipLeft);
  y0 = std::max<int>(y0, g_gdi.clipTop);
  x1 = std::min<int>(x1, g_gdi.clipRight);
  y1 = std::min<int>(y1, g_gdi.clipBottom);
  if (x0 > x1 || y0 > y1)
    return 0;

  int h = y1 - y0 + 1;
  int w = x1 - x0 + 1;
  if (n >= h) {
    FillRectInternal(fb, x0, y0, x1, y1, g_gdi.bkColor);
    return 0;
  }
  for (int y = y1; y >= y0 + n; --y)
    memcpy(fb + y * LCD_W + x0, fb + (y - n) * LCD_W + x0,
           w * sizeof(uint32_t));
  FillRectInternal(fb, x0, y0, x1, y0 + n - 1, g_gdi.bkColor);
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
  uint32_t *fb = GetFb();
  if (!fb)
    return 0;
  x0 = std::max<int>(x0, g_gdi.clipLeft);
  y0 = std::max<int>(y0, g_gdi.clipTop);
  x1 = std::min<int>(x1, g_gdi.clipRight);
  y1 = std::min<int>(y1, g_gdi.clipBottom);
  if (x0 > x1 || y0 > y1)
    return 0;

  int w = x1 - x0 + 1;
  if (n >= w) {
    FillRectInternal(fb, x0, y0, x1, y1, g_gdi.bkColor);
    return 0;
  }
  for (int y = y0; y <= y1; ++y)
    memmove(fb + y * LCD_W + x0, fb + y * LCD_W + x0 + n,
            (w - n) * sizeof(uint32_t));
  FillRectInternal(fb, x1 - n + 1, y0, x1, y1, g_gdi.bkColor);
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
  uint32_t *fb = GetFb();
  if (!fb)
    return 0;
  x0 = std::max<int>(x0, g_gdi.clipLeft);
  y0 = std::max<int>(y0, g_gdi.clipTop);
  x1 = std::min<int>(x1, g_gdi.clipRight);
  y1 = std::min<int>(y1, g_gdi.clipBottom);
  if (x0 > x1 || y0 > y1)
    return 0;

  int w = x1 - x0 + 1;
  if (n >= w) {
    FillRectInternal(fb, x0, y0, x1, y1, g_gdi.bkColor);
    return 0;
  }
  for (int y = y0; y <= y1; ++y)
    memmove(fb + y * LCD_W + x0 + n, fb + y * LCD_W + x0,
            (w - n) * sizeof(uint32_t));
  FillRectInternal(fb, x0, y0, x0 + n - 1, y1, g_gdi.bkColor);
  return 0;
}

uint32_t GetRealLCD(SystemServiceArguments *) {
  return sLCDHandler->GetActiveLCDPtr();
}

uint32_t SetRealLCD(SystemServiceArguments *) {
  return sLCDHandler->GetActiveLCDPtr();
}

uint32_t SetActiveLCD(SystemServiceArguments *) {
  return sLCDHandler->GetActiveLCDPtr();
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
//  图像缓冲操作 (ImageData / GetImage / PutImage)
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
  uint32_t *fb = GetFb();
  if (!fb)
    return 0;
  uint32_t *dstPx = reinterpret_cast<uint32_t *>(hdr + 1);
  for (int row = 0; row < h; ++row) {
    int sy = y0 + row;
    for (int col = 0; col < w; ++col) {
      int sx = x0 + col;
      if (sx >= 0 && sx < LCD_W && sy >= 0 && sy < LCD_H)
        dstPx[row * w + col] = fb[sy * LCD_W + sx];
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
  auto *hdr = __GET(LCD_MAGIC *, srcVp);
  if (!hdr || hdr->x_res == 0 || hdr->y_res == 0)
    return 0;

  uint32_t *srcPx = hdr->window1_bufferstart
                        ? __GET(uint32_t *, hdr->window1_bufferstart)
                        : reinterpret_cast<uint32_t *>(hdr + 1);
  if (!srcPx)
    return 0;

  std::lock_guard lk(g_gdi_mtx);
  uint32_t *fb = GetFb();
  if (!fb)
    return 0;
  int w = hdr->x_res;
  int h = hdr->y_res;
  for (int row = 0; row < h; ++row) {
    int ty = dy + row;
    if (ty < g_gdi.clipTop || ty > g_gdi.clipBottom || ty < 0 || ty >= LCD_H)
      continue;
    for (int col = 0; col < w; ++col) {
      int tx = dx + col;
      if (tx < g_gdi.clipLeft || tx > g_gdi.clipRight || tx < 0 || tx >= LCD_W)
        continue;
      uint32_t px = srcPx[row * w + col];
      if (rop == 1 && (px & 0x00FFFFFFu) == (g_gdi.transparentColor & 0x00FFFFFFu))
        continue;
      fb[ty * LCD_W + tx] = 0xFF000000u | (px & 0x00FFFFFFu);
    }
  }
  return 0;
}
