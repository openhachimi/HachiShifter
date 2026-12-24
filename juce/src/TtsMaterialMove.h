#pragma once
#include "OttoMaterialIO.h"
#include "ProjectModel.h"

namespace hachi
{
// Keep the original recordings until the HJPX referencing the new paths is on disk.
class TtsMaterialMove
{
public:
    static juce::File pendingFolder(const juce::File& settings,const juce::String& session)
    {
        if(settings==juce::File{}||session.length()!=32||!session.containsOnly("0123456789abcdef"))return {};
        return settings.getSiblingFile("tts-pending").getChildFile(session).getChildFile(juce::String::fromUTF8("无中生有"));
    }
    static juce::String lockName(const juce::File& folder)
    {
        return "HachiTtsSave-" + juce::String::toHexString(folder.getFullPathName().toLowerCase().hashCode64());
    }

    TtsMaterialMove(juce::File from, juce::File to) : source(std::move(from)), target(std::move(to)) {}

    bool prepare(juce::String& error)
    {
        if (target == source || target.isAChildOf(source) || source.isAChildOf(target)
            ||source.isSymbolicLink()||target.isSymbolicLink()||source.getParentDirectory().isSymbolicLink())
        {
            error = juce::String::fromUTF8("请选择暂存素材目录之外的位置保存工程。");
            return false;
        }
        if (!target.isDirectory())
        {
            const auto created = target.createDirectory();
            if (created.failed()) { error = created.getErrorMessage(); return false; }
            createdRoot = true;
        }
        const auto sourceManifest = source.getChildFile("otto.ini");
        for (const auto& item : source.findChildFiles(juce::File::findFilesAndDirectories, false))
        {
            if(item.isSymbolicLink()){error="Linked staging entries cannot be migrated.";return false;}
            if (item == sourceManifest) continue;
            const auto dest = target.getNonexistentChildFile(item.getFileNameWithoutExtension(),
                                                              item.getFileExtension(), false);
            files.emplace_back(item, dest);
            if (!copyOwned(item,dest))
            {
                error = juce::String::fromUTF8("无法复制暂存素材：") + item.getFullPathName();
                return false;
            }
        }
        if (!sourceManifest.existsAsFile()) return true;
        OttoMaterialIO::Document additions;
        const auto manifest = target.getChildFile("otto.ini");
        if (!OttoMaterialIO::loadDocument(sourceManifest, additions, error)
            || (manifest.exists() && !OttoMaterialIO::loadDocument(manifest, originalManifest, error)))
            return false;
        auto merged = originalManifest;
        if (merged.existed && additions.audio.empty()) return true;
        for (auto& entry : additions.audio)
        {
            auto file = relocate(source.getChildFile(entry.relativePath));
            entry.relativePath = file.getRelativePathFrom(target).replaceCharacter('\\', '/');
            merged.audio.push_back(std::move(entry));
        }
        if (!OttoMaterialIO::saveDocument(manifest, merged, error)) return false;
        writtenManifest = std::move(merged.fingerprint);
        return true;
    }

    void updateReferences(ClipData& clip) const
    {
        clip.sourceFile = relocate(clip.sourceFile);
        for (auto& part : clip.parts) updateReferences(part);
    }

    void updateReferences(TrackData& track) const
    {
        track.voicebankDirectory = relocate(track.voicebankDirectory);
        for (auto& clip : track.clips) updateReferences(clip);
    }

