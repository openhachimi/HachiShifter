#pragma once
#include <juce_core/juce_core.h>
#include <vector>
#include <set>
namespace hachi
{
// A favourite of an already-tuned fragment.
//
// The payload is the project codec's OWN bytes for a minimal snapshot that
// contains only the captured notes. Storing a hand-written field list would
// inevitably omit something (curve shapes, source clock, vibrato parameters,
// material binding, envelopes), and a lost field is exactly the "keep the audio
// but lose the tuning" failure this feature must not have. So there is no second
// schema here: capture uses ProjectModel::serializeState and apply uses
// ProjectModel::loadSerializedState, the same codec the project itself trusts.
//
// Metadata exists only for listing, naming and staleness checks; it is never the
// source of the tuning.
struct TuningFragment
{
    juce::String id, name;
    int noteCount = 0;
    double capturedSeconds = 0;      // project length of the captured span
    juce::StringArray sourceFiles;   // absolute recordings the fragment depends on
    juce::StringArray sourceAudios;  // stable material audio ids
    juce::String payloadBase64;      // project codec bytes, base64
    juce::String summary;            // short human description for the list
    juce::String kind="performance",storage="reference",tags;
    juce::StringArray sourceHashes;
};

// A separate user library, like the envelope presets: never stored inside an
// individual project, atomic replacement on write, and a library that fails to
// parse is never overwritten.
class TuningFragmentStore
{
public:
    explicit TuningFragmentStore(juce::File path) : file(std::move(path)) {}
    bool available() const { return file != juce::File{}; }

    static constexpr int currentVersion = 1;

    bool load(std::vector<TuningFragment>& out, juce::String& error) const
    {
        out.clear();
        if (!available() || !file.exists()) return true;
        juce::var root;
        const auto parsed = juce::JSON::parse(file.loadFileAsString(), root);
        const auto rows = root.getProperty("fragments", juce::var{});
        if (parsed.failed() || static_cast<int>(root.getProperty("version", 0)) != currentVersion
            || !rows.isArray())
            return fail(error, "收藏文件无法读取，未覆盖原文件。");
        std::set<juce::String> ids, names;
        for (const auto& row : *rows.getArray())
        {
            TuningFragment f;
            f.id = row.getProperty("id", "").toString();
            f.name = row.getProperty("name", "").toString();
            f.noteCount = static_cast<int>(row.getProperty("noteCount", 0));
            f.capturedSeconds = static_cast<double>(row.getProperty("capturedSeconds", 0.0));
            f.payloadBase64 = row.getProperty("payload", "").toString();
            f.summary = row.getProperty("summary", "").toString();
            f.kind=row.getProperty("kind","performance").toString();
            f.storage=row.getProperty("storage","reference").toString();
            f.tags=row.getProperty("tags","").toString();
            if(const auto hashes=row.getProperty("sourceHashes",{});hashes.isArray())
                for(const auto& h:*hashes.getArray())f.sourceHashes.add(h.toString());
            if (const auto files = row.getProperty("sourceFiles", {});files.isArray())
                for (const auto& v : *files.getArray()) f.sourceFiles.add(v.toString());
            if (const auto audios = row.getProperty("sourceAudios", {});audios.isArray())
                for (const auto& v : *audios.getArray()) f.sourceAudios.add(v.toString());
            if(!f.sourceHashes.isEmpty()&&f.sourceHashes.size()!=f.sourceFiles.size())return fail(error,"收藏文件校验信息不完整。");
            // A fragment without a decodable payload is corrupt, not empty.
            juce::MemoryBlock bytes;
            if (f.id.isEmpty() || f.name.trim().isEmpty() || f.name.length() > 64
                || f.noteCount < 1 || !decode(f.payloadBase64, bytes) || bytes.getSize() == 0)
                return fail(error, "收藏条目损坏，未覆盖原文件。");
            if (!ids.insert(f.id).second || !names.insert(f.name.toLowerCase()).second)
                return fail(error, "收藏文件存在重复条目，未覆盖原文件。");
            out.push_back(std::move(f));
        }
        return true;
    }

    // Store a captured fragment. `payload` must come from the project codec.
    bool add(const juce::String& requestedName, const juce::MemoryBlock& payload,
             int noteCount, double capturedSeconds, const juce::StringArray& sourceFiles,
             const juce::StringArray& sourceAudios, const juce::String& summary,
             TuningFragment& added, juce::String& error,const TuningFragment* metadata=nullptr) const
    {
        const auto name = requestedName.trim();
        if (name.isEmpty() || name.length() > 64) return fail(error, "名称不能为空，且最多 64 个字符。");
        if (noteCount < 1 || payload.getSize() == 0) return fail(error, "没有可收藏的调音内容。");
        juce::InterProcessLock lock(lockName());
        if (!lock.enter(500)) return fail(error, "收藏正在被其他窗口修改，请稍后重试。");
        const Unlock unlock { lock };
        std::vector<TuningFragment> rows;
        if (!load(rows, error)) return false;
        for (const auto& old : rows)
            if (old.name.equalsIgnoreCase(name)) return fail(error, "已有同名收藏，请使用其他名称。");
        added = {};
        if(metadata){added.kind=metadata->kind;added.storage=metadata->storage;added.tags=metadata->tags;added.sourceHashes=metadata->sourceHashes;}
        added.id = juce::Uuid().toString();
        added.name = name;
        added.noteCount = noteCount;
        added.capturedSeconds = capturedSeconds;
        added.sourceFiles = sourceFiles;
        added.sourceAudios = sourceAudios;
        added.summary = summary;
        added.payloadBase64 = encode(payload);
        rows.push_back(added);
        return write(rows, error);
    }

