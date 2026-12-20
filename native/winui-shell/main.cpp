#include "pch.h"
#include "App.xaml.h"
#include <WindowsAppSDK-VersionInfo.h>
using namespace winrt;
using namespace winrt::Microsoft::UI::Xaml;
namespace {
void WriteStartupFailure(wchar_t const* stage, HRESULT hr) { wchar_t message[256]{}; swprintf_s(message,L"SoundDeck startup failed at %ls: 0x%08X\r\n",stage,static_cast<unsigned>(hr)); HANDLE f=CreateFileW(L"SoundDeck-startup-error.txt",GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr); if(f!=INVALID_HANDLE_VALUE){DWORD n{};WriteFile(f,message,(DWORD)(wcslen(message)*sizeof(wchar_t)),&n,nullptr);CloseHandle(f);} }
bool HasPackageIdentity() noexcept { UINT32 length{}; return GetCurrentPackagePath(&length,nullptr)!=APPMODEL_ERROR_NO_PACKAGE; }
bool LaunchInstalledPackage() noexcept { auto r=ShellExecuteW(nullptr,L"open",L"shell:AppsFolder\\SoundDeck_gq9v45z11pcdj!App",nullptr,nullptr,SW_SHOWNORMAL); return reinterpret_cast<INT_PTR>(r)>32; }
}
int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int) {
 bool boot=false;
 if(!HasPackageIdentity()){ if(LaunchInstalledPackage()) return 0; PACKAGE_VERSION min{}; HRESULT hr=MddBootstrapInitialize2(WINDOWSAPPSDK_RELEASE_MAJORMINOR,WINDOWSAPPSDK_RELEASE_VERSION_TAG_W,min,MddBootstrapInitializeOptions_None); if(FAILED(hr)){ if(LaunchInstalledPackage()) return 0; WriteStartupFailure(L"bootstrap",hr); return (int)hr; } boot=true; }
 HANDLE instanceMutex=CreateMutexW(nullptr,TRUE,L"Local\\SoundDeck.SingleInstance");
 if(!instanceMutex) { if(boot) MddBootstrapShutdown(); return 0; }
 if(GetLastError()==ERROR_ALREADY_EXISTS) {
  // Another SoundDeck owns the tray: ask it to show the panel and leave.
  if(HWND host=FindWindowW(L"SoundDeck.TrayHost",nullptr)) { DWORD pid{}; GetWindowThreadProcessId(host,&pid); AllowSetForegroundWindow(pid); PostMessageW(host,WM_APP+43,0,0); CloseHandle(instanceMutex); if(boot) MddBootstrapShutdown(); return 0; }
  // No tray window: the owner is exiting (or stuck). Take over once it releases the lock.
  DWORD w=WaitForSingleObject(instanceMutex,5000);
  if(w!=WAIT_OBJECT_0 && w!=WAIT_ABANDONED) { CloseHandle(instanceMutex); if(boot) MddBootstrapShutdown(); return 0; }
 }
 try { init_apartment(apartment_type::single_threaded); Application::Start([](auto&&){make<::winrt::SoundDeck::implementation::App>();}); }
 catch(winrt::hresult_error const& e){WriteStartupFailure(L"xaml",e.code());if(boot)MddBootstrapShutdown();return (int)e.code().value;}
 catch(...){WriteStartupFailure(L"unknown",E_FAIL);if(boot)MddBootstrapShutdown();return -1;}
 ReleaseMutex(instanceMutex); CloseHandle(instanceMutex);
 if(boot)MddBootstrapShutdown();
 // XAML may keep worker threads alive after Start returns; end the process explicitly.
 ExitProcess(0);
}