    void updateReferences(ProjectData& data) const
    {
        for (auto& track : data.tracks) updateReferences(track);
        auto state = juce::JSON::parse(data.materialBrowserState);
        if (auto* object = state.getDynamicObject())
        {
            for (const auto* key : {"folders", "hiddenFolders", "hiddenAudio"})
            {
                if (!object->hasProperty(key)) continue;
                juce::StringArray lines;
                lines.addLines(object->getProperty(key).toString());
                for (auto& line : lines)
                {
                    auto tab = line.indexOfChar('\t');
                    auto path = tab < 0 ? line : line.substring(0,tab);
                    if (!juce::File::isAbsolutePath(path)) continue;
                    const juce::File old(path), next = relocate(old);
                    if (old == next) continue;
                    path = next.getFullPathName();
                    if (juce::String(key) != "folders")
                    {
                        path = path.replaceCharacter('\\','/');
#if JUCE_WINDOWS
                        path = path.toLowerCase();
#endif
                    }
                    line = path + (tab < 0 ? juce::String{} : line.substring(tab));
                }
                // The destination may already be registered in this same project.
                if (juce::String(key) == "folders")
                {
                    bool hasTarget = false;
                    for (int i = 0; i < lines.size(); ++i)
                    {
                        const auto path = lines[i].upToFirstOccurrenceOf("\t", false, false);
                        if (juce::File::isAbsolutePath(path) && juce::File(path) == target)
                        {
                            if (hasTarget) lines.remove(i--);
                            hasTarget = true;
                        }
                    }
                }
                object->setProperty(key, lines.joinIntoString("\n"));
            }
            data.materialBrowserState = juce::JSON::toString(state, true);
        }
    }

    // A recovery snapshot or an in-flight reader can still own the staging
    // paths. Publication never recursively deletes the original recording.
    void commit(){committed=true;}

    ~TtsMaterialMove()
    {
        if (committed) return;
        if (!writtenManifest.isEmpty())
        {
            auto manifest = target.getChildFile("otto.ini");
            juce::MemoryBlock bytes;
            if (!manifest.loadFileAsData(bytes) || bytes != writtenManifest) return;
            if (originalManifest.existed)
            {
                juce::TemporaryFile restore(manifest);
                if (!restore.getFile().replaceWithData(originalManifest.fingerprint.getData(),
                                                       originalManifest.fingerprint.getSize())
                    || !restore.overwriteTargetFileWithTemporary()) return;
            }
            else if (!manifest.deleteFile()) return;
        }
        // Only undo our copies. A concurrent addition or modified file belongs
        // to its writer; do not recursively erase a directory on save failure.
        for(auto it=owned.rbegin();it!=owned.rend();++it){
            const auto& [old,dest]=*it;
            if(dest.isSymbolicLink()||!dest.isAChildOf(target))continue;
            if(dest.isDirectory()||dest.hasIdenticalContentTo(old))dest.deleteFile();
        }
        if (createdRoot) target.deleteFile();
    }

private:
    bool copyOwned(const juce::File& old,const juce::File& dest)
    {
        if(old.isSymbolicLink()||dest.exists()||dest.isSymbolicLink())return false;
        if(!old.isDirectory()){
            if(!old.copyFileTo(dest))return false;
            owned.emplace_back(old,dest);return dest.hasIdenticalContentTo(old);
        }
        if(dest.createDirectory().failed())return false;
        owned.emplace_back(old,dest);
        for(const auto& child:old.findChildFiles(juce::File::findFilesAndDirectories,false))
            if(!copyOwned(child,dest.getChildFile(child.getFileName())))return false;
        return true;
    }

    juce::File relocate(const juce::File& file) const
    {
        if (file == source) return target;
        if (file == juce::File{} || !file.isAChildOf(source)) return file;
        for (const auto& [old, next] : files)
        {
            if (file == old) return next;
            if (file.isAChildOf(old)) return next.getChildFile(file.getRelativePathFrom(old));
        }
        // A workbench can deliver another take while the save worker runs.
        // Only publish references to entries that this transaction copied.
        // A guessed destination can point at an unrelated same-named take.
        return file;
    }

    juce::File source, target;
    std::vector<std::pair<juce::File, juce::File>> files;
    std::vector<std::pair<juce::File,juce::File>> owned;
    OttoMaterialIO::Document originalManifest;
    juce::MemoryBlock writtenManifest;
    bool createdRoot = false, committed = false;
};
}