    bool rename(const juce::String& id, const juce::String& requestedName, juce::String& error) const
    {
        const auto name = requestedName.trim();
        if (name.isEmpty() || name.length() > 64) return fail(error, "名称不能为空，且最多 64 个字符。");
        juce::InterProcessLock lock(lockName());
        if (!lock.enter(500)) return fail(error, "收藏正在被其他窗口修改，请稍后重试。");
        const Unlock unlock { lock };
        std::vector<TuningFragment> rows;
        if (!load(rows, error)) return false;
        bool found = false;
        for (auto& row : rows)
        {
            if (row.id == id) { row.name = name; found = true; }
            else if (row.name.equalsIgnoreCase(name)) return fail(error, "已有同名收藏，请使用其他名称。");
        }
        if (!found) return fail(error, "找不到该收藏。");
        return write(rows, error);
    }

    bool remove(const juce::String& id, juce::String& error) const
    {
        juce::InterProcessLock lock(lockName());
        if (!lock.enter(500)) return fail(error, "收藏正在被其他窗口修改，请稍后重试。");
        const Unlock unlock { lock };
        std::vector<TuningFragment> rows;
        if (!load(rows, error)) return false;
        rows.erase(std::remove_if(rows.begin(), rows.end(),
            [&](const auto& f) { return f.id == id; }), rows.end());
        return write(rows, error);
    }

    // The exact project-codec bytes of a stored fragment (same decoder the
    // loader validates with). False if the payload is not valid base64.
    static bool payloadBytes(const TuningFragment& fragment, juce::MemoryBlock& bytes)
    { bytes.reset(); return decode(fragment.payloadBase64, bytes) && bytes.getSize() > 0; }

    // Recordings this fragment needs that are no longer present. Empty means the
    // fragment is fully resolvable right now.
    static juce::StringArray missingSources(const TuningFragment& fragment)
    {
        juce::StringArray missing;
        for (const auto& path : fragment.sourceFiles)
            if (path.isNotEmpty() && !juce::File(path).existsAsFile()) missing.add(path);
        return missing;
    }

private:
    struct Unlock { juce::InterProcessLock& lock; ~Unlock() { lock.exit(); } };
    static bool fail(juce::String& error, const char* message)
    { error = juce::String::fromUTF8(message); return false; }

    juce::String lockName() const
    { return "HachiTuningFragments-" + juce::String::toHexString(file.getFullPathName().hashCode64()); }

    static juce::String encode(const juce::MemoryBlock& block)
    { return juce::Base64::toBase64(block.getData(), block.getSize()); }
    static bool decode(const juce::String& text, juce::MemoryBlock& block)
    {
        if (text.isEmpty()) return false;
        juce::MemoryOutputStream stream(block, false);
        return juce::Base64::convertFromBase64(stream, text);
    }

    bool write(const std::vector<TuningFragment>& rows, juce::String& error) const
    {
        if (!available() || file.getParentDirectory().createDirectory().failed())
            return fail(error, "无法创建收藏目录。");
        juce::Array<juce::var> entries;
        for (const auto& f : rows)
        {
            auto* o = new juce::DynamicObject(); juce::var row(o);
            o->setProperty("id", f.id);
            o->setProperty("name", f.name);
            o->setProperty("noteCount", f.noteCount);
            o->setProperty("capturedSeconds", f.capturedSeconds);
            o->setProperty("payload", f.payloadBase64);
            o->setProperty("summary", f.summary);
            o->setProperty("kind",f.kind);o->setProperty("storage",f.storage);o->setProperty("tags",f.tags);
            juce::Array<juce::var> hashes;for(const auto& h:f.sourceHashes)hashes.add(h);o->setProperty("sourceHashes",hashes);
            juce::Array<juce::var> files, audios;
            for (const auto& s : f.sourceFiles) files.add(s);
            for (const auto& s : f.sourceAudios) audios.add(s);
            o->setProperty("sourceFiles", files);
            o->setProperty("sourceAudios", audios);
            entries.add(row);
        }
        auto* root = new juce::DynamicObject(); juce::var value(root);
        root->setProperty("version", currentVersion);
        root->setProperty("fragments", entries);
        juce::TemporaryFile temporary(file);
        if (!temporary.getFile().replaceWithText(juce::JSON::toString(value, false, 17))
            || !temporary.overwriteTargetFileWithTemporary())
            return fail(error, "收藏保存失败，请检查目录写入权限。");
        return true;
    }

    juce::File file;
};
}
