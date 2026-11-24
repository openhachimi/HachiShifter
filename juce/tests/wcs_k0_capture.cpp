#include <windows.h>
#include <shellapi.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#pragma comment(lib, "shell32.lib")
static std::wstring quote(const std::wstring& s) {
    std::wstring out=L"\""; size_t slashes=0;
    for(wchar_t c:s) {
        if(c==L'\\') {++slashes; continue;}
        out.append(c==L'"'?2*slashes+1:slashes,L'\\');slashes=0;out+=c;
    }
    out.append(2*slashes,L'\\');out+=L'"';return out;
}
int wmain() {
    int count=0; auto args=CommandLineToArgvW(GetCommandLineW(),&count);
    wchar_t base[32768];GetModuleFileNameW(nullptr,base,32768);
    auto dir=std::filesystem::path(base).parent_path()/std::to_wstring(GetCurrentProcessId());
    std::filesystem::create_directories(dir);
    std::ofstream log(dir/L"argv.utf16",std::ios::binary);
    for(int i=0;i<count;++i) {log.write((const char*)args[i],wcslen(args[i])*2);wchar_t nl=L'\n';log.write((const char*)&nl,2);}log.close();
    auto engine=std::filesystem::path(base).parent_path()/L"WCSNDM.exe";
    std::wstring cmd=quote(engine.wstring());for(int i=1;i<count;++i)cmd+=L" "+quote(args[i]);
    STARTUPINFOW si{};si.cb=sizeof(si);PROCESS_INFORMATION pi{};
    if(!CreateProcessW(engine.c_str(),cmd.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW,nullptr,nullptr,&si,&pi))return 127;
    WaitForSingleObject(pi.hProcess,INFINITE);DWORD code=0;GetExitCodeProcess(pi.hProcess,&code);
    CloseHandle(pi.hThread);CloseHandle(pi.hProcess);
    if(count>2)CopyFileW(args[2],(dir/L"render.wav").c_str(),FALSE);
    std::ofstream status(dir/L"exit.txt");status<<code;
    LocalFree(args);return (int)code;
}
