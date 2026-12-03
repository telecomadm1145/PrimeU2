// Services.cpp — 服务注册表
// 所有 handler 实现已迁移到 svc_filesystem.cpp、svc_thread.cpp、svc_system.cpp
// 共用基础设施在 svc_common.h / svc_common.cpp（VFileSystem / VMPath）

#include "Services.h"
#include "handlers.h"
#include "stdafx.h"

#define REGISTER_HANDLER(id, s, n, h)                                          \
  service_table.at(id - SDKLIB_FirstService) = h
#define REGISTER_KRNL(id, s, n, h)                                             \
  krnl_service_table.at((id) - KRNLLIB_FirstService) = (h)

namespace {
struct Reg {
public:
  Reg() {
    // ── 线程 / 同步 ──
    // Thread
    REGISTER_HANDLER(SDKLIB_OSCreateThread, HANDLE_IMPLEMENTED,
                     "OSCreateThread", OSCreateThread);
    REGISTER_HANDLER(SDKLIB_OSTerminateThread, HANDLE_IMPLEMENTED,
                     "OSTerminateThread", OSTerminateThread);
    REGISTER_HANDLER(SDKLIB_OSSetThreadPriority, HANDLE_IMPLEMENTED,
                     "OSSetThreadPriority", OSSetThreadPriority);
    REGISTER_HANDLER(SDKLIB_OSGetThreadPriority, HANDLE_IMPLEMENTED,
                     "OSGetThreadPriority", OSGetThreadPriority);
    REGISTER_HANDLER(SDKLIB_OSSuspendThread, HANDLE_IMPLEMENTED,
                     "OSSuspendThread", OSSuspendThread);
    REGISTER_HANDLER(SDKLIB_OSResumeThread, HANDLE_IMPLEMENTED,
                     "OSResumeThread", OSResumeThread);
    REGISTER_HANDLER(SDKLIB_OSWakeUpThread, HANDLE_IMPLEMENTED,
                     "OSWakeUpThread", OSWakeUpThread);
    REGISTER_HANDLER(SDKLIB_OSExitThread, HANDLE_IMPLEMENTED, "OSExitThread",
                     OSExitThread);
    REGISTER_HANDLER(SDKLIB_OSSleep, HANDLE_IMPLEMENTED, "OSSleep", OSSleep);

    // Semaphore
    REGISTER_HANDLER(SDKLIB_OSCreateSemaphore, HANDLE_IMPLEMENTED,
                     "OSCreateSemaphore", OSCreateSemaphore);
    REGISTER_HANDLER(SDKLIB_OSWaitForSemaphore, HANDLE_IMPLEMENTED,
                     "OSWaitForSemaphore", OSWaitForSemaphore);
    REGISTER_HANDLER(SDKLIB_OSReleaseSemaphore, HANDLE_IMPLEMENTED,
                     "OSReleaseSemaphore", OSReleaseSemaphore);
    REGISTER_HANDLER(SDKLIB_OSCloseSemaphore, HANDLE_IMPLEMENTED,
                     "OSCloseSemaphore", OSCloseSemaphore);

    // Event
    REGISTER_HANDLER(SDKLIB_OSCreateEvent, HANDLE_IMPLEMENTED, "OSCreateEvent",
                     OSCreateEvent);
    REGISTER_HANDLER(SDKLIB_OSWaitForEvent, HANDLE_IMPLEMENTED,
                     "OSWaitForEvent", OSWaitForEvent);
    REGISTER_HANDLER(SDKLIB_OSSetEvent, HANDLE_IMPLEMENTED, "OSSetEvent",
                     OSSetEvent);
    REGISTER_HANDLER(SDKLIB_OSResetEvent, HANDLE_IMPLEMENTED, "OSResetEvent",
                     OSResetEvent);
    REGISTER_HANDLER(SDKLIB_OSCloseEvent, HANDLE_IMPLEMENTED, "OSCloseEvent",
                     OSCloseEvent);

    // Critical Section
    REGISTER_HANDLER(SDKLIB_OSInitCriticalSection, HANDLE_IMPLEMENTED,
                     "OSInitCriticalSection", OSInitCriticalSection);
    REGISTER_HANDLER(SDKLIB_OSEnterCriticalSection, HANDLE_IMPLEMENTED,
                     "OSEnterCriticalSection", OSEnterCriticalSection);
    REGISTER_HANDLER(SDKLIB_OSLeaveCriticalSection, HANDLE_IMPLEMENTED,
                     "OSLeaveCriticalSection", OSLeaveCriticalSection);
    REGISTER_HANDLER(SDKLIB_OSDeleteCriticalSection, HANDLE_IMPLEMENTED,
                     "OSDeleteCriticalSection", OSDeleteCriticalSection);

    // Message Queue
    REGISTER_HANDLER(SDKLIB_OSCreateMsgQue, HANDLE_IMPLEMENTED,
                     "OSCreateMsgQue", OSCreateMsgQue);
    REGISTER_HANDLER(SDKLIB_OSPostMsgQue, HANDLE_IMPLEMENTED, "OSPostMsgQue",
                     OSPostMsgQue);
    REGISTER_HANDLER(SDKLIB_OSSendMsgQue, HANDLE_IMPLEMENTED, "OSSendMsgQue",
                     OSSendMsgQue);
    REGISTER_HANDLER(SDKLIB_OSPeekMsgQue, HANDLE_IMPLEMENTED, "OSPeekMsgQue",
                     OSPeekMsgQue);
    REGISTER_HANDLER(SDKLIB_OSGetMsgQue, HANDLE_IMPLEMENTED, "OSGetMsgQue",
                     OSGetMsgQue);
    REGISTER_HANDLER(SDKLIB_OSCloseMsgQue, HANDLE_IMPLEMENTED, "OSCloseMsgQue",
                     OSCloseMsgQue);
    REGISTER_HANDLER(SDKLIB_OSSetLastError, HANDLE_IMPLEMENTED,
                     "OSSetLastError", OSSetLastError);
    REGISTER_HANDLER(SDKLIB_OSGetLastError, HANDLE_IMPLEMENTED,
                     "OSGetLastError", OSGetLastError);

    // ── 中断 / 电源 / 电池 ──
    REGISTER_HANDLER(SDKLIB_InterruptInitialize, HANDLE_IMPLEMENTED,
                     "InterruptInitialize", InterruptInitialize);
    REGISTER_HANDLER(SDKLIB_InterruptMask, HANDLE_IMPLEMENTED, "InterruptMask",
                     InterruptMask);
    REGISTER_HANDLER(SDKLIB_InterruptDisable, HANDLE_IMPLEMENTED,
                     "InterruptDisable", InterruptDisable);
    REGISTER_HANDLER(SDKLIB_InterruptDone, HANDLE_IMPLEMENTED, "InterruptDone",
                     InterruptDone);
    REGISTER_HANDLER(SDKLIB_InterruptSetMode, HANDLE_IMPLEMENTED,
                     "InterruptSetMode", InterruptSetMode);
    REGISTER_HANDLER(SDKLIB_SysPowerOff, HANDLE_IMPLEMENTED, "SysPowerOff",
                     SysPowerOff);
    REGISTER_HANDLER(SDKLIB_SetAutoPowerOff, HANDLE_IMPLEMENTED,
                     "SetAutoPowerOff", SetAutoPowerOff);
    REGISTER_HANDLER(SDKLIB_SetSysKeyState, HANDLE_IMPLEMENTED,
                     "SetSysKeyState", SetSysKeyState);
    REGISTER_HANDLER(SDKLIB_GetSysKeyState, HANDLE_IMPLEMENTED,
                     "GetSysKeyState", GetSysKeyState);
    REGISTER_HANDLER(SDKLIB_GetBatteryType, HANDLE_IMPLEMENTED,
                     "GetBatteryType", GetBatteryType);
    REGISTER_HANDLER(SDKLIB_BatteryLowCheck, HANDLE_IMPLEMENTED,
                     "BatteryLowCheck", BatteryLowCheck);

    // ── LCD / 显示 / GDI ──
    REGISTER_HANDLER(SDKLIB_GetLCDContrast, HANDLE_IMPLEMENTED,
                     "GetLCDContrast", GetLCDContrast);
    REGISTER_HANDLER(SDKLIB_SetLCDContrast, HANDLE_IMPLEMENTED,
                     "SetLCDContrast", SetLCDContrast);
    REGISTER_HANDLER(SDKLIB_LCDOff, HANDLE_IMPLEMENTED, "LCDOff", LCDOff);
    REGISTER_HANDLER(SDKLIB_CheckLCDOn, HANDLE_IMPLEMENTED, "CheckLCDOn",
                     CheckLCDOn);
    REGISTER_HANDLER(SDKLIB_LCDOn, HANDLE_IMPLEMENTED, "LCDOn", LCDOn);
    REGISTER_HANDLER(SDKLIB_GetActiveLCD, HANDLE_IMPLEMENTED, "GetActiveLCD",
                     GetActiveLCD);
    REGISTER_HANDLER(SDKLIB_GetRealLCD, HANDLE_IMPLEMENTED, "GetRealLCD",
                     GetRealLCD);
    REGISTER_HANDLER(SDKLIB_SetRealLCD, HANDLE_IMPLEMENTED, "SetRealLCD",
                     SetRealLCD);
    REGISTER_HANDLER(SDKLIB_SetActiveLCD, HANDLE_IMPLEMENTED, "SetActiveLCD",
                     SetActiveLCD);
    REGISTER_HANDLER(SDKLIB_GetWindowSize, HANDLE_IMPLEMENTED, "GetWindowSize",
                     GetWindowSize);
    REGISTER_HANDLER(SDKLIB_GetMaxScrX, HANDLE_IMPLEMENTED, "GetMaxScrX",
                     GetMaxScrX);
    REGISTER_HANDLER(SDKLIB_GetMaxScrY, HANDLE_IMPLEMENTED, "GetMaxScrY",
                     GetMaxScrY);
    REGISTER_HANDLER(SDKLIB_SetTransparentColor, HANDLE_IMPLEMENTED,
                     "SetTransparentColor", SetTransparentColor);
    REGISTER_HANDLER(SDKLIB_GetTransparentColor, HANDLE_IMPLEMENTED,
                     "GetTransparentColor", GetTransparentColor);
    REGISTER_HANDLER(SDKLIB_rgbSetBkColor, HANDLE_IMPLEMENTED, "rgbSetBkColor",
                     rgbSetBkColor);
    REGISTER_HANDLER(SDKLIB_rgbSetColor, HANDLE_IMPLEMENTED, "rgbSetColor",
                     rgbSetColor);
    REGISTER_HANDLER(SDKLIB_rgbGetBkColor, HANDLE_IMPLEMENTED, "rgbGetBkColor",
                     rgbGetBkColor);
    REGISTER_HANDLER(SDKLIB_rgbGetColor, HANDLE_IMPLEMENTED, "rgbGetColor",
                     rgbGetColor);
    REGISTER_HANDLER(SDKLIB_SetPenStyle, HANDLE_IMPLEMENTED, "SetPenStyle",
                     SetPenStyle);
    REGISTER_HANDLER(SDKLIB_GetPenStyle, HANDLE_IMPLEMENTED, "GetPenStyle",
                     GetPenStyle);
    REGISTER_HANDLER(SDKLIB_GetPenSize, HANDLE_IMPLEMENTED, "GetPenSize",
                     GetPenSize);
    REGISTER_HANDLER(SDKLIB_SetPenSize, HANDLE_IMPLEMENTED, "SetPenSize",
                     SetPenSize);
    REGISTER_HANDLER(SDKLIB_SetDrawArea, HANDLE_IMPLEMENTED, "SetDrawArea",
                     SetDrawArea);
    REGISTER_HANDLER(SDKLIB_GetDrawArea, HANDLE_IMPLEMENTED, "GetDrawArea",
                     GetDrawArea);
    REGISTER_HANDLER(SDKLIB_GetPixel, HANDLE_IMPLEMENTED, "GetPixel", GetPixel);
    REGISTER_HANDLER(SDKLIB_SetPixel, HANDLE_IMPLEMENTED, "SetPixel", SetPixel);
    REGISTER_HANDLER(SDKLIB_GetImage, HANDLE_IMPLEMENTED, "GetImage", GetImage);
    REGISTER_HANDLER(SDKLIB_PutImage, HANDLE_IMPLEMENTED, "PutImage", PutImage);
    REGISTER_HANDLER(SDKLIB_DrawLine, HANDLE_IMPLEMENTED, "DrawLine", DrawLine);
    REGISTER_HANDLER(SDKLIB_DrawRect, HANDLE_IMPLEMENTED, "DrawRect", DrawRect);
    REGISTER_HANDLER(SDKLIB_FillRect, HANDLE_IMPLEMENTED, "FillRect", FillRect);
    REGISTER_HANDLER(SDKLIB___fillrect, HANDLE_IMPLEMENTED, "__fillrect",
                     __fillrect);
    REGISTER_HANDLER(SDKLIB_DrawRoundRect, HANDLE_IMPLEMENTED, "DrawRoundRect",
                     DrawRoundRect);
    REGISTER_HANDLER(SDKLIB_DrawCircle, HANDLE_IMPLEMENTED, "DrawCircle",
                     DrawCircle);
    REGISTER_HANDLER(SDKLIB_FillCircle, HANDLE_IMPLEMENTED, "FillCircle",
                     FillCircle);
    REGISTER_HANDLER(SDKLIB_DrawEllipse, HANDLE_IMPLEMENTED, "DrawEllipse",
                     DrawEllipse);
    REGISTER_HANDLER(SDKLIB_FillEllipse, HANDLE_IMPLEMENTED, "FillEllipse",
                     FillEllipse);
    REGISTER_HANDLER(SDKLIB_InverseSetArea, HANDLE_IMPLEMENTED,
                     "InverseSetArea", InverseSetArea);
    REGISTER_HANDLER(SDKLIB_ClearScreen, HANDLE_IMPLEMENTED, "ClearScreen",
                     ClearScreen);
    REGISTER_HANDLER(SDKLIB_ClearSetArea, HANDLE_IMPLEMENTED, "ClearSetArea",
                     ClearSetArea);
    REGISTER_HANDLER(SDKLIB_ScrollDown, HANDLE_IMPLEMENTED, "ScrollDown",
                     ScrollDown);
    REGISTER_HANDLER(SDKLIB_ScrollLeft, HANDLE_IMPLEMENTED, "ScrollLeft",
                     ScrollLeft);
    REGISTER_HANDLER(SDKLIB_ScrollRight, HANDLE_IMPLEMENTED, "ScrollRight",
                     ScrollRight);
    REGISTER_HANDLER(SDKLIB_ScrollUp, HANDLE_IMPLEMENTED, "ScrollUp", ScrollUp);
    REGISTER_HANDLER(SDKLIB_CreateCompatibleImage, HANDLE_IMPLEMENTED,
                     "CreateCompatibleImage", CreateCompatibleImage);
    REGISTER_HANDLER(SDKLIB_GetImageSize, HANDLE_IMPLEMENTED, "GetImageSize",
                     GetImageSize);
    REGISTER_HANDLER(SDKLIB_ImageData, HANDLE_IMPLEMENTED, "ImageData",
                     ImageData);
    REGISTER_HANDLER(SDKLIB_SizeofImage, HANDLE_IMPLEMENTED, "SizeofImage",
                     SizeofImage);
    REGISTER_HANDLER(SDKLIB_FreeImage, HANDLE_IMPLEMENTED, "FreeImage",
                     FreeImage);
    REGISTER_HANDLER(SDKLIB_CreateVirtualLCD, HANDLE_IMPLEMENTED,
                     "CreateVirtualLCD", CreateVirtualLCD);
    REGISTER_HANDLER(SDKLIB_DeleteVirtualLCD, HANDLE_IMPLEMENTED,
                     "DeleteVirtualLCD", DeleteVirtualLCD);
    REGISTER_HANDLER(SDKLIB_SetToRealLCD, HANDLE_IMPLEMENTED, "SetToRealLCD",
                     SetToRealLCD);
    REGISTER_HANDLER(SDKLIB_SetToVirtualLCD, HANDLE_IMPLEMENTED,
                     "SetToVirtualLCD", SetToVirtualLCD);
    REGISTER_HANDLER(SDKLIB_CreateCompatibleLCD, HANDLE_IMPLEMENTED,
                     "CreateCompatibleLCD", CreateCompatibleLCD);
    REGISTER_HANDLER(SDKLIB_DeleteLCD, HANDLE_IMPLEMENTED, "DeleteLCD",
                     DeleteLCD);
    REGISTER_HANDLER(SDKLIB_SelectLCDObject, HANDLE_IMPLEMENTED,
                     "SelectLCDObject", SelectLCDObject);
    REGISTER_HANDLER(SDKLIB_DeleteLCDObject, HANDLE_IMPLEMENTED,
                     "DeleteLCDObject", DeleteLCDObject);
    REGISTER_HANDLER(SDKLIB_SetDCObject, HANDLE_IMPLEMENTED, "SetDCObject",
                     SetDCObject);
    REGISTER_HANDLER(SDKLIB_SetCurrentVideoDevice, HANDLE_IMPLEMENTED,
                     "SetCurrentVideoDevice", SetCurrentVideoDevice);
    REGISTER_HANDLER(SDKLIB_SetSupportDoubleLCD, HANDLE_IMPLEMENTED,
                     "SetSupportDoubleLCD", SetSupportDoubleLCD);
    REGISTER_HANDLER(SDKLIB__BitBlt, HANDLE_IMPLEMENTED, "_BitBlt", _BitBlt);
    REGISTER_HANDLER(SDKLIB_GetImageSizeExt, HANDLE_IMPLEMENTED,
                     "GetImageSizeExt", GetImageSizeExt);
    REGISTER_HANDLER(SDKLIB_InverseSetAreaArc, HANDLE_IMPLEMENTED,
                     "InverseSetAreaArc", InverseSetAreaArc);
    REGISTER_HANDLER(SDKLIB_InverseSetAreaColor, HANDLE_IMPLEMENTED,
                     "InverseSetAreaColor", InverseSetAreaColor);
    REGISTER_HANDLER(SDKLIB_InverseSetAreaArcColor, HANDLE_IMPLEMENTED,
                     "InverseSetAreaArcColor", InverseSetAreaArcColor);
    REGISTER_HANDLER(SDKLIB_GetCharWidth, HANDLE_IMPLEMENTED, "GetCharWidth",
                     GetCharWidth);
    REGISTER_HANDLER(SDKLIB_GetFontHeight, HANDLE_IMPLEMENTED, "GetFontHeight",
                     GetFontHeight);
    REGISTER_HANDLER(SDKLIB_GetFontType, HANDLE_IMPLEMENTED, "GetFontType",
                     GetFontType);
    REGISTER_HANDLER(SDKLIB_SetFontType, HANDLE_IMPLEMENTED, "SetFontType",
                     SetFontType);
    REGISTER_HANDLER(SDKLIB_SetFont, HANDLE_IMPLEMENTED, "SetFont", SetFont);
    REGISTER_HANDLER(SDKLIB_GetFont, HANDLE_IMPLEMENTED, "GetFont", GetFont);
    REGISTER_HANDLER(SDKLIB_GetFontWidth, HANDLE_IMPLEMENTED, "GetFontWidth",
                     GetFontWidth);
    REGISTER_HANDLER(SDKLIB_SetFontStyle, HANDLE_IMPLEMENTED, "SetFontStyle",
                     SetFontStyle);
    REGISTER_HANDLER(SDKLIB_GetStringLength, HANDLE_IMPLEMENTED,
                     "GetStringLength", GetStringLength);
    REGISTER_HANDLER(SDKLIB_GetStringLengthEx, HANDLE_IMPLEMENTED,
                     "GetStringLengthEx", GetStringLengthEx);
    REGISTER_HANDLER(SDKLIB_WriteChar, HANDLE_IMPLEMENTED, "WriteChar",
                     WriteChar);
    REGISTER_HANDLER(SDKLIB_WriteString, HANDLE_IMPLEMENTED, "WriteString",
                     WriteString);
    REGISTER_HANDLER(SDKLIB_WriteAlignString, HANDLE_IMPLEMENTED,
                     "WriteAlignString", WriteAlignString);
    REGISTER_HANDLER(SDKLIB_WriteStringInWindow, HANDLE_IMPLEMENTED,
                     "WriteStringInWindow", WriteStringInWindow);
    REGISTER_HANDLER(SDKLIB_WriteStringInWindowEx, HANDLE_IMPLEMENTED,
                     "WriteStringInWindowEx", WriteStringInWindowEx);
    REGISTER_HANDLER(SDKLIB_Printf, HANDLE_IMPLEMENTED, "Printf", Printf);
    REGISTER_HANDLER(SDKLIB_PrintfXY, HANDLE_IMPLEMENTED, "PrintfXY", PrintfXY);
    REGISTER_HANDLER(SDKLIB_SetCursorSize, HANDLE_IMPLEMENTED, "SetCursorSize",
                     SetCursorSize);
    REGISTER_HANDLER(SDKLIB_GetCursorSize, HANDLE_IMPLEMENTED, "GetCursorSize",
                     GetCursorSize);
    REGISTER_HANDLER(SDKLIB_SetCursorPosition, HANDLE_IMPLEMENTED,
                     "SetCursorPosition", SetCursorPosition);
    REGISTER_HANDLER(SDKLIB_GetCursorPosition, HANDLE_IMPLEMENTED,
                     "GetCursorPosition", GetCursorPosition);
    REGISTER_HANDLER(SDKLIB_SetCursorType, HANDLE_IMPLEMENTED, "SetCursorType",
                     SetCursorType);
    REGISTER_HANDLER(SDKLIB_GetCursorType, HANDLE_IMPLEMENTED, "GetCursorType",
                     GetCursorType);
    REGISTER_HANDLER(SDKLIB_CursorLock, HANDLE_IMPLEMENTED, "CursorLock",
                     CursorLock);
    REGISTER_HANDLER(SDKLIB_CursorUnlock, HANDLE_IMPLEMENTED, "CursorUnlock",
                     CursorUnlock);
    REGISTER_HANDLER(SDKLIB_ShowGraphic, HANDLE_IMPLEMENTED, "ShowGraphic",
                     ShowGraphic);
    REGISTER_HANDLER(SDKLIB_SizeofGraphic, HANDLE_IMPLEMENTED, "SizeofGraphic",
                     SizeofGraphic);
    REGISTER_HANDLER(SDKLIB_InitGraphic, HANDLE_IMPLEMENTED, "InitGraphic",
                     InitGraphic);
    REGISTER_HANDLER(SDKLIB_CreateIcon, HANDLE_IMPLEMENTED, "CreateIcon",
                     CreateIcon);
    REGISTER_HANDLER(SDKLIB_GetIndexIconOffset, HANDLE_IMPLEMENTED,
                     "GetIndexIconOffset", GetIndexIconOffset);

    // ── 内存分配 ──
    REGISTER_HANDLER(SDKLIB_lmalloc, HANDLE_IMPLEMENTED, "lmalloc", lmalloc);
    REGISTER_HANDLER(SDKLIB_lcalloc, HANDLE_IMPLEMENTED, "lcalloc", lcalloc);
    REGISTER_HANDLER(SDKLIB_lrealloc, HANDLE_IMPLEMENTED, "lrealloc", lrealloc);
    REGISTER_HANDLER(SDKLIB__lfree, HANDLE_IMPLEMENTED, "_lfree", _lfree);

    // ── 事件输入 ──
    REGISTER_HANDLER(SDKLIB_GetEvent, HANDLE_IMPLEMENTED, "GetEvent", GetEvent);
    REGISTER_HANDLER(SDKLIB_GetPenEvent, HANDLE_IMPLEMENTED, "GetPenEvent",
                     GetPenEvent);
    REGISTER_HANDLER(SDKLIB_CheckPenEvent, HANDLE_IMPLEMENTED, "CheckPenEvent",
                     CheckPenEvent);
    REGISTER_HANDLER(SDKLIB_ClearPenEvent, HANDLE_IMPLEMENTED, "ClearPenEvent",
                     ClearPenEvent);
    REGISTER_HANDLER(SDKLIB_PutSystemEvent, HANDLE_IMPLEMENTED,
                     "PutSystemEvent", PutSystemEvent);
    REGISTER_HANDLER(SDKLIB_GetPendEvent, HANDLE_IMPLEMENTED, "GetPendEvent",
                     GetPendEvent);
    REGISTER_HANDLER(SDKLIB_SetEventType, HANDLE_IMPLEMENTED, "SetEventType",
                     SetEventType);
    REGISTER_HANDLER(SDKLIB_GetEventType, HANDLE_IMPLEMENTED, "GetEventType",
                     GetEventType);
    REGISTER_HANDLER(SDKLIB_PutEvent, HANDLE_IMPLEMENTED, "PutEvent", PutEvent);
    REGISTER_HANDLER(SDKLIB_PutEventExt, HANDLE_IMPLEMENTED, "PutEventExt",
                     PutEventExt);
    REGISTER_HANDLER(SDKLIB_TestPendEvent, HANDLE_IMPLEMENTED, "TestPendEvent",
                     TestPendEvent);
    REGISTER_HANDLER(SDKLIB_ClearPendEvent, HANDLE_IMPLEMENTED,
                     "ClearPendEvent", ClearPendEvent);
    REGISTER_HANDLER(SDKLIB_ClearPenState, HANDLE_IMPLEMENTED, "ClearPenState",
                     ClearPenState);
    REGISTER_HANDLER(SDKLIB_ClearEvent, HANDLE_IMPLEMENTED, "ClearEvent",
                     ClearEvent);
    REGISTER_HANDLER(SDKLIB_ClearAllEvents, HANDLE_IMPLEMENTED,
                     "ClearAllEvents", ClearAllEvents);
    REGISTER_HANDLER(SDKLIB_TestKeyEvent, HANDLE_IMPLEMENTED, "TestKeyEvent",
                     TestKeyEvent);
    REGISTER_HANDLER(SDKLIB_CompSecretkey, HANDLE_IMPLEMENTED, "CompSecretkey",
                     CompSecretkey);
    REGISTER_HANDLER(SDKLIB_ClearSecretkey, HANDLE_IMPLEMENTED,
                     "ClearSecretkey", ClearSecretkey);
    REGISTER_HANDLER(SDKLIB_PenDelay, HANDLE_IMPLEMENTED, "PenDelay", PenDelay);
    REGISTER_HANDLER(SDKLIB_SetSystemVariable, HANDLE_IMPLEMENTED,
                     "SetSystemVariable", SetSystemVariable);

    // ── 系统 / 时间 / ID / 字体 / 语言 / 剪贴板 / 编码 ──
    REGISTER_HANDLER(SDKLIB_Delay, HANDLE_IMPLEMENTED, "Delay", Delay);
    REGISTER_HANDLER(SDKLIB_LockSystem, HANDLE_IMPLEMENTED, "LockSystem",
                     LockSystem);
    REGISTER_HANDLER(SDKLIB_UnlockSystem, HANDLE_IMPLEMENTED, "UnlockSystem",
                     UnlockSystem);
    REGISTER_HANDLER(SDKLIB_SetShiftState, HANDLE_IMPLEMENTED, "SetShiftState",
                     SetShiftState);
    REGISTER_HANDLER(SDKLIB_SetCapsState, HANDLE_IMPLEMENTED, "SetCapsState",
                     SetCapsState);
    REGISTER_HANDLER(SDKLIB_GetShiftState, HANDLE_IMPLEMENTED, "GetShiftState",
                     GetShiftState);
    REGISTER_HANDLER(SDKLIB_GetCapsState, HANDLE_IMPLEMENTED, "GetCapsState",
                     GetCapsState);
    REGISTER_HANDLER(SDKLIB_GetSysTime, HANDLE_IMPLEMENTED, "GetSysTime",
                     GetSysTime);
    REGISTER_HANDLER(SDKLIB_SetSysTime, HANDLE_IMPLEMENTED, "SetSysTime",
                     SetSysTime);
    REGISTER_HANDLER(SDKLIB_GetMasterIDInfo, HANDLE_IMPLEMENTED,
                     "GetMasterIDInfo", GetMasterIDInfo);
    REGISTER_HANDLER(SDKLIB_GetMasterSerialNumber, HANDLE_IMPLEMENTED,
                     "GetMasterSerialNumber", GetMasterSerialNumber);
    REGISTER_HANDLER(SDKLIB_GetMasterVendorInfo, HANDLE_IMPLEMENTED,
                     "GetMasterVendorInfo", GetMasterVendorInfo);
    REGISTER_HANDLER(SDKLIB_GetLanguageType, HANDLE_IMPLEMENTED,
                     "GetLanguageType", GetLanguageType);
    REGISTER_HANDLER(SDKLIB_SetLanguageType, HANDLE_IMPLEMENTED,
                     "SetLanguageType", SetLanguageType);
    REGISTER_HANDLER(SDKLIB_GetChineseFont, HANDLE_IMPLEMENTED,
                     "GetChineseFont", GetChineseFont);
    REGISTER_HANDLER(SDKLIB_SetChineseFont, HANDLE_IMPLEMENTED,
                     "SetChineseFont", SetChineseFont);
    REGISTER_HANDLER(SDKLIB_GetSystemDefaultLangID, HANDLE_IMPLEMENTED,
                     "GetSystemDefaultLangID", GetSystemDefaultLangID);
    REGISTER_HANDLER(SDKLIB_SetSystemDefaultLangID, HANDLE_IMPLEMENTED,
                     "SetSystemDefaultLangID", SetSystemDefaultLangID);
    REGISTER_HANDLER(SDKLIB_RegisterUserFont, HANDLE_IMPLEMENTED,
                     "RegisterUserFont", RegisterUserFont);
    REGISTER_HANDLER(SDKLIB_UnRegisterUserFont, HANDLE_IMPLEMENTED,
                     "UnRegisterUserFont", UnRegisterUserFont);
    REGISTER_HANDLER(SDKLIB_CopyToClipBoard, HANDLE_IMPLEMENTED,
                     "CopyToClipBoard", CopyToClipBoard);
    REGISTER_HANDLER(SDKLIB_CopyFromClipBoard, HANDLE_IMPLEMENTED,
                     "CopyFromClipBoard", CopyFromClipBoard);
    REGISTER_HANDLER(SDKLIB_ClearClipBoard, HANDLE_IMPLEMENTED,
                     "ClearClipBoard", ClearClipBoard);
    REGISTER_HANDLER(SDKLIB_GetClipBoardTextLength, HANDLE_IMPLEMENTED,
                     "GetClipBoardTextLength", GetClipBoardTextLength);
    REGISTER_HANDLER(SDKLIB_Tradional2Simple, HANDLE_IMPLEMENTED,
                     "Tradional2Simple", Tradional2Simple);
    REGISTER_HANDLER(SDKLIB_Simple2Tradional, HANDLE_IMPLEMENTED,
                     "Simple2Tradional", Simple2Tradional);
    REGISTER_HANDLER(SDKLIB_FormatMessage, HANDLE_IMPLEMENTED, "FormatMessage",
                     FormatMessage);
    REGISTER_HANDLER(SDKLIB_StrToNumeric, HANDLE_IMPLEMENTED, "StrToNumeric",
                     StrToNumeric);
    REGISTER_HANDLER(SDKLIB__GetDriverType, HANDLE_IMPLEMENTED,
                     "_GetDriverType", _GetDriverType);
    REGISTER_HANDLER(SDKLIB_ConvCharToUnicode, HANDLE_IMPLEMENTED,
                     "ConvCharToUnicode", ConvCharToUnicode);
    REGISTER_HANDLER(SDKLIB_ConvStrToUnicode, HANDLE_IMPLEMENTED,
                     "ConvStrToUnicode", ConvStrToUnicode);
    REGISTER_HANDLER(SDKLIB__MultiByteToWideChar, HANDLE_IMPLEMENTED,
                     "_MultiByteToWideChar", _MultiByteToWideChar);
    REGISTER_HANDLER(SDKLIB__WideCharToMultiByte, HANDLE_IMPLEMENTED,
                     "_WideCharToMultiByte", _WideCharToMultiByte);

    // ── 标准文件 I/O ──
    REGISTER_HANDLER(SDKLIB__afopen, HANDLE_IMPLEMENTED, "_afopen", __afopen);
    REGISTER_HANDLER(SDKLIB__fclose, HANDLE_IMPLEMENTED, "_fclose", _fclose);
    REGISTER_HANDLER(SDKLIB__filesize, HANDLE_IMPLEMENTED, "_filesize",
                     _filesize);
    REGISTER_HANDLER(SDKLIB___fflush, HANDLE_IMPLEMENTED, "__fflush", __fflush);
    REGISTER_HANDLER(SDKLIB__fflushall, HANDLE_IMPLEMENTED, "_fflushall",
                     _fflushall);
    REGISTER_HANDLER(SDKLIB__rewind, HANDLE_IMPLEMENTED, "_rewind", _rewind);
    REGISTER_HANDLER(SDKLIB___fseek, HANDLE_IMPLEMENTED, "__fseek", __fseek);
    REGISTER_HANDLER(SDKLIB__ftell, HANDLE_IMPLEMENTED, "_ftell", __ftell);
    REGISTER_HANDLER(SDKLIB__feof, HANDLE_IMPLEMENTED, "_feof", _feof);
    REGISTER_HANDLER(SDKLIB__fgetc, HANDLE_IMPLEMENTED, "_fgetc", _fgetc);
    REGISTER_HANDLER(SDKLIB__fgets, HANDLE_IMPLEMENTED, "_fgets", _fgets);
    REGISTER_HANDLER(SDKLIB__fread, HANDLE_IMPLEMENTED, "_fread", _fread);
    REGISTER_HANDLER(SDKLIB__fputc, HANDLE_IMPLEMENTED, "_fputc", _fputc);
    REGISTER_HANDLER(SDKLIB__fputs, HANDLE_IMPLEMENTED, "_fputs", _fputs);
    REGISTER_HANDLER(SDKLIB__fwrite, HANDLE_IMPLEMENTED, "_fwrite", _fwrite);

    // ── 文件查找 ──
    REGISTER_HANDLER(SDKLIB__afindfirst, HANDLE_IMPLEMENTED, "_afindfirst",
                     _afindfirst);
    REGISTER_HANDLER(SDKLIB__afindnext, HANDLE_IMPLEMENTED, "_afindnext",
                     _afindnext);
    REGISTER_HANDLER(SDKLIB__findclose, HANDLE_IMPLEMENTED, "_findclose",
                     _findclose);

    // ── 文件删除 / 重命名 / 属性 / 目录 ──
    REGISTER_HANDLER(SDKLIB__afgetattr, HANDLE_IMPLEMENTED, "_afgetattr",
                     _afgetattr);
    REGISTER_HANDLER(SDKLIB__afsetattr, HANDLE_IMPLEMENTED, "_afsetattr",
                     _afsetattr);
    REGISTER_HANDLER(SDKLIB__aremove, HANDLE_IMPLEMENTED, "_aremove", _aremove);
    REGISTER_HANDLER(SDKLIB__arename, HANDLE_IMPLEMENTED, "_arename", _arename);
    REGISTER_HANDLER(SDKLIB__amkdir, HANDLE_IMPLEMENTED, "_amkdir", _amkdir);
    REGISTER_HANDLER(SDKLIB__armdir, HANDLE_IMPLEMENTED, "_armdir", _armdir);
    REGISTER_HANDLER(SDKLIB__achdir, HANDLE_IMPLEMENTED, "_achdir", _achdir);
    REGISTER_HANDLER(SDKLIB__agetcurdir, HANDLE_IMPLEMENTED, "_agetcurdir",
                     _agetcurdir);

    // ── 磁盘管理 ──
    REGISTER_HANDLER(SDKLIB__isformateddisk, HANDLE_IMPLEMENTED,
                     "_isformateddisk", _isformateddisk);
    REGISTER_HANDLER(SDKLIB__getfattype, HANDLE_IMPLEMENTED, "_getfattype",
                     _getfattype);
    REGISTER_HANDLER(SDKLIB__setdisk, HANDLE_IMPLEMENTED, "_setdisk", _setdisk);
    REGISTER_HANDLER(SDKLIB__getdisk, HANDLE_IMPLEMENTED, "_getdisk", _getdisk);
    REGISTER_HANDLER(SDKLIB__getdiskchar, HANDLE_IMPLEMENTED, "_getdiskchar",
                     _getdiskchar);
    REGISTER_HANDLER(SDKLIB__setdiskchar, HANDLE_IMPLEMENTED, "_setdiskchar",
                     _setdiskchar);
    REGISTER_HANDLER(SDKLIB__getdisknum, HANDLE_IMPLEMENTED, "_getdisknum",
                     _getdisknum);
    REGISTER_HANDLER(SDKLIB_mount_file_disk, HANDLE_IMPLEMENTED,
                     "mount_file_disk", mount_file_disk);
    REGISTER_HANDLER(SDKLIB_umount_file_disk, HANDLE_IMPLEMENTED,
                     "umount_file_disk", umount_file_disk);

    // ── POSIX 低级文件 I/O ──
    REGISTER_HANDLER(SDKLIB___close, HANDLE_IMPLEMENTED, "__close", __close);
    REGISTER_HANDLER(SDKLIB___commit, HANDLE_IMPLEMENTED, "__commit", __commit);
    REGISTER_HANDLER(SDKLIB___wcreat, HANDLE_IMPLEMENTED, "__wcreat", __wcreat);
    REGISTER_HANDLER(SDKLIB___creat, HANDLE_IMPLEMENTED, "__creat", __creat);
    REGISTER_HANDLER(SDKLIB___dup, HANDLE_IMPLEMENTED, "__dup", __dup);
    REGISTER_HANDLER(SDKLIB___eof, HANDLE_IMPLEMENTED, "__eof", __eof);
    REGISTER_HANDLER(SDKLIB___get_errno, HANDLE_IMPLEMENTED, "__get_errno",
                     __get_errno);
    REGISTER_HANDLER(SDKLIB___lseek, HANDLE_IMPLEMENTED, "__lseek", __lseek);
    REGISTER_HANDLER(SDKLIB___lseeki64, HANDLE_IMPLEMENTED, "__lseeki64",
                     __lseeki64);
    REGISTER_HANDLER(SDKLIB___open, HANDLE_IMPLEMENTED, "__open", __open);
    REGISTER_HANDLER(SDKLIB___wopen, HANDLE_IMPLEMENTED, "__wopen", __wopen);
    REGISTER_HANDLER(SDKLIB___read, HANDLE_IMPLEMENTED, "__read", __read);
    REGISTER_HANDLER(SDKLIB___set_errno, HANDLE_IMPLEMENTED, "__set_errno",
                     __set_errno);
    REGISTER_HANDLER(SDKLIB___tell, HANDLE_IMPLEMENTED, "__tell", __tell);
    REGISTER_HANDLER(SDKLIB___telli64, HANDLE_IMPLEMENTED, "__telli64",
                     __telli64);
    REGISTER_HANDLER(SDKLIB___truncate, HANDLE_IMPLEMENTED, "__truncate",
                     __truncate);
    REGISTER_HANDLER(SDKLIB___write, HANDLE_IMPLEMENTED, "__write", __write);

    // ── INI 与系统目录 ──
    REGISTER_HANDLER(SDKLIB__GetSystemDirectory, HANDLE_IMPLEMENTED,
                     "_GetSystemDirectory", _GetSystemDirectory);
    REGISTER_HANDLER(SDKLIB__GetTempPath, HANDLE_IMPLEMENTED, "_GetTempPath",
                     _GetTempPath);
    REGISTER_HANDLER(SDKLIB__GetPrivateProfileInt, HANDLE_IMPLEMENTED,
                     "_GetPrivateProfileInt", _GetPrivateProfileInt);
    REGISTER_HANDLER(SDKLIB__GetPrivateProfileString, HANDLE_IMPLEMENTED,
                     "_GetPrivateProfileString", _GetPrivateProfileString);
    REGISTER_HANDLER(SDKLIB__WritePrivateProfileString, HANDLE_IMPLEMENTED,
                     "_WritePrivateProfileString", _WritePrivateProfileString);

    // ── 路径操作 ──
    REGISTER_HANDLER(SDKLIB__afnsplit, HANDLE_IMPLEMENTED, "_afnsplit",
                     _afnsplit);
    REGISTER_HANDLER(SDKLIB__afnmerge, HANDLE_IMPLEMENTED, "_afnmerge",
                     _afnmerge);
    REGISTER_HANDLER(SDKLIB__wfnsplit, HANDLE_IMPLEMENTED, "_wfnsplit",
                     _wfnsplit);
    REGISTER_HANDLER(SDKLIB__wfnmerge, HANDLE_IMPLEMENTED, "_wfnmerge",
                     _wfnmerge);

    // ── 加载器文件 API ──
    REGISTER_HANDLER(SDKLIB_FSGetDiskRoomState, HANDLE_IMPLEMENTED,
                     "FSGetDiskRoomState", FSGetDiskRoomState);
    REGISTER_HANDLER(SDKLIB__OpenFile, HANDLE_IMPLEMENTED, "_OpenFile",
                     _OpenFile);
    REGISTER_HANDLER(SDKLIB__OpenFileEx, HANDLE_IMPLEMENTED, "_OpenFileEx",
                     _OpenFileEx);
    REGISTER_HANDLER(SDKLIB__OpenFileW, HANDLE_IMPLEMENTED, "_OpenFileW",
                     _OpenFileW);
    REGISTER_HANDLER(SDKLIB__CloseFile, HANDLE_IMPLEMENTED, "_CloseFile",
                     _CloseFile);
    REGISTER_HANDLER(SDKLIB__ReadFile, HANDLE_IMPLEMENTED, "_ReadFile",
                     _ReadFile);
    REGISTER_HANDLER(SDKLIB__FseekFile, HANDLE_IMPLEMENTED, "_FseekFile",
                     _FseekFile);
    REGISTER_HANDLER(SDKLIB__FileSize, HANDLE_IMPLEMENTED, "_FileSize",
                     _FileSize);
    REGISTER_HANDLER(SDKLIB__OpenSubFile, HANDLE_IMPLEMENTED, "_OpenSubFile",
                     _OpenSubFile);
    REGISTER_HANDLER(SDKLIB__TellFile, HANDLE_IMPLEMENTED, "_TellFile",
                     _TellFile);

    // ── 程序管理 ──
    REGISTER_HANDLER(SDKLIB_RunApplicationA, HANDLE_IMPLEMENTED,
                     "RunApplicationA", RunApplicationA);
    REGISTER_HANDLER(SDKLIB_GetApplicationNameA, HANDLE_IMPLEMENTED,
                     "GetApplicationNameA", GetApplicationNameA);
    REGISTER_HANDLER(SDKLIB_LoadProgramA, HANDLE_IMPLEMENTED, "LoadProgramA",
                     LoadProgramA);
    REGISTER_HANDLER(SDKLIB_FreeProgram, HANDLE_IMPLEMENTED, "FreeProgram",
                     FreeProgram);
    REGISTER_HANDLER(SDKLIB_ExecuteProgram, HANDLE_IMPLEMENTED,
                     "ExecuteProgram", ExecuteProgram);
    REGISTER_HANDLER(SDKLIB_GetCurrentPathA, HANDLE_IMPLEMENTED,
                     "GetCurrentPathA", GetCurrentExecutable);
    REGISTER_HANDLER(SDKLIB_RunApplicationW, HANDLE_IMPLEMENTED,
                     "RunApplicationW", RunApplicationW);
    REGISTER_HANDLER(SDKLIB_GetApplicationNameW, HANDLE_IMPLEMENTED,
                     "GetApplicationNameW", GetApplicationNameW);
    REGISTER_HANDLER(SDKLIB_LoadProgramW, HANDLE_IMPLEMENTED, "LoadProgramW",
                     LoadProgramW);
    REGISTER_HANDLER(SDKLIB_GetCurrentPathW, HANDLE_IMPLEMENTED,
                     "GetCurrentPathW", GetCurrentPathW);
    REGISTER_HANDLER(SDKLIB_ProgramIsRunningA, HANDLE_IMPLEMENTED,
                     "ProgramIsRunningA", prgrmIsRunning);
    REGISTER_HANDLER(SDKLIB_ProgramIsRunningW, HANDLE_IMPLEMENTED,
                     "ProgramIsRunningW", ProgramIsRunningW);
    REGISTER_HANDLER(SDKLIB_FindApplications, HANDLE_IMPLEMENTED,
                     "FindApplications", FindApplications);
    REGISTER_HANDLER(SDKLIB_FreeFindApplications, HANDLE_IMPLEMENTED,
                     "FreeFindApplications", FreeFindApplications);
    REGISTER_HANDLER(SDKLIB_GetApplicationInfo, HANDLE_IMPLEMENTED,
                     "GetApplicationInfo", GetApplicationInfo);
    REGISTER_HANDLER(SDKLIB_CheckProgramIsStayResident, HANDLE_IMPLEMENTED,
                     "CheckProgramIsStayResident", CheckProgramIsStayResident);
    REGISTER_HANDLER(SDKLIB_GetApplicationHeadInfoA, HANDLE_IMPLEMENTED,
                     "GetApplicationHeadInfoA", GetApplicationHeadInfoA);
    REGISTER_HANDLER(SDKLIB_GetApplicationHeadInfoW, HANDLE_IMPLEMENTED,
                     "GetApplicationHeadInfoW", GetApplicationHeadInfoW);

    // ── 动态链接与资源 ──
    REGISTER_HANDLER(SDKLIB__LoadLibraryA, HANDLE_IMPLEMENTED, "_LoadLibraryA",
                     _LoadLibraryA);
    REGISTER_HANDLER(SDKLIB__LoadLibraryW, HANDLE_IMPLEMENTED, "_LoadLibraryW",
                     _LoadLibraryW);
    REGISTER_HANDLER(SDKLIB__GetModuleFileNameA, HANDLE_IMPLEMENTED,
                     "_GetModuleFileNameA", _GetModuleFileNameA);
    REGISTER_HANDLER(SDKLIB__GetModuleFileNameW, HANDLE_IMPLEMENTED,
                     "_GetModuleFileNameW", _GetModuleFileNameW);
    REGISTER_HANDLER(SDKLIB__GetModuleHandleA, HANDLE_IMPLEMENTED,
                     "_GetModuleHandleA", _GetModuleHandleA);
    REGISTER_HANDLER(SDKLIB__GetModuleHandleW, HANDLE_IMPLEMENTED,
                     "_GetModuleHandleW", _GetModuleHandleW);
    REGISTER_HANDLER(SDKLIB__GetProcAddress, HANDLE_IMPLEMENTED,
                     "_GetProcAddress", _GetProcAddress);
    REGISTER_HANDLER(SDKLIB__FindResourceW, HANDLE_IMPLEMENTED,
                     "_FindResourceW", _FindResourceW);
    REGISTER_HANDLER(SDKLIB__SizeofResource, HANDLE_IMPLEMENTED,
                     "_SizeofResource", _SizeofResource);
    REGISTER_HANDLER(SDKLIB__OpenResourceItemFile, HANDLE_IMPLEMENTED,
                     "_OpenResourceItemFile", _OpenResourceItemFile);
    REGISTER_HANDLER(SDKLIB__CloseResourceItemFile, HANDLE_IMPLEMENTED,
                     "_CloseResourceItemFile", _CloseResourceItemFile);
    REGISTER_HANDLER(SDKLIB__FreeFindResInfo, HANDLE_IMPLEMENTED,
                     "_FreeFindResInfo", _FreeFindResInfo);
    REGISTER_HANDLER(SDKLIB__FreeLibrary, HANDLE_IMPLEMENTED, "_FreeLibrary",
                     _FreeLibrary);

    // ── 设备 I/O ──
    REGISTER_HANDLER(SDKLIB_CreateFile, HANDLE_IMPLEMENTED, "CreateFile",
                     CreateFile);
    REGISTER_HANDLER(SDKLIB_DeleteFile, HANDLE_IMPLEMENTED, "DeleteFile",
                     DeleteFile);
    REGISTER_HANDLER(SDKLIB_ReadFile, HANDLE_IMPLEMENTED, "ReadFile", ReadFile);
    REGISTER_HANDLER(SDKLIB_WriteFile, HANDLE_IMPLEMENTED, "WriteFile",
                     WriteFile);
    REGISTER_HANDLER(SDKLIB_SetFilePointer, HANDLE_IMPLEMENTED,
                     "SetFilePointer", SetFilePointer);
    REGISTER_HANDLER(SDKLIB_DeviceIoControl, HANDLE_IMPLEMENTED,
                     "DeviceIoControl", DeviceIoControl);
    REGISTER_HANDLER(SDKLIB_CloseHandle, HANDLE_IMPLEMENTED, "CloseHandle",
                     CloseHandle);

    // ── Wide 文件系统 ──
    REGISTER_HANDLER(SDKLIB___wfopen, HANDLE_IMPLEMENTED, "__wfopen", __wfopen);
    REGISTER_HANDLER(SDKLIB__wfindfirst, HANDLE_IMPLEMENTED, "_wfindfirst",
                     _wfindfirst);
    REGISTER_HANDLER(SDKLIB__wfindnext, HANDLE_IMPLEMENTED, "_wfindnext",
                     _wfindnext);
    REGISTER_HANDLER(SDKLIB__wfgetattr, HANDLE_IMPLEMENTED, "_wfgetattr",
                     _wfgetattr);
    REGISTER_HANDLER(SDKLIB__wfsetattr, HANDLE_IMPLEMENTED, "_wfsetattr",
                     _wfsetattr);
    REGISTER_HANDLER(SDKLIB___wremove, HANDLE_IMPLEMENTED, "__wremove", _wremove);
    REGISTER_HANDLER(SDKLIB__wrename, HANDLE_IMPLEMENTED, "_wrename", _wrename);
    REGISTER_HANDLER(SDKLIB__wmkdir, HANDLE_IMPLEMENTED, "_wmkdir", _wmkdir);
    REGISTER_HANDLER(SDKLIB__wrmdir, HANDLE_IMPLEMENTED, "_wrmdir", _wrmdir);
    REGISTER_HANDLER(SDKLIB__wchdir, HANDLE_IMPLEMENTED, "_wchdir", _wchdir);

    // ── 调试 ──
    REGISTER_HANDLER(SDKLIB_WriteComDebugMsg, HANDLE_IMPLEMENTED,
                     "WriteComDebugMsg", dbgMsg);

    // ── KRNLLIB (0x20000..0x20067) ──
    REGISTER_KRNL(KRNLLIB_ReadTADInfo, HANDLE_IMPLEMENTED, "ReadTADInfo",
                  KRNL_ReadTADInfo);
    REGISTER_KRNL(KRNLLIB_WriteTADInfo, HANDLE_IMPLEMENTED, "WriteTADInfo",
                  KRNL_WriteTADInfo);
    REGISTER_KRNL(KRNLLIB_GetTADCityDefault, HANDLE_IMPLEMENTED,
                  "GetTADCityDefault", KRNL_GetTADCityDefault);
    REGISTER_KRNL(KRNLLIB__GetLastError, HANDLE_IMPLEMENTED, "_GetLastError",
                  KRNL__GetLastError);
    REGISTER_KRNL(KRNLLIB__SetLastError, HANDLE_IMPLEMENTED, "_SetLastError",
                  KRNL__SetLastError);
    REGISTER_KRNL(KRNLLIB_FTL_CheckBadBlock, HANDLE_IMPLEMENTED,
                  "FTL_CheckBadBlock", KRNL_FTL_CheckBadBlock);
    REGISTER_KRNL(KRNLLIB_FTL_GetCurDiskSize, HANDLE_IMPLEMENTED,
                  "FTL_GetCurDiskSize", KRNL_FTL_GetCurDiskSize);
    REGISTER_KRNL(KRNLLIB_FTL_WriteSector, HANDLE_IMPLEMENTED,
                  "FTL_WriteSector", KRNL_FTL_WriteSector);
    REGISTER_KRNL(KRNLLIB_FTL_SetDeviceExistHandle, HANDLE_IMPLEMENTED,
                  "FTL_SetDeviceExistHandle", KRNL_FTL_SetDeviceExistHandle);
    REGISTER_KRNL(KRNLLIB_FTL_CheckParameter, HANDLE_IMPLEMENTED,
                  "FTL_CheckParameter", KRNL_FTL_CheckParameter);
    REGISTER_KRNL(KRNLLIB_FTL_GetCurrentDevice, HANDLE_IMPLEMENTED,
                  "FTL_GetCurrentDevice", KRNL_FTL_GetCurrentDevice);
    REGISTER_KRNL(KRNLLIB_FTL_ChangeDriver, HANDLE_IMPLEMENTED,
                  "FTL_ChangeDriver", KRNL_FTL_ChangeDriver);
    REGISTER_KRNL(KRNLLIB_FTL_Remove, HANDLE_IMPLEMENTED, "FTL_Remove",
                  KRNL_FTL_Remove);
    REGISTER_KRNL(KRNLLIB_FTL_ReadSector, HANDLE_IMPLEMENTED, "FTL_ReadSector",
                  KRNL_FTL_ReadSector);
    REGISTER_KRNL(KRNLLIB_FTL_CreateRamDisk, HANDLE_IMPLEMENTED,
                  "FTL_CreateRamDisk", KRNL_FTL_CreateRamDisk);
    REGISTER_KRNL(KRNLLIB_FTL_DestroyRamDisk, HANDLE_IMPLEMENTED,
                  "FTL_DestroyRamDisk", KRNL_FTL_DestroyRamDisk);
    REGISTER_KRNL(KRNLLIB_FTL_CheckWP, HANDLE_IMPLEMENTED, "FTL_CheckWP",
                  KRNL_FTL_CheckWP);
    REGISTER_KRNL(KRNLLIB_FTL_CheckExist, HANDLE_IMPLEMENTED, "FTL_CheckExist",
                  KRNL_FTL_CheckExist);
    REGISTER_KRNL(KRNLLIB_InitSmartMediaInfo, HANDLE_IMPLEMENTED,
                  "InitSmartMediaInfo", KRNL_InitSmartMediaInfo);
    REGISTER_KRNL(KRNLLIB_FormatSmartMedia, HANDLE_IMPLEMENTED,
                  "FormatSmartMedia", KRNL_FormatSmartMedia);
    REGISTER_KRNL(KRNLLIB_UpdateDiskState, HANDLE_IMPLEMENTED,
                  "UpdateDiskState", KRNL_UpdateDiskState);
    REGISTER_KRNL(KRNLLIB_CheckCRC, HANDLE_IMPLEMENTED, "CheckCRC",
                  KRNL_CheckCRC);
    REGISTER_KRNL(KRNLLIB_SetAlarmTime, HANDLE_IMPLEMENTED, "SetAlarmTime",
                  KRNL_SetAlarmTime);
    REGISTER_KRNL(KRNLLIB_ScanPenPosition, HANDLE_IMPLEMENTED,
                  "ScanPenPosition", KRNL_ScanPenPosition);
    REGISTER_KRNL(KRNLLIB_GetMROMSetVer, HANDLE_IMPLEMENTED, "GetMROMSetVer",
                  KRNL_GetMROMSetVer);
    REGISTER_KRNL(KRNLLIB_DataRomCheckSum, HANDLE_IMPLEMENTED,
                  "DataRomCheckSum", KRNL_DataRomCheckSum);
    REGISTER_KRNL(KRNLLIB_GetBatteryValue, HANDLE_IMPLEMENTED,
                  "GetBatteryValue", KRNL_GetBatteryValue);
    REGISTER_KRNL(KRNLLIB_InitLCDFreq, HANDLE_IMPLEMENTED, "InitLCDFreq",
                  KRNL_InitLCDFreq);
    REGISTER_KRNL(KRNLLIB_InitLCDContrast, HANDLE_IMPLEMENTED,
                  "InitLCDContrast", KRNL_InitLCDContrast);
    REGISTER_KRNL(KRNLLIB_GetLCDContrastRange, HANDLE_IMPLEMENTED,
                  "GetLCDContrastRange", KRNL_GetLCDContrastRange);
    REGISTER_KRNL(KRNLLIB_TouchPad, HANDLE_IMPLEMENTED, "TouchPad",
                  KRNL_StubVoid);
    REGISTER_KRNL(KRNLLIB_DB_Open, HANDLE_IMPLEMENTED, "DB_Open",
                  KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_SaveCustomDrawing, HANDLE_IMPLEMENTED,
                  "SaveCustomDrawing", KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_FSOptimizeFCopy, HANDLE_IMPLEMENTED,
                  "FSOptimizeFCopy", KRNL_StubVoid);
    REGISTER_KRNL(KRNLLIB_GetActiveVRamAddress, HANDLE_IMPLEMENTED,
                  "GetActiveVRamAddress", KRNL_GetActiveVRamAddress);
    REGISTER_KRNL(KRNLLIB_Number45Rule, HANDLE_IMPLEMENTED, "Number45Rule",
                  KRNL_Number45Rule);
    REGISTER_KRNL(KRNLLIB_RectifyNumericText, HANDLE_IMPLEMENTED,
                  "RectifyNumericText", KRNL_StubVoid);
    REGISTER_KRNL(KRNLLIB_Format, HANDLE_IMPLEMENTED, "Format", KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_GetInputYear, HANDLE_IMPLEMENTED, "GetInputYear",
                  KRNL_GetInputYear);
    REGISTER_KRNL(KRNLLIB_SetInputYear, HANDLE_IMPLEMENTED, "SetInputYear",
                  KRNL_SetInputYear);
    REGISTER_KRNL(KRNLLIB_CreateDTVDesk, HANDLE_IMPLEMENTED, "CreateDTVDesk",
                  KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_CreateBasicDTVDesk, HANDLE_IMPLEMENTED,
                  "CreateBasicDTVDesk", KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_PDETAILVIEW_handleEvent, HANDLE_IMPLEMENTED,
                  "PDETAILVIEW_handleEvent", KRNL_StubVoid);
    REGISTER_KRNL(KRNLLIB_DV_DSK_handleEvent, HANDLE_IMPLEMENTED,
                  "DV_DSK_handleEvent", KRNL_StubVoid);
    REGISTER_KRNL(KRNLLIB_DV_FixCommand, HANDLE_IMPLEMENTED, "DV_FixCommand",
                  KRNL_StubVoid);
    REGISTER_KRNL(KRNLLIB_DV_DSK_drawTitle, HANDLE_IMPLEMENTED,
                  "DV_DSK_drawTitle", KRNL_StubVoid);
    REGISTER_KRNL(KRNLLIB_PDVRefresh, HANDLE_IMPLEMENTED, "PDVRefresh",
                  KRNL_StubVoid);
    REGISTER_KRNL(KRNLLIB_CreateFieldGroup, HANDLE_IMPLEMENTED,
                  "CreateFieldGroup", KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_PFIELDGROUP_SetCurrentItem, HANDLE_IMPLEMENTED,
                  "PFIELDGROUP_SetCurrentItem", KRNL_StubVoid);
    REGISTER_KRNL(KRNLLIB_PFIELDGROUP_SetStartPos, HANDLE_IMPLEMENTED,
                  "PFIELDGROUP_SetStartPos", KRNL_StubVoid);
    REGISTER_KRNL(KRNLLIB_ConstructRecEdit, HANDLE_IMPLEMENTED,
                  "ConstructRecEdit", KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_ConstructRecEditFace, HANDLE_IMPLEMENTED,
                  "ConstructRecEditFace", KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_CreateRecordBuf, HANDLE_IMPLEMENTED,
                  "CreateRecordBuf", KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_GetRecordEditBufVal, HANDLE_IMPLEMENTED,
                  "GetRecordEditBufVal", KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_SetRecordEditBufVal, HANDLE_IMPLEMENTED,
                  "SetRecordEditBufVal", KRNL_StubVoid);
    REGISTER_KRNL(KRNLLIB_Edit_PDESKBOX_handleEvent, HANDLE_IMPLEMENTED,
                  "Edit_PDESKBOX_handleEvent", KRNL_StubVoid);
    REGISTER_KRNL(KRNLLIB_GetSaveRecordID, HANDLE_IMPLEMENTED,
                  "GetSaveRecordID", KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_SetSaveRecordID, HANDLE_IMPLEMENTED,
                  "SetSaveRecordID", KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_DataSize, HANDLE_IMPLEMENTED, "DataSize",
                  KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_LoadFlashToBuf, HANDLE_IMPLEMENTED, "LoadFlashToBuf",
                  KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_SetFieldLockFlag, HANDLE_IMPLEMENTED,
                  "SetFieldLockFlag", KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_GetFieldLockFlag, HANDLE_IMPLEMENTED,
                  "GetFieldLockFlag", KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_SetRealFieldBuf, HANDLE_IMPLEMENTED,
                  "SetRealFieldBuf", KRNL_StubVoid);
    REGISTER_KRNL(KRNLLIB_GetRealFieldType, HANDLE_IMPLEMENTED,
                  "GetRealFieldType", KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_GetCateFieldMenuItem, HANDLE_IMPLEMENTED,
                  "GetCateFieldMenuItem", KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_CreateTextField, HANDLE_IMPLEMENTED,
                  "CreateTextField", KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_SetRepeatDate, HANDLE_IMPLEMENTED, "SetRepeatDate",
                  KRNL_StubVoid);
    REGISTER_KRNL(KRNLLIB_RepeatAtThisDate, HANDLE_IMPLEMENTED,
                  "RepeatAtThisDate", KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_GetFirstRepeatDueDate, HANDLE_IMPLEMENTED,
                  "GetFirstRepeatDueDate", KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_SetEditMode, HANDLE_IMPLEMENTED, "SetEditMode",
                  KRNL_StubVoid);
    REGISTER_KRNL(KRNLLIB_SetEditAttr, HANDLE_IMPLEMENTED, "SetEditAttr",
                  KRNL_StubVoid);
    REGISTER_KRNL(KRNLLIB_SetDeskEditMode, HANDLE_IMPLEMENTED,
                  "SetDeskEditMode", KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_GetDeskEditMode, HANDLE_IMPLEMENTED,
                  "GetDeskEditMode", KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_SchAlarmProc, HANDLE_IMPLEMENTED, "SchAlarmProc",
                  KRNL_StubVoid);
    REGISTER_KRNL(KRNLLIB_GetDateChangedFlag, HANDLE_IMPLEMENTED,
                  "GetDateChangedFlag", KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_SetDateChangedFlag, HANDLE_IMPLEMENTED,
                  "SetDateChangedFlag", KRNL_StubVoid);
    REGISTER_KRNL(KRNLLIB_SetAlarm, HANDLE_IMPLEMENTED, "SetAlarm",
                  KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_AlarmMessage, HANDLE_IMPLEMENTED, "AlarmMessage",
                  KRNL_StubVoid);
    REGISTER_KRNL(KRNLLIB_RescanAlarm, HANDLE_IMPLEMENTED, "RescanAlarm",
                  KRNL_StubVoid);
    REGISTER_KRNL(KRNLLIB_SetAlarmGlobalVar, HANDLE_IMPLEMENTED,
                  "SetAlarmGlobalVar", KRNL_StubVoid);
    REGISTER_KRNL(KRNLLIB_SetShortcutApp, HANDLE_IMPLEMENTED, "SetShortcutApp",
                  KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_FillTransRect, HANDLE_IMPLEMENTED, "FillTransRect",
                  KRNL_FillTransRect);
    REGISTER_KRNL(KRNLLIB_FloodFillWithRegion, HANDLE_IMPLEMENTED,
                  "FloodFillWithRegion", KRNL_FloodFillWithRegion);
    REGISTER_KRNL(KRNLLIB_InstallDeskHandleHook, HANDLE_IMPLEMENTED,
                  "InstallDeskHandleHook", KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_UnInstallDeskHandleHook, HANDLE_IMPLEMENTED,
                  "UnInstallDeskHandleHook", KRNL_StubVoid);
    REGISTER_KRNL(KRNLLIB_CheckAlarm, HANDLE_IMPLEMENTED, "CheckAlarm",
                  KRNL_StubVoid);
    REGISTER_KRNL(KRNLLIB_GetCardInfo, HANDLE_IMPLEMENTED, "GetCardInfo",
                  KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_nand_get_params, HANDLE_IMPLEMENTED,
                  "nand_get_params", KRNL_nand_get_params);
    REGISTER_KRNL(KRNLLIB_nand_read_page, HANDLE_IMPLEMENTED, "nand_read_page",
                  KRNL_nand_read_page);
    REGISTER_KRNL(KRNLLIB_SaveSystemSetting, HANDLE_IMPLEMENTED,
                  "SaveSystemSetting", KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_StretchBlt, HANDLE_IMPLEMENTED, "StretchBlt",
                  KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_PopUpAlarmList, HANDLE_IMPLEMENTED, "PopUpAlarmList",
                  KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_ExecColorSelector, HANDLE_IMPLEMENTED,
                  "ExecColorSelector", KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_CustomDrawingFileExist, HANDLE_IMPLEMENTED,
                  "CustomDrawingFileExist", KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_OpenCustomDrawing, HANDLE_IMPLEMENTED,
                  "OpenCustomDrawing", KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_ShowStartupMovie, HANDLE_IMPLEMENTED,
                  "ShowStartupMovie", KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_Startup_GetFixedInfo, HANDLE_IMPLEMENTED,
                  "Startup_GetFixedInfo", KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_Startup_LoadContent, HANDLE_IMPLEMENTED,
                  "Startup_LoadContent", KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_GetNextMultiLanguage, HANDLE_IMPLEMENTED,
                  "GetNextMultiLanguage", KRNL_GetNextMultiLanguage);
    REGISTER_KRNL(KRNLLIB_GetFreeMemory, HANDLE_IMPLEMENTED, "GetFreeMemory",
                  KRNL_GetFreeMemory);
    REGISTER_KRNL(KRNLLIB_SetallocNowId, HANDLE_IMPLEMENTED, "SetallocNowId",
                  KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_PrintfNotFreeMem, HANDLE_IMPLEMENTED,
                  "PrintfNotFreeMem", KRNL_StubZero);
    REGISTER_KRNL(KRNLLIB_ResetSystem, HANDLE_IMPLEMENTED, "ResetSystem",
                  KRNL_ResetSystem);
    REGISTER_KRNL(KRNLLIB_nand_is_bad_block, HANDLE_IMPLEMENTED,
                  "nand_is_bad_block", KRNL_nand_is_bad_block);
  }
} reg;
} // namespace

std::array<SyscallFn, SDKLIB_LastService - SDKLIB_FirstService + 1>
    service_table{};
std::array<SyscallFn, KRNLLIB_LastService - KRNLLIB_FirstService + 1>
    krnl_service_table{};