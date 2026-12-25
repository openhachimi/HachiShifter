#include "LocalAiTurn.h"
#if JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <appmodel.h>
#include <algorithm>
#include <array>
#include <thread>
#include <vector>
#endif

namespace hachi::backend
{
#if JUCE_WINDOWS
namespace
{
using juce::File;
using juce::String;

bool validId(const String& provider, String value)
{
    constexpr auto hex = "0123456789abcdefABCDEF";
    if (provider == "opencode")
        return value.startsWith("ses_") && value.length() > 4 && value.length() <= 128
            && value.substring(4).containsOnly("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_-");
    if (provider == "dsh" && value.startsWith("session-")) value = value.substring(8);
    return value.length() == 36 && value[8] == '-' && value[13] == '-' && value[18] == '-'
        && value[23] == '-' && value.removeCharacters("-").length() == 32
        && value.removeCharacters("-").containsOnly(hex);
}

String registryValue(HKEY root,const wchar_t* key,const wchar_t* name)
{
    std::vector<wchar_t> value(32768);
    DWORD size=DWORD(value.size()*sizeof(wchar_t));
    if(RegGetValueW(root,key,name,RRF_RT_REG_SZ|RRF_RT_REG_EXPAND_SZ,nullptr,value.data(),&size)!=ERROR_SUCCESS)return {};
    return String(value.data());
}

File packagedCodex()
{
    constexpr auto family=L"OpenAI.Codex_2p2nqsd0c76g0";
    UINT32 count=0,length=0;
    if(GetPackagesByPackageFamily(family,&count,nullptr,&length,nullptr)!=ERROR_INSUFFICIENT_BUFFER)return {};
    std::vector<PWSTR> names(count);
    std::vector<wchar_t> buffer(length);
    if(GetPackagesByPackageFamily(family,&count,names.data(),&length,buffer.data())!=ERROR_SUCCESS)return {};
    for(auto* name:names)
    {
        UINT32 n=0;
        if(!name||GetPackagePathByFullName(name,&n,nullptr)!=ERROR_INSUFFICIENT_BUFFER)continue;
        std::vector<wchar_t> path(n);
        if(GetPackagePathByFullName(name,&n,path.data())==ERROR_SUCCESS)
        {
            const auto file=File(String(path.data())).getChildFile("app/resources/codex.exe");
            if(file.existsAsFile())return file;
        }
    }
    return {};
}

// Explorer can retain an outdated environment. Prefer an explicitly supplied
// PATH (including test doubles), then current registry PATHs and install roots.
// Do not use SearchPath, the project CWD, shell shims, or relative path entries.
File locate(const String& name)
{
    if(name!="node"&&name!="codex"&&name!="claude"&&name!="opencode"&&name!="dsh")return {};
    juce::StringArray paths;
    const auto add=[&](const String& input){
        for(auto token:juce::StringArray::fromTokens(input,";","\""))
        {
            token=token.trim().unquoted();
            if(token.containsChar('%'))
            {
                std::vector<wchar_t> text(32768);
                const auto n=ExpandEnvironmentStringsW(token.toWideCharPointer(),text.data(),DWORD(text.size()));
                if(n==0||n>text.size())continue;
                token=String(text.data());
            }
            if(token.length()<3||token[1]!=':'||(token[2]!='\\'&&token[2]!='/')||token.containsAnyOf("\"\r\n%"))continue;
            paths.addIfNotAlreadyThere(File(token).getFullPathName(),true);
        }
    };
    add(juce::SystemStats::getEnvironmentVariable("PATH",{}));
    add(registryValue(HKEY_CURRENT_USER,L"Environment",L"Path"));
    add(registryValue(HKEY_LOCAL_MACHINE,L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment",L"Path"));
    for(auto hive:{HKEY_CURRENT_USER,HKEY_LOCAL_MACHINE})
    {
        add(registryValue(hive,L"SOFTWARE\\Node.js",L"InstallPath"));
        for(auto var:{L"NVM_SYMLINK",L"NPM_CONFIG_PREFIX"})add(registryValue(hive,L"Environment",var));
    }
    for(auto var:{"NVM_SYMLINK","NPM_CONFIG_PREFIX"})add(juce::SystemStats::getEnvironmentVariable(var,{}));
    const auto home=File::getSpecialLocation(File::userHomeDirectory);
    for(auto suffix:{".local/bin",".opencode/bin",".bun/bin","scoop/shims","AppData/Roaming/npm","AppData/Local/Programs/OpenAI/Codex/bin","AppData/Local/Programs/nodejs","AppData/Local/Volta/bin","AppData/Local/pnpm"})
        add(home.getChildFile(suffix).getFullPathName());
    for(auto path:{"%APPDATA%/npm","%LOCALAPPDATA%/Programs/OpenAI/Codex/bin","%LOCALAPPDATA%/Programs/nodejs","%ProgramFiles%/nodejs","%ProgramFiles(x86)%/nodejs"})add(path);
    String entry;
    if(name=="dsh")entry="@deepseek-ai/dsh/lib/bin.js";
    if(name=="codex")entry="@openai/codex/bin/codex.js";
    if(name=="claude")entry="@anthropic-ai/claude-code/cli.js";
    if(name=="opencode")entry="opencode-ai/bin/opencode";
    for(const auto& path:paths)
    {
        File dir(path);
        const auto direct=dir.getChildFile(name+".exe");
        if(direct.existsAsFile())return direct;
        if(name=="opencode")
        {
            const auto native=dir.getChildFile("node_modules/opencode-ai/bin/opencode.exe");
            if(native.existsAsFile())return native;
        }
        if(entry.isNotEmpty())
        {
            const auto js=dir.getChildFile("node_modules/"+entry);
            if(js.existsAsFile()&&locate("node").existsAsFile())return js;
        }
    }
    if(name=="codex")return packagedCodex();
    return {};
}

bool validModel(const String& model)
{
    return model.isEmpty()||(model.length()<=200&&juce::CharacterFunctions::isLetterOrDigit(model[0])
        &&model.containsOnly("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789/._:@+-[]")
        &&!model.contains("..")&&!model.contains("//")&&!model.endsWithChar('/'));
}

struct Handle
{
    HANDLE h = nullptr;
    Handle() = default;
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    ~Handle() { close(); }
    void close() { if (h) CloseHandle(h); h = nullptr; }
};

struct Attributes
{
    std::vector<unsigned char> bytes;
    LPPROC_THREAD_ATTRIBUTE_LIST list = nullptr;
    ~Attributes() { if (list) DeleteProcThreadAttributeList(list); }
    bool init(HANDLE (&handles)[3])
    {
        SIZE_T size = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
        if (!size) return false;
        bytes.resize(size);
        auto* ptr = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(bytes.data());
        if (!InitializeProcThreadAttributeList(ptr, 1, 0, &size)) return false;
        list = ptr;
        return UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                         handles, sizeof(handles), nullptr, nullptr) != FALSE;
    }
};

bool drain(HANDLE pipe, std::string& bytes, size_t limit, bool diagnostic)
{
    std::array<char, 16384> chunk;
    // Bound the work per pass even if a producer is continuously writing.
    for (int i = 0; i < 32; ++i)
    {
        DWORD available = 0, count = 0;
        if (!PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr)) return GetLastError() == ERROR_BROKEN_PIPE;
        if (!available) break;
        if (!ReadFile(pipe, chunk.data(), std::min<DWORD>(available, DWORD(chunk.size())), &count, nullptr))
            return GetLastError() == ERROR_BROKEN_PIPE;
        bytes.append(chunk.data(), count);
        if (bytes.size() > limit)
        {
            if (!diagnostic) return false;
            bytes.erase(0, bytes.size() - limit);
        }
    }
    return true;
}

LocalAiReply parseTurn(const String& provider, const String& requested, const String& output)
{
    LocalAiReply result;
    bool complete = false;
    const auto identity = [&](const String& value)
    {
        if (!validId(provider, value) || (requested.isNotEmpty() && requested != value)
            || (result.id.isNotEmpty() && result.id != value)) return false;
        result.id = value;
        return true;
    };
    for (const auto& line : juce::StringArray::fromLines(output))
    {
        const auto event = juce::JSON::parse(line);
        if (!event.isObject()) continue;
        const auto type = event["type"].toString();
        if (type == "error" || type == "turn.failed") return {{}, {}, "CLI reported a failed turn."};
        if (provider == "codex")
        {
            if (type == "thread.started" && !identity(event["thread_id"].toString())) return {{}, {}, "Codex session mismatch."};
            if (type == "item.completed" && event["item"]["type"].toString() == "agent_message")
                result.text = event["item"]["text"].toString();
            if (type == "turn.completed") complete = true;
        }
        else if (provider == "claude" && type == "result")
        {
            if (!identity(event["session_id"].toString())) return {{}, {}, "Claude session mismatch."};
            if ((bool) event["is_error"] || event["subtype"].toString() != "success") return {{}, {}, "Claude turn failed."};
            result.text = event["result"].toString();
            complete = true;
        }
        else if (provider == "opencode")
        {
            if (event.hasProperty("sessionID") && !identity(event["sessionID"].toString())) return {{}, {}, "OpenCode session mismatch."};
            if (type == "text")
            {
                if (!identity(event["sessionID"].toString())) return {{}, {}, "OpenCode reply lacks session identity."};
                if (result.text.isNotEmpty()) result.text += "\n";
                result.text += event["part"]["text"].toString();
                complete = true;
            }
        }
        else if (provider == "dsh" && (type == "session" || type == "final"))
        {
            if (!identity(event["sessionId"].toString())) return {{}, {}, "DSH session mismatch."};
            if (type == "final")
            {
                complete = event["reason"]["kind"].toString() == "completed";
                result.text = event["text"].toString();
            }
        }
    }
    if (!complete || result.id.isEmpty() || result.text.trim().isEmpty()) return {{}, {}, "No complete CLI reply with a valid session ID."};
    return result;
}
}
#endif

TuningProgram TuningProgram::resolve(const juce::File& packaged,const juce::StringArray& roots)
{
    if(packaged.getFileName().equalsIgnoreCase("codex.exe")&&packaged.existsAsFile())return {packaged,{}};
    juce::File script,node;
    for(const auto& raw:roots){
        if(!juce::File::isAbsolutePath(raw)||raw.containsAnyOf("\"\r\n%")||raw.replaceCharacter('\\','/').contains("/../"))continue;
#if JUCE_WINDOWS
        if(raw.length()<3||!juce::CharacterFunctions::isLetter(raw[0])||raw[1]!=':'||(raw[2]!='/'&&raw[2]!='\\'))continue;
#endif
        const juce::File dir(raw);
        const auto direct=dir.getChildFile("codex.exe");
        if(direct.existsAsFile())return {direct,{}};
        const auto entry=dir.getChildFile("node_modules/@openai/codex/bin/codex.js");
        if(script==juce::File{}&&entry.existsAsFile())script=entry;
        const auto runtime=dir.getChildFile("node.exe");
        if(node==juce::File{}&&runtime.existsAsFile())node=runtime;
    }
    if(script!=juce::File{}&&node!=juce::File{})return {node,script};
    return {};
}

juce::String TuningProgram::commandPrefix() const
{
    if(!executable.existsAsFile())return {};
    if(script==juce::File{})return executable.getFileName().equalsIgnoreCase("codex.exe")?executable.getFullPathName().quoted():juce::String{};
    if(!script.existsAsFile()||!script.getFileName().equalsIgnoreCase("codex.js")||!executable.getFileName().equalsIgnoreCase("node.exe"))return {};
    return executable.getFullPathName().quoted()+" "+script.getFullPathName().quoted();
}

TuningProgram tuningProgram()
{
#if JUCE_WINDOWS
    const auto package=packagedCodex();
    if(package.existsAsFile())return TuningProgram::resolve(package,{});
    juce::StringArray roots;
    const auto home=juce::File::getSpecialLocation(juce::File::userHomeDirectory);
    if(home.isDirectory())for(const auto* suffix:{"AppData/Local/Programs/OpenAI/Codex/bin","AppData/Roaming/npm","AppData/Local/Programs/nodejs",".local/bin"})
        roots.add(home.getChildFile(suffix).getFullPathName());
    for(const auto hive:{HKEY_LOCAL_MACHINE,HKEY_CURRENT_USER})roots.add(registryValue(hive,L"SOFTWARE\\Node.js",L"InstallPath"));
    const auto programs=juce::File::getSpecialLocation(juce::File::globalApplicationsDirectory);
    if(programs.isDirectory())roots.add(programs.getChildFile("nodejs").getFullPathName());
    return TuningProgram::resolve({},roots);
#else
    return {};
#endif
}

juce::String localAiExecutablePath(const juce::String& provider)
{
#if JUCE_WINDOWS
    return locate(provider).getFullPathName();
#else
    juce::ignoreUnused(provider);return {};
#endif
}

LocalAiReply runLocalAiTurn(const juce::String& provider, const juce::String& id,
                            const juce::File& cwd, const juce::String& prompt,
                            const std::atomic_bool& cancel,const juce::String& model)
{
#if JUCE_WINDOWS
    if (cancel.load()) return {{}, {}, "Cancelled"};
    if (provider != "codex" && provider != "claude" && provider != "opencode" && provider != "dsh")
        return {{}, {}, "Unknown local CLI."};
    if (id.isNotEmpty() && !validId(provider, id)) return {{}, {}, "Invalid session ID."};
    if (!cwd.isDirectory() || prompt.trim().isEmpty() || prompt.getNumBytesAsUTF8() > 1024 * 1024)
        return {{}, {}, "Invalid working directory or prompt (1 MiB maximum)."};
    if(!validModel(model))return {{},{},"Invalid model identifier."};
    if(model.isNotEmpty()&&(provider=="dsh"||provider=="opencode")&&!model.containsChar('/'))return {{},{},"Expected provider/model."};
    const auto selected=locate(provider);
    if(!selected.existsAsFile())return {{},{},provider+": CLI or Node runtime not found."};
    const auto program=selected.hasFileExtension("exe")?selected:locate("node");
    if(!program.existsAsFile())return {{},{},"Node runtime not found."};
    String command = program.getFullPathName().quoted();
    if(selected!=program)command+=" "+selected.getFullPathName().quoted();
    const String modelOption=model.isEmpty()?String{}:" --model "+model.quoted();
    std::unique_ptr<juce::TemporaryFile> overlay;
    if (provider == "codex")
    {
        command += " exec --sandbox read-only --skip-git-repo-check --json"+modelOption;
        if (id.isNotEmpty()) command += " resume " + id;
        command += " -";
    }
    else if (provider == "claude")
    {
        command += " --print --output-format json --permission-mode manual"+modelOption;
        if (id.isNotEmpty()) command += " --resume " + id;
    }
    else if (provider == "opencode")
    {
        command += " run --format json"+modelOption;
        if (id.isNotEmpty()) command += " --session " + id;
    }
    else
    {
        command += " --profile headless";
        if(model.isNotEmpty())
        {
            // DSH 0.3 headless obtains its selection from agent-default-model,
            // not a --model flag. The one-shot layer replaces the whole config.
            const auto providerId=model.upToFirstOccurrenceOf("/",false,false);
            const auto modelId=model.fromFirstOccurrenceOf("/",false,false);
            if(!validModel(modelId)||modelId.isEmpty())return {{},{},"Expected provider/model."};
            overlay=std::make_unique<juce::TemporaryFile>(".yml");
            const auto patch="- id: agent-default-model\n  config:\n    provider: '"+providerId+"'\n    model: '"+modelId+"'\n";
            if(!overlay->getFile().replaceWithText(patch,false,false))return {{},{},"Cannot prepare temporary DSH selection."};
            command+=" --patch "+overlay->getFile().getFullPathName().quoted();
        }
        command += " --json --permission-mode read-only";
        if (id.isNotEmpty()) command += " --session-id " + id;
        command += " -";
    }
    std::wstring writableCommand(command.toWideCharPointer());
    const auto input = prompt.toStdString();
    Handle job, process, primary, childIn, childOut, childErr, inputPipe, outputPipe, errorPipe;
    SECURITY_ATTRIBUTES sa{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    if (!CreatePipe(&childIn.h, &inputPipe.h, &sa, 65536) || !CreatePipe(&outputPipe.h, &childOut.h, &sa, 65536)
        || !CreatePipe(&errorPipe.h, &childErr.h, &sa, 65536)
        || !SetHandleInformation(inputPipe.h, HANDLE_FLAG_INHERIT, 0)
        || !SetHandleInformation(outputPipe.h, HANDLE_FLAG_INHERIT, 0)
        || !SetHandleInformation(errorPipe.h, HANDLE_FLAG_INHERIT, 0)) return {{}, {}, "Cannot create CLI pipes."};
    job.h = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!job.h || !SetInformationJobObject(job.h, JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
        return {{}, {}, "Cannot create CLI process group."};
    HANDLE inherited[]{childIn.h, childOut.h, childErr.h};
    Attributes attributes;
    if (!attributes.init(inherited)) return {{}, {}, "Cannot isolate CLI handles."};
    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof(si);
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = childIn.h;
    si.StartupInfo.hStdOutput = childOut.h;
    si.StartupInfo.hStdError = childErr.h;
    si.lpAttributeList = attributes.list;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(program.getFullPathName().toWideCharPointer(), writableCommand.data(), nullptr, nullptr, TRUE,
                        CREATE_SUSPENDED | CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, nullptr,
                        cwd.getFullPathName().toWideCharPointer(), &si.StartupInfo, &pi))
        return {{}, {}, provider + ": CreateProcess failed (" + String(static_cast<int>(GetLastError())) + ")."};
    process.h = pi.hProcess; primary.h = pi.hThread;
    childIn.close(); childOut.close(); childErr.close();
    if (!AssignProcessToJobObject(job.h, process.h) || ResumeThread(primary.h) == DWORD(-1))
    {
        TerminateProcess(process.h, 1);
        return {{}, {}, "Cannot supervise CLI process tree."};
    }
    // Write concurrently: a large prompt must not block cancellation or stdout.
    bool sent = false;
    std::string output, diagnostic;
    String failure;
    std::thread writer([&]{
        DWORD written = 0;
        sent = WriteFile(inputPipe.h, input.data(), DWORD(input.size()), &written, nullptr) && written == input.size();
        inputPipe.close();
    });
    const auto start = GetTickCount64();
    DWORD status = 1;
    for (;;)
    {
        const auto wait = WaitForSingleObject(process.h, 15);
        if (cancel.load()) { failure = "Cancelled"; break; }
        if (GetTickCount64() - start > 30 * 60 * 1000) { failure = "CLI timeout."; break; }
        if (wait == WAIT_FAILED || !drain(outputPipe.h, output, 16 * 1024 * 1024, false)
            || !drain(errorPipe.h, diagnostic, 8192, true)) { failure = "CLI pipe error or output exceeded 16 MiB."; break; }
        if (wait == WAIT_OBJECT_0) { GetExitCodeProcess(process.h, &status); break; }
    }
    TerminateJobObject(job.h, 1);
    job.close();
    writer.join();
    if (failure.isNotEmpty()) return {{}, {}, failure};
    if (status || !sent)
    {
        const auto size = static_cast<int>(diagnostic.size());
        const auto why = size && juce::CharPointer_UTF8::isValidString(diagnostic.data(), size)
            ? String::fromUTF8(diagnostic.data(), size).trim().substring(0, 800) : String{};
        return {{}, {}, provider + " (exit " + String(static_cast<juce::int64>(status)) + "): "
            + (why.isNotEmpty() ? why : String("Check CLI authentication, permissions and session directory."))};
    }
    if (!juce::CharPointer_UTF8::isValidString(output.data(), static_cast<int>(output.size())))
        return {{}, {}, "CLI output is not UTF-8."};
    return parseTurn(provider, id, String::fromUTF8(output.data(), static_cast<int>(output.size())));
#else
    juce::ignoreUnused(provider, id, cwd, prompt, cancel, model);
    return {{}, {}, "Local AI CLI requires Windows."};
#endif
}
}
