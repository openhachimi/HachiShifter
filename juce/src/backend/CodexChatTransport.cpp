#include "CodexChatTransport.h"
#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <appmodel.h>
#endif

namespace hachi::backend
{
CodexChatTransport::CodexChatTransport() : worker([this](std::stop_token stop) { run(stop); }) {}
CodexChatTransport::~CodexChatTransport() = default;
void CodexChatTransport::send(const juce::var& v)
{
    std::lock_guard lock(mutex);
    output.push_back(v);
}
bool CodexChatTransport::receive(juce::var& v)
{
    std::lock_guard lock(mutex);
    if (input.empty()) return false;
    v = std::move(input.front());
    input.pop_front();
    return true;
}

#if JUCE_WINDOWS
namespace
{
struct Handle final
{
    HANDLE h = nullptr;
    ~Handle() { close(); }
    void close()
    {
        if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h);
        h = nullptr;
    }
};

juce::File codexExecutable()
{
    // Explorer-launched editors don't inherit the desktop client's PATH.
    constexpr auto family = L"OpenAI.Codex_2p2nqsd0c76g0";
    UINT32 count = 0, length = 0;
    if (GetPackagesByPackageFamily(family, &count, nullptr, &length, nullptr) == ERROR_INSUFFICIENT_BUFFER)
    {
        std::vector<PWSTR> names(count);
        std::vector<wchar_t> buffer(length);
        if (GetPackagesByPackageFamily(family, &count, names.data(), &length, buffer.data()) == ERROR_SUCCESS)
            for (auto* name : names)
            {
                UINT32 size = 0;
                if (!name || GetPackagePathByFullName(name, &size, nullptr) != ERROR_INSUFFICIENT_BUFFER) continue;
                std::vector<wchar_t> path(size);
                if (GetPackagePathByFullName(name, &size, path.data()) == ERROR_SUCCESS)
                {
                    auto file = juce::File(juce::String(path.data())).getChildFile("app/resources/codex.exe");
                    if (file.existsAsFile()) return file;
                }
            }
    }
    // A PATH entry can be supplied by the launching application. Do not
    // start arbitrary executables with access to editor tools or linked text.
    return {};
}

struct Connection
{
    Handle writer, reader, child, job;
    bool launch(const juce::File& exe)
    {
        SECURITY_ATTRIBUTES sa { sizeof(sa), nullptr, TRUE };
        Handle childIn, childOut, childErr, mainThread;
        if (!CreatePipe(&childIn.h, &writer.h, &sa, 1024 * 1024)
            || !CreatePipe(&reader.h, &childOut.h, &sa, 256 * 1024)
            || !SetHandleInformation(writer.h, HANDLE_FLAG_INHERIT, 0)
            || !SetHandleInformation(reader.h, HANDLE_FLAG_INHERIT, 0)) return false;
        childErr.h = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
        job.h = CreateJobObjectW(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits {};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!job.h || childErr.h == INVALID_HANDLE_VALUE
            || !SetInformationJobObject(job.h, JobObjectExtendedLimitInformation, &limits, sizeof(limits))) return false;
        auto directory = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
            .getChildFile("HachiShifter").getChildFile("AI").getChildFile("session");
        if (directory.createDirectory().failed()) return false;
        auto path = exe.getFullPathName();
        juce::String command = path.quoted() + " app-server --stdio"
            " --disable shell_tool --disable unified_exec --disable apps --disable plugins"
            " --disable hooks --disable browser_use --disable computer_use --disable view_image"
            " --disable image_generation --disable multi_agent --disable code_mode"
            " --disable skill_mcp_dependency_install -c web_search=disabled";
        std::wstring cmd(command.toWideCharPointer());
        STARTUPINFOEXW si {};
        si.StartupInfo.cb = sizeof(si);
        si.StartupInfo.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        si.StartupInfo.wShowWindow = SW_HIDE;
        si.StartupInfo.hStdInput = childIn.h;
        si.StartupInfo.hStdOutput = childOut.h;
        si.StartupInfo.hStdError = childErr.h;
        HANDLE allowed[] {childIn.h, childOut.h, childErr.h};
        SIZE_T size = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
        juce::HeapBlock<char> storage(size);
        si.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.get());
        if (!InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &size)) return false;
        PROCESS_INFORMATION pi {};
        auto created = UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                allowed, sizeof(allowed), nullptr, nullptr)
            && CreateProcessW(path.toWideCharPointer(), cmd.data(), nullptr, nullptr, TRUE,
                CREATE_NO_WINDOW | CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, nullptr,
                directory.getFullPathName().toWideCharPointer(), &si.StartupInfo, &pi);
        DeleteProcThreadAttributeList(si.lpAttributeList);
        if (!created) return false;
        child.h = pi.hProcess;
        mainThread.h = pi.hThread;
        if (!AssignProcessToJobObject(job.h, child.h) || ResumeThread(mainThread.h) == DWORD(-1))
        {
            TerminateProcess(child.h, 1);
            return false;
        }
        return true;
    }
};
}
#endif

void CodexChatTransport::run(std::stop_token stop)
{
#if JUCE_WINDOWS
    const auto exe = codexExecutable();
    if (!exe.existsAsFile()) { state = notFound; return; }
    Connection pipe;
    if (!pipe.launch(exe)) { state = launchFailed; return; }
    // A pipe write may block on a failed server. Closing this private job also
    // releases the writer before the worker joins on shutdown.
    std::stop_callback terminate(stop, [&] { TerminateJobObject(pipe.job.h, 0); });
    std::string buffer;
    char bytes[32768];
    while (!stop.stop_requested())
    {
        juce::var packet;
        {
            std::lock_guard lock(mutex);
            if (!output.empty()) { packet = std::move(output.front()); output.pop_front(); }
        }
        if (!packet.isVoid())
        {
            auto line = juce::JSON::toString(packet, true) + "\n";
            auto n = static_cast<DWORD>(line.getNumBytesAsUTF8());
            DWORD written = 0;
            if (!WriteFile(pipe.writer.h, line.toRawUTF8(), n, &written, nullptr) || written != n) break;
        }
        DWORD available = 0, got = 0;
        if (!PeekNamedPipe(pipe.reader.h, nullptr, 0, nullptr, &available, nullptr)) break;
        if (!available)
        {
            if (WaitForSingleObject(pipe.child.h, 18) != WAIT_TIMEOUT) break;
            continue;
        }
        if (!ReadFile(pipe.reader.h, bytes, std::min<DWORD>(available, sizeof(bytes)), &got, nullptr) || !got) break;
        buffer.append(bytes, got);
        if (buffer.size() > 16 * 1024 * 1024) break;
        size_t from = 0, end = 0;
        while ((end = buffer.find('\n', from)) != std::string::npos)
        {
            auto message = juce::JSON::parse(juce::String::fromUTF8(buffer.data() + from, static_cast<int>(end - from)));
            from = end + 1;
            if (!message.isObject()) continue;
            std::lock_guard lock(mutex);
            if (input.size() >= 4096) { state = disconnected; return; }
            input.push_back(std::move(message));
        }
        buffer.erase(0, from);
    }
    state = disconnected;
#else
    juce::ignoreUnused(stop);
    state = notFound;
#endif
}
}
