#pragma once

#include <juce_core/juce_core.h>
#include <optional>
#include <string>
#include <vector>

// Offline pronunciation data for DiffSinger. Reads the same resources the
// former Python bridge used (pypinyin, CMUdict, g2p-en); no interpreter needed.
namespace hachi::backend::dsLexicon
{
// The folder holding cmudict.dict, checkpoint20.npz and pypinyin/*.json.
void setDataFolder(const juce::File& folder);

// One reading per Han character, words segmented by longest phrase match.
[[nodiscard]] std::vector<std::string> pinyin(const std::string& han);

// Remove tone marks and digits: "lǜ", "lü4" and "lv4" all become "lv".
[[nodiscard]] std::string plainPinyin(const std::string& text);

[[nodiscard]] std::optional<std::vector<std::string>> englishWord(const std::string& word);
[[nodiscard]] std::vector<std::string> predictEnglish(const std::string& word);

[[nodiscard]] std::u32string toUtf32(const std::string& text);
[[nodiscard]] std::string toUtf8(const std::u32string& text);
[[nodiscard]] std::string normaliseNfkc(const std::string& text);
[[nodiscard]] bool isHan(const std::string& text);
}
