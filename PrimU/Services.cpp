// Services.cpp — 服务注册表
// 所有 handler 实现已迁移到 svc_filesystem.cpp、svc_thread.cpp、svc_system.cpp
// 共用基础设施在 svc_common.h / svc_common.cpp（VFileSystem / VMPath）

#include "Services.h"
#include "handlers.h"
#include "stdafx.h"

#define REGISTER_HANDLER(id, s, n, h)                                          \
  service_table.at(id - SDKLIB_FirstService) = h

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
    REGISTER_HANDLER(SDKLIB_InterruptInitialize, HANDLE_NAMEONLY,
                     "InterruptInitialize", InterruptInitialize);
    REGISTER_HANDLER(SDKLIB_InterruptMask, HANDLE_NAMEONLY, "InterruptMask",
                     InterruptMask);
    REGISTER_HANDLER(SDKLIB_InterruptDisable, HANDLE_NAMEONLY,
                     "InterruptDisable", InterruptDisable);
    REGISTER_HANDLER(SDKLIB_InterruptDone, HANDLE_NAMEONLY, "InterruptDone",
                     InterruptDone);
    REGISTER_HANDLER(SDKLIB_SysPowerOff, HANDLE_NAMEONLY, "SysPowerOff",
                     SysPowerOff);
    REGISTER_HANDLER(SDKLIB_SetAutoPowerOff, HANDLE_IMPLEMENTED,
                     "SetAutoPowerOff", SetAutoPowerOff);
    REGISTER_HANDLER(SDKLIB_GetBatteryType, HANDLE_IMPLEMENTED,
                     "GetBatteryType", GetBatteryType);
    REGISTER_HANDLER(SDKLIB_BatteryLowCheck, HANDLE_NAMEONLY, "BatteryLowCheck",
                     BatteryLowCheck);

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

    // ── 内存分配 ──
    REGISTER_HANDLER(SDKLIB_lmalloc, HANDLE_IMPLEMENTED, "lmalloc", lmalloc);
    REGISTER_HANDLER(SDKLIB_lcalloc, HANDLE_IMPLEMENTED, "lcalloc", lcalloc);
    REGISTER_HANDLER(SDKLIB_lrealloc, HANDLE_IMPLEMENTED, "lrealloc", lrealloc);
    REGISTER_HANDLER(SDKLIB__lfree, HANDLE_IMPLEMENTED, "_lfree", _lfree);

    // ── 事件输入 ──
    REGISTER_HANDLER(SDKLIB_GetEvent, HANDLE_IMPLEMENTED, "GetEvent", GetEvent);
    REGISTER_HANDLER(SDKLIB_SetEventType, HANDLE_IMPLEMENTED, "SetEventType",
                     SetEventType);
    REGISTER_HANDLER(SDKLIB_GetEventType, HANDLE_IMPLEMENTED, "GetEventType",
                     GetEventType);
    REGISTER_HANDLER(SDKLIB_PutEvent, HANDLE_IMPLEMENTED, "PutEvent", PutEvent);
    REGISTER_HANDLER(SDKLIB_PutEventExt, HANDLE_IMPLEMENTED, "PutEventExt",
                     PutEventExt);
    REGISTER_HANDLER(SDKLIB_ClearEvent, HANDLE_IMPLEMENTED, "ClearEvent",
                     ClearEvent);
    REGISTER_HANDLER(SDKLIB_ClearAllEvents, HANDLE_IMPLEMENTED,
                     "ClearAllEvents", ClearAllEvents);
    REGISTER_HANDLER(SDKLIB_TestKeyEvent, HANDLE_IMPLEMENTED, "TestKeyEvent",
                     TestKeyEvent);
    REGISTER_HANDLER(SDKLIB_SetSystemVariable, HANDLE_NAMEONLY,
                     "SetSystemVariable", SetSystemVariable);

    // ── 系统 / 时间 / ID / 字体 / 语言 / 剪贴板 / 编码 ──
    REGISTER_HANDLER(SDKLIB_Delay, HANDLE_IMPLEMENTED, "Delay", Delay);
    REGISTER_HANDLER(SDKLIB_GetSysTime, HANDLE_IMPLEMENTED, "GetSysTime",
                     GetSysTime);
    REGISTER_HANDLER(SDKLIB_SetSysTime, HANDLE_IMPLEMENTED, "SetSysTime",
                     SetSysTime);
    REGISTER_HANDLER(SDKLIB_GetMasterIDInfo, HANDLE_NAMEONLY, "GetMasterIDInfo",
                     GetMasterIDInfo);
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

    // ── INI ──
    REGISTER_HANDLER(SDKLIB__GetPrivateProfileString, HANDLE_IMPLEMENTED,
                     "_GetPrivateProfileString", _GetPrivateProfileString);
    REGISTER_HANDLER(SDKLIB__WritePrivateProfileString, HANDLE_NAMEONLY,
                     "_WritePrivateProfileString", _SetPrivateProfileString);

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
    REGISTER_HANDLER(SDKLIB_GetCurrentPathA, HANDLE_IMPLEMENTED,
                     "GetCurrentPathA", GetCurrentExecutable);
    REGISTER_HANDLER(SDKLIB_GetCurrentPathW, HANDLE_IMPLEMENTED,
                     "GetCurrentPathW", GetCurrentPathW);
    REGISTER_HANDLER(SDKLIB_ProgramIsRunningA, HANDLE_IMPLEMENTED,
                     "ProgramIsRunningA", prgrmIsRunning);
    REGISTER_HANDLER(SDKLIB_ProgramIsRunningW, HANDLE_NAMEONLY,
                     "ProgramIsRunningW", ProgramIsRunningW);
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
    REGISTER_HANDLER(SDKLIB_CreateFile, HANDLE_NAMEONLY, "CreateFile",
                     CreateFile);
    REGISTER_HANDLER(SDKLIB_DeviceIoControl, HANDLE_NAMEONLY, "DeviceIoControl",
                     DeviceIoControl);
    REGISTER_HANDLER(SDKLIB_CloseHandle, HANDLE_NAMEONLY, "CloseHandle",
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
  }
} reg;
} // namespace

std::array<SyscallFn, SDKLIB_LastService - SDKLIB_FirstService + 1>
    service_table{};