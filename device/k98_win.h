/* Minimal declarations for MSVC x64. build.ps1 generates the import libraries
   directly from the module markers here, including when no SDK is installed. */
#pragma once
#if !defined(_MSC_VER) || !defined(_M_X64)
#error This device module requires MSVC x64.
#endif
typedef unsigned char U8;
typedef unsigned short U16;
typedef unsigned long U32;
typedef unsigned __int64 U64;
typedef __int64 I64;
typedef void *Handle;
typedef U32 (__stdcall *ThreadFn)(void *);
typedef struct { U16 year,month,weekday,day,hour,minute,second,ms; } TimeFields;
typedef struct { U32 size,tick; } InputStamp;
typedef struct {
    U32 size,usage,pid;
    U64 heap;
    U32 module,threads,parent;
    long priority;
    U32 flags;
    U16 name[260];
} ProcessInfo;
typedef struct { U32 size; U16 vid,pid,version; } HidAttr;
typedef struct { U32 a; U16 b,c; U8 d[8]; } Guid;
#define BAD_HANDLE ((Handle)(I64)-1)
#define WIN __declspec(dllimport)
#define KERNEL32 WIN
#define USER32 WIN
#define HID WIN
#define CFGMGR32 WIN

KERNEL32 Handle __stdcall GetModuleHandleW(const U16*);
KERNEL32 U32 __stdcall GetLastError(void);
KERNEL32 U32 __stdcall GetTickCount(void);
KERNEL32 int __stdcall QueryPerformanceCounter(I64*);
KERNEL32 int __stdcall QueryPerformanceFrequency(I64*);
KERNEL32 void __stdcall Sleep(U32);
KERNEL32 void __stdcall GetLocalTime(TimeFields*);
KERNEL32 Handle __stdcall CreateThread(void*,U64,ThreadFn,void*,U32,U32*);
KERNEL32 Handle __stdcall CreateEventW(void*,int,int,const U16*);
KERNEL32 int __stdcall SetEvent(Handle);
KERNEL32 U32 __stdcall WaitForSingleObject(Handle,U32);
KERNEL32 U32 __stdcall WaitForMultipleObjects(U32,const Handle*,int,U32);
KERNEL32 Handle __stdcall CreateWaitableTimerExW(void*,const U16*,U32,U32);
KERNEL32 int __stdcall SetWaitableTimer(Handle,const I64*,long,void*,void*,int);
KERNEL32 void __stdcall AcquireSRWLockExclusive(void*);
KERNEL32 U8 __stdcall TryAcquireSRWLockExclusive(void*);
KERNEL32 void __stdcall ReleaseSRWLockExclusive(void*);
KERNEL32 int __stdcall CloseHandle(Handle);
KERNEL32 int __stdcall CancelSynchronousIo(Handle);
KERNEL32 Handle __stdcall CreateFileW(const U16*,U32,U32,void*,U32,U32,Handle);
KERNEL32 int __stdcall WriteFile(Handle,const void*,U32,U32*,void*);
KERNEL32 int __stdcall GetFileSizeEx(Handle,I64*);
KERNEL32 int __stdcall MoveFileExW(const U16*,const U16*,U32);
KERNEL32 U32 __stdcall GetEnvironmentVariableW(const U16*,U16*,U32);
KERNEL32 int __stdcall CreateDirectoryW(const U16*,void*);
KERNEL32 Handle __stdcall GetProcessHeap(void);
KERNEL32 void* __stdcall HeapAlloc(Handle,U32,U64);
KERNEL32 int __stdcall HeapFree(Handle,U32,void*);
KERNEL32 Handle __stdcall CreateToolhelp32Snapshot(U32,U32);
KERNEL32 int __stdcall Process32FirstW(Handle,ProcessInfo*);
KERNEL32 int __stdcall Process32NextW(Handle,ProcessInfo*);
USER32 int __stdcall GetLastInputInfo(InputStamp*);
CFGMGR32 U32 __stdcall CM_Get_Device_Interface_List_SizeW(U32*,Guid*,const U16*,U32);
CFGMGR32 U32 __stdcall CM_Get_Device_Interface_ListW(Guid*,const U16*,U16*,U32,U32);
HID void __stdcall HidD_GetHidGuid(Guid*);
HID U8 __stdcall HidD_GetAttributes(Handle,HidAttr*);
HID U8 __stdcall HidD_GetPreparsedData(Handle,void**);
HID U8 __stdcall HidD_FreePreparsedData(void*);
HID long __stdcall HidP_GetCaps(void*,U16*);
HID U8 __stdcall HidD_SetFeature(Handle,void*,U32);
HID U8 __stdcall HidD_GetFeature(Handle,void*,U32);
#define BCRYPT WIN
KERNEL32 U32 __stdcall GetModuleFileNameW(Handle,U16*,U32);
KERNEL32 int __stdcall ReadFile(Handle,void*,U32,U32*,void*);
BCRYPT long __stdcall BCryptOpenAlgorithmProvider(Handle*,const U16*,const U16*,U32);
BCRYPT long __stdcall BCryptHash(Handle,U8*,U32,U8*,U32,U8*,U32);
BCRYPT long __stdcall BCryptCloseAlgorithmProvider(Handle,U32);
KERNEL32 int __stdcall GetFileAttributesExW(const U16*,int,void*);
KERNEL32 int __stdcall MultiByteToWideChar(U32,U32,const char*,int,U16*,int);
KERNEL32 int __stdcall WideCharToMultiByte(U32,U32,const U16*,int,char*,int,const char*,int*);
KERNEL32 U32 __stdcall GetDriveTypeW(const U16*);
