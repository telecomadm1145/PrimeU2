#pragma once

#include "stdafx.h"

class Memory;

// ── dbgout.cpp ──
uint32_t dbgMsg(SystemServiceArguments *args);

// ── svc_system.cpp ──
uint32_t LCDOn(SystemServiceArguments *args);
uint32_t GetActiveLCD(SystemServiceArguments *args);
uint32_t SetSystemVariable(SystemServiceArguments *args);
uint32_t lcalloc(SystemServiceArguments *args);
uint32_t lmalloc(SystemServiceArguments *args);
uint32_t lrealloc(SystemServiceArguments *args);
uint32_t _lfree(SystemServiceArguments *args);
uint32_t GetSysTime(SystemServiceArguments *args);
uint32_t SysPowerOff(SystemServiceArguments *args);
uint32_t BatteryLowCheck(SystemServiceArguments *args);
uint32_t InterruptInitialize(SystemServiceArguments *args);
uint32_t InterruptMask(SystemServiceArguments *args);
uint32_t InterruptDisable(SystemServiceArguments *args);
uint32_t InterruptDone(SystemServiceArguments *args);
uint32_t GetEvent(SystemServiceArguments *args);
uint32_t GetMasterIDInfo(SystemServiceArguments *args);
uint32_t _FindResourceW(SystemServiceArguments *args);
uint32_t _LoadLibraryA(SystemServiceArguments *args);
uint32_t _FreeLibrary(SystemServiceArguments *args);
uint32_t _GetModuleFileNameA(SystemServiceArguments *args);
uint32_t prgrmIsRunning(SystemServiceArguments *args);
uint32_t ProgramIsRunningW(SystemServiceArguments *args);
uint32_t GetCurrentExecutable(SystemServiceArguments *);
uint32_t CreateFile(SystemServiceArguments *args);
uint32_t DeviceIoControl(SystemServiceArguments *args);
uint32_t CloseHandle(SystemServiceArguments *args);
uint32_t _OpenFile(SystemServiceArguments *args);
uint32_t _FileSize(SystemServiceArguments *args);
uint32_t _OpenSubFile(SystemServiceArguments *args);
uint32_t _CloseFile(SystemServiceArguments *args);
uint32_t _FseekFile(SystemServiceArguments *args);
uint32_t _ReadFile(SystemServiceArguments *args);
uint32_t FSGetDiskRoomState(SystemServiceArguments *args);

// ── svc_gdi.cpp ──
uint32_t rgbSetBkColor(SystemServiceArguments *args);
uint32_t rgbSetColor(SystemServiceArguments *args);
uint32_t rgbGetBkColor(SystemServiceArguments *args);
uint32_t rgbGetColor(SystemServiceArguments *args);
uint32_t SetTransparentColor(SystemServiceArguments *args);
uint32_t GetTransparentColor(SystemServiceArguments *args);
uint32_t SetPenStyle(SystemServiceArguments *args);
uint32_t GetPenStyle(SystemServiceArguments *args);
uint32_t GetPenSize(SystemServiceArguments *args);
uint32_t SetPenSize(SystemServiceArguments *args);
uint32_t SetDrawArea(SystemServiceArguments *args);
uint32_t GetDrawArea(SystemServiceArguments *args);
uint32_t GetPixel(SystemServiceArguments *args);
uint32_t SetPixel(SystemServiceArguments *args);
uint32_t DrawLine(SystemServiceArguments *args);
uint32_t DrawRect(SystemServiceArguments *args);
uint32_t FillRect(SystemServiceArguments *args);
uint32_t __fillrect(SystemServiceArguments *args);
uint32_t DrawRoundRect(SystemServiceArguments *args);
uint32_t DrawCircle(SystemServiceArguments *args);
uint32_t FillCircle(SystemServiceArguments *args);
uint32_t DrawEllipse(SystemServiceArguments *args);
uint32_t FillEllipse(SystemServiceArguments *args);
uint32_t ClearScreen(SystemServiceArguments *args);
uint32_t ClearSetArea(SystemServiceArguments *args);
uint32_t InverseSetArea(SystemServiceArguments *args);
uint32_t ScrollUp(SystemServiceArguments *args);
uint32_t ScrollDown(SystemServiceArguments *args);
uint32_t ScrollLeft(SystemServiceArguments *args);
uint32_t ScrollRight(SystemServiceArguments *args);
uint32_t GetRealLCD(SystemServiceArguments *args);
uint32_t SetRealLCD(SystemServiceArguments *args);
uint32_t SetActiveLCD(SystemServiceArguments *args);
uint32_t GetWindowSize(SystemServiceArguments *args);
uint32_t GetMaxScrX(SystemServiceArguments *args);
uint32_t GetMaxScrY(SystemServiceArguments *args);
uint32_t GetImageSize(SystemServiceArguments *args);
uint32_t ImageData(SystemServiceArguments *args);
uint32_t SizeofImage(SystemServiceArguments *args);
uint32_t FreeImage(SystemServiceArguments *args);
uint32_t CreateCompatibleImage(SystemServiceArguments *args);
uint32_t GetImage(SystemServiceArguments *args);
uint32_t PutImage(SystemServiceArguments *args);

