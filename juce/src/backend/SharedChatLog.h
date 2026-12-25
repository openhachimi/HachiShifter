#pragma once

#include <juce_core/juce_core.h>
#include <cstring>
#include <filesystem>

namespace hachi::backend
{
// The sidebar's public text only. This journal is independent of Codex's
// private storage and contains no tool events or conversation credentials.
class SharedChatLog final
{
public:
    static bool validId(const juce::String& id)
    {
        if (id.length() != 36) return false;
        for (int i = 0; i < 36; ++i)
        {
            const auto c = id[i];
            if (i == 8 || i == 13 || i == 18 || i == 23)
            {
                if (c != '-') return false;
            }
            else if (!(('0' <= c && c <= '9') || ('a' <= c && c <= 'f') || ('A' <= c && c <= 'F')))
                return false;
        }
        return true;
    }

    static bool append(const juce::String& id, const juce::String& role, const juce::String& text)
    {
        if (!validId(id) || (role != "user" && role != "assistant") || !text.containsNonWhitespaceChars()
            || text.getNumBytesAsUTF8() > maxBytes) return false;

        // Serialize read/trim/replace across all editor windows. A local
        // InterProcessLock releases its acquisition on every return path.
        juce::InterProcessLock lock("HachiShifter-AI-" + id.toLowerCase());
        if (!lock.enter(500)) return false;
        const auto file = journal(id, true);
        juce::StringArray lines;
        if (file == juce::File() || !load(file, lines, nullptr)) return false;

        juce::var entry(new juce::DynamicObject());
        auto* fields = entry.getDynamicObject();
        fields->setProperty("id", juce::Uuid().toDashedString());
        fields->setProperty("timestamp_ms", juce::Time::currentTimeMillis());
        fields->setProperty("role", role);
        fields->setProperty("text", text);
        lines.add(juce::JSON::toString(entry, true));
        size_t size = 0;
        int first = lines.size();
        while (first > 0 && first > lines.size() - maxEntries)
        {
            const auto bytes = lines[first - 1].getNumBytesAsUTF8() + 1;
            if (size + bytes > maxBytes) break;
            size += bytes;
            --first;
        }
        if (size == 0) return false;
        const auto data = lines.joinIntoString("\n", first) + "\n";
        juce::TemporaryFile staged(file);
        {
            juce::FileOutputStream stream(staged.getFile());
            if (stream.failedToOpen() || !stream.write(data.toRawUTF8(), size)) return false;
            stream.flush();
            if (stream.getStatus().failed() || stream.getPosition() != static_cast<juce::int64>(size)) return false;
        }
        return staged.overwriteTargetFileWithTemporary();
    }

    static juce::Array<juce::var> recent(const juce::String& id, int count)
    {
        if (!validId(id) || count <= 0) return {};
        const auto file = journal(id, false);
        juce::StringArray lines;
        juce::Array<juce::var> rows;
        if (file == juce::File() || !load(file, lines, &rows)) return {};
        if (rows.size() > count) rows.removeRange(0, rows.size() - count);
        return rows;
    }

private:
    static constexpr int maxEntries = 200;
    static constexpr size_t maxBytes = 8 * 1024 * 1024;

    static juce::File journal(const juce::String& id, bool create)
    {
        juce::File folder(juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory));
        if (folder.getFullPathName().isEmpty()) return {};
        for (const auto* component : { "HachiShifter", "AI", "shared" })
        {
            folder = folder.getChildFile(component);
            if (folder.isSymbolicLink() || (create && folder.createDirectory().failed()) || !folder.isDirectory()) return {};
        }
        const auto file = folder.getChildFile(id.toLowerCase() + ".jsonl");
        if (file.isSymbolicLink() || file.isDirectory()) return {};
        if (file.existsAsFile())
        {
            std::error_code error;
#if JUCE_WINDOWS
            const auto path = std::filesystem::path(file.getFullPathName().toWideCharPointer());
#else
            const auto path = std::filesystem::path(file.getFullPathName().toStdString());
#endif
            if (std::filesystem::hard_link_count(path, error) != 1 || error) return {};
        }
        return file;
    }

    // Validate before replacing an existing file. Readers open one stable
    // snapshot and allow concurrent atomic replacement by another window.
    static bool load(const juce::File& file, juce::StringArray& lines, juce::Array<juce::var>* rows)
    {
        if (!file.exists()) return true;
        juce::FileInputStream input(file);
        if (!input.openedOk()) return false;
        juce::MemoryBlock bytes;
        const auto length = input.readIntoMemoryBlock(bytes, static_cast<int>(maxBytes + 1));
        if (input.getStatus().failed() || length == 0 || length > maxBytes) return false;
        const auto* data = static_cast<const char*>(bytes.getData());
        if (std::memchr(data, 0, length) || !juce::CharPointer_UTF8::isValidString(data, static_cast<int>(length))) return false;
        lines = juce::StringArray::fromLines(juce::String::fromUTF8(data, static_cast<int>(length)));
        lines.removeEmptyStrings();
        if (lines.isEmpty() || lines.size() > maxEntries) return false;
        for (const auto& line : lines)
        {
            const auto record = juce::JSON::parse(line);
            const auto* obj = record.getDynamicObject();
            if (!obj || obj->getProperties().size() != 4 || !validId(record["id"].toString())
                || !(record["timestamp_ms"].isInt64() || record["timestamp_ms"].isInt())
                || !record["text"].isString() || !record["role"].isString()
                || (record["role"].toString() != "user" && record["role"].toString() != "assistant")) return false;
            if (rows) rows->add(record);
        }
        return true;
    }
};
}
