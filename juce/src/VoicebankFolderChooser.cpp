#include "VoicebankFolderChooser.h"
#if JUCE_WINDOWS
 #include <windows.h>
 #include <shobjidl.h>
#endif

namespace hachi::VoicebankFolderChooser
{
static constexpr auto historyKey = "files.voicebankBrowserDirectory";

juce::File initialDirectory(const juce::PropertySet& settings, const juce::File& fallback)
{
    const auto path = settings.getValue(historyKey);
    if (juce::File::isAbsolutePath(path))
    {
        const juce::File previous(path);
        if (previous.isDirectory()) return previous;
    }
    if (fallback.isDirectory()) return fallback;
    return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
}

void rememberChoice(juce::PropertySet& settings, const juce::File& bank)
{
    if (bank.isDirectory())
        settings.setValue(historyKey, bank.getParentDirectory().getFullPathName());
}

#if JUCE_WINDOWS
static juce::File chooseNativeFolder(juce::Component& owner, const juce::String& title,
                                     const juce::File& initial)
{
    // Give the Windows common dialog its own last-folder history, including on Cancel.
    static constexpr GUID clientId { 0x79c93069, 0x73fc, 0x4d36, {0xa3,0x84,0xa8,0x2c,0x44,0xe4,0x60,0x94} };
    IFileOpenDialog* dialog = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&dialog)))) return {};
    const juce::ScopeGuard releaseDialog([&]{ dialog->Release(); });
    FILEOPENDIALOGOPTIONS flags {};
    if (FAILED(dialog->SetClientGuid(clientId)) || FAILED(dialog->GetOptions(&flags))
        || FAILED(dialog->SetOptions(flags | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR))
        || FAILED(dialog->SetTitle(title.toWideCharPointer()))) return {};

    IShellItem* folder = nullptr;
    if (SUCCEEDED(SHCreateItemFromParsingName(initial.getFullPathName().toWideCharPointer(),
                                              nullptr, IID_PPV_ARGS(&folder))))
    {
        dialog->SetFolder(folder);
        folder->Release();
    }
    auto* peer = owner.getPeer();
    const auto hwnd = peer ? static_cast<HWND>(peer->getNativeHandle()) : nullptr;
    if (FAILED(dialog->Show(hwnd))) return {};
    IShellItem* item = nullptr;
    if (FAILED(dialog->GetResult(&item))) return {};
    const juce::ScopeGuard releaseItem([&]{ item->Release(); });
    PWSTR path = nullptr;
    if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) return {};
    const juce::ScopeGuard releasePath([&]{ CoTaskMemFree(path); });
    return juce::File(juce::String(path));
}
#endif

void open(juce::Component& owner, std::unique_ptr<juce::FileChooser>& chooser,
          juce::PropertiesFile& settings, const juce::String& title, const juce::File& fallback,
          std::function<void(const juce::File&)> selected)
{
    const auto initial = initialDirectory(settings, fallback);
    const auto accepted = [safe=juce::Component::SafePointer<juce::Component>(&owner),
                           &settings, selected=std::move(selected)](const juce::File& bank)
    {
        if (safe == nullptr || !bank.isDirectory()) return;
        rememberChoice(settings, bank);
        selected(bank);
    };
   #if JUCE_WINDOWS
    juce::ignoreUnused(chooser);
    accepted(chooseNativeFolder(owner, title, initial));
   #else
    chooser = std::make_unique<juce::FileChooser>(title, initial, juce::String(), false);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                         [accepted](const juce::FileChooser& dialog) { accepted(dialog.getResult()); });
   #endif
}
}