// ── svc_system.cpp (encoding, PE/module/resource, system, events, LCD, clipboard) ──
uint32_t _MultiByteToWideChar(SystemServiceArguments *args);
uint32_t _WideCharToMultiByte(SystemServiceArguments *args);
uint32_t ConvCharToUnicode(SystemServiceArguments *args);
uint32_t ConvStrToUnicode(SystemServiceArguments *args);
uint32_t _GetProcAddress(SystemServiceArguments *args);
uint32_t _GetModuleHandleA(SystemServiceArguments *args);
uint32_t _LoadLibraryW(SystemServiceArguments *args);
uint32_t _GetModuleFileNameW(SystemServiceArguments *args);
uint32_t _GetModuleHandleW(SystemServiceArguments *args);
uint32_t GetCurrentPathW(SystemServiceArguments *args);
uint32_t CheckProgramIsStayResident(SystemServiceArguments *args);
uint32_t GetApplicationHeadInfoA(SystemServiceArguments *args);
uint32_t GetApplicationHeadInfoW(SystemServiceArguments *args);
uint32_t _SizeofResource(SystemServiceArguments *args);
uint32_t _OpenResourceItemFile(SystemServiceArguments *args);
uint32_t _CloseResourceItemFile(SystemServiceArguments *args);
uint32_t _FreeFindResInfo(SystemServiceArguments *args);
uint32_t _OpenFileW(SystemServiceArguments *args);
uint32_t _OpenFileEx(SystemServiceArguments *args);
uint32_t _TellFile(SystemServiceArguments *args);
uint32_t GetLanguageType(SystemServiceArguments *args);
uint32_t SetLanguageType(SystemServiceArguments *args);
uint32_t GetChineseFont(SystemServiceArguments *args);
uint32_t SetChineseFont(SystemServiceArguments *args);
uint32_t GetSystemDefaultLangID(SystemServiceArguments *args);
uint32_t SetSystemDefaultLangID(SystemServiceArguments *args);
uint32_t RegisterUserFont(SystemServiceArguments *args);
uint32_t UnRegisterUserFont(SystemServiceArguments *args);
uint32_t SetSysTime(SystemServiceArguments *args);
uint32_t Delay(SystemServiceArguments *args);
uint32_t SetAutoPowerOff(SystemServiceArguments *args);
uint32_t GetBatteryType(SystemServiceArguments *args);
uint32_t SetEventType(SystemServiceArguments *args);
uint32_t GetEventType(SystemServiceArguments *args);
uint32_t PutEvent(SystemServiceArguments *args);
uint32_t PutEventExt(SystemServiceArguments *args);
uint32_t ClearEvent(SystemServiceArguments *args);
uint32_t ClearAllEvents(SystemServiceArguments *args);
uint32_t TestKeyEvent(SystemServiceArguments *args);
uint32_t LCDOff(SystemServiceArguments *args);
uint32_t CheckLCDOn(SystemServiceArguments *args);
uint32_t GetLCDContrast(SystemServiceArguments *args);
uint32_t SetLCDContrast(SystemServiceArguments *args);
uint32_t CopyToClipBoard(SystemServiceArguments *args);
uint32_t CopyFromClipBoard(SystemServiceArguments *args);
uint32_t ClearClipBoard(SystemServiceArguments *args);
uint32_t GetClipBoardTextLength(SystemServiceArguments *args);

// ── svc_thread.cpp ──
// Thread
uint32_t OSCreateThread(SystemServiceArguments *args);
uint32_t OSTerminateThread(SystemServiceArguments *args);
uint32_t OSSetThreadPriority(SystemServiceArguments *args);
uint32_t OSGetThreadPriority(SystemServiceArguments *args);
uint32_t OSSuspendThread(SystemServiceArguments *args);
uint32_t OSResumeThread(SystemServiceArguments *args);
uint32_t OSWakeUpThread(SystemServiceArguments *args);
uint32_t OSExitThread(SystemServiceArguments *args);
uint32_t OSSleep(SystemServiceArguments *args);

// Semaphore
uint32_t OSCreateSemaphore(SystemServiceArguments *args);
uint32_t OSWaitForSemaphore(SystemServiceArguments *args);
uint32_t OSReleaseSemaphore(SystemServiceArguments *args);
uint32_t OSCloseSemaphore(SystemServiceArguments *args);

// Event
uint32_t OSCreateEvent(SystemServiceArguments *args);
uint32_t OSWaitForEvent(SystemServiceArguments *args);
uint32_t OSSetEvent(SystemServiceArguments *args);
uint32_t OSResetEvent(SystemServiceArguments *args);
uint32_t OSCloseEvent(SystemServiceArguments *args);

// Critical Section
uint32_t OSInitCriticalSection(SystemServiceArguments *args);
uint32_t OSEnterCriticalSection(SystemServiceArguments *args);
uint32_t OSLeaveCriticalSection(SystemServiceArguments *args);
uint32_t OSDeleteCriticalSection(SystemServiceArguments *args);

// Message Queue
uint32_t OSCreateMsgQue(SystemServiceArguments *args);
uint32_t OSPostMsgQue(SystemServiceArguments *args);
uint32_t OSSendMsgQue(SystemServiceArguments *args);
uint32_t OSPeekMsgQue(SystemServiceArguments *args);
uint32_t OSGetMsgQue(SystemServiceArguments *args);
uint32_t OSCloseMsgQue(SystemServiceArguments *args);
uint32_t OSSetLastError(SystemServiceArguments *args);
uint32_t OSGetLastError(SystemServiceArguments *args);

// ── svc_filesystem.cpp ──
uint32_t __afopen(SystemServiceArguments *args);
uint32_t __wfopen(SystemServiceArguments *args);
uint32_t _fclose(SystemServiceArguments *args);
uint32_t _fread(SystemServiceArguments *args);
uint32_t _fwrite(SystemServiceArguments *args);
uint32_t __fseek(SystemServiceArguments *args);
uint32_t __ftell(SystemServiceArguments *args);
uint32_t _filesize(SystemServiceArguments *args);
uint32_t _amkdir(SystemServiceArguments *args);
uint32_t _wmkdir(SystemServiceArguments *args);
uint32_t _wrmdir(SystemServiceArguments *args);
uint32_t _achdir(SystemServiceArguments *args);
uint32_t _wchdir(SystemServiceArguments *args);
uint32_t _aremove(SystemServiceArguments *args);
uint32_t _wremove(SystemServiceArguments *args);
uint32_t _GetPrivateProfileString(SystemServiceArguments *args);
uint32_t _SetPrivateProfileString(SystemServiceArguments *args);
uint32_t _afindfirst(SystemServiceArguments *args);
#undef _wfindfirst
uint32_t _wfindfirst(SystemServiceArguments *args);
uint32_t _afindnext(SystemServiceArguments *args);
#undef _wfindnext
uint32_t _wfindnext(SystemServiceArguments *args);
uint32_t _findclose(SystemServiceArguments *args);
uint32_t _afnsplit(SystemServiceArguments *args);
uint32_t _afnmerge(SystemServiceArguments *args);
uint32_t __fflush(SystemServiceArguments *args);
uint32_t _fflushall(SystemServiceArguments *args);
uint32_t _rewind(SystemServiceArguments *args);
uint32_t _feof(SystemServiceArguments *args);
uint32_t _fgetc(SystemServiceArguments *args);
uint32_t _fgets(SystemServiceArguments *args);
uint32_t _fputc(SystemServiceArguments *args);
uint32_t _fputs(SystemServiceArguments *args);
uint32_t _arename(SystemServiceArguments *args);
uint32_t _wrename(SystemServiceArguments *args);
uint32_t _armdir(SystemServiceArguments *args);
uint32_t _agetcurdir(SystemServiceArguments *args);
uint32_t _afgetattr(SystemServiceArguments *args);
uint32_t _wfgetattr(SystemServiceArguments *args);
uint32_t _afsetattr(SystemServiceArguments *args);
uint32_t _wfsetattr(SystemServiceArguments *args);
uint32_t _wfnsplit(SystemServiceArguments *args);
uint32_t _wfnmerge(SystemServiceArguments *args);
uint32_t _isformateddisk(SystemServiceArguments *args);
uint32_t _getfattype(SystemServiceArguments *args);
uint32_t _setdisk(SystemServiceArguments *args);
uint32_t _getdisk(SystemServiceArguments *args);
uint32_t _getdiskchar(SystemServiceArguments *args);
uint32_t _setdiskchar(SystemServiceArguments *args);
uint32_t _getdisknum(SystemServiceArguments *args);
uint32_t mount_file_disk(SystemServiceArguments *args);
uint32_t umount_file_disk(SystemServiceArguments *args);
uint32_t __open(SystemServiceArguments *args);
uint32_t __wopen(SystemServiceArguments *args);
uint32_t __creat(SystemServiceArguments *args);
uint32_t __wcreat(SystemServiceArguments *args);
uint32_t __close(SystemServiceArguments *args);
uint32_t __commit(SystemServiceArguments *args);
uint32_t __dup(SystemServiceArguments *args);
uint32_t __eof(SystemServiceArguments *args);
uint32_t __get_errno(SystemServiceArguments *args);
uint32_t __set_errno(SystemServiceArguments *args);
uint32_t __lseek(SystemServiceArguments *args);
uint32_t __lseeki64(SystemServiceArguments *args);
uint32_t __read(SystemServiceArguments *args);
uint32_t __write(SystemServiceArguments *args);
uint32_t __tell(SystemServiceArguments *args);
uint32_t __telli64(SystemServiceArguments *args);
uint32_t __truncate(SystemServiceArguments *args);

// ── svc_system.cpp — event input (called from UI layer) ──
void EnqueueEvent(struct UIMultipressEvent uime);
void EnqueueSpecial(int val);
void TouchUpdate(int x, int y, int finger_id, enum ui_event_type_e status);

// ── svc_system.cpp ──
void sys_init();