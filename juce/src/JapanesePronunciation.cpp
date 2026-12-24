#include "JapanesePronunciation.h"
#include <utility>
#if JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <ole2.h>
#include <msime.h>
#endif

namespace hachi
{
namespace
{
using juce::String;
String hiragana(const String& value)
{
    String result;
    for (auto c : value) result += String::charToString(c >= 0x30a1 && c <= 0x30f6 ? c - 0x60 : c);
    return result;
}
// Extracted from NativeAutoMaterialIndex::readingAlias; do not maintain another map.
const std::pair<const char*, const char*> kana[]{
    {"あ","a"},{"い","i"},{"う","u"},{"え","e"},{"お","o"},
    {"か","ka"},{"き","ki"},{"く","ku"},{"け","ke"},{"こ","ko"},
    {"が","ga"},{"ぎ","gi"},{"ぐ","gu"},{"げ","ge"},{"ご","go"},
    {"さ","sa"},{"し","shi"},{"す","su"},{"せ","se"},{"そ","so"},
    {"ざ","za"},{"じ","ji"},{"ず","zu"},{"ぜ","ze"},{"ぞ","zo"},
    {"た","ta"},{"ち","chi"},{"つ","tsu"},{"て","te"},{"と","to"},
    {"だ","da"},{"ぢ","ji"},{"づ","zu"},{"で","de"},{"ど","do"},
    {"な","na"},{"に","ni"},{"ぬ","nu"},{"ね","ne"},{"の","no"},
    {"は","ha"},{"ひ","hi"},{"ふ","fu"},{"へ","he"},{"ほ","ho"},
    {"ば","ba"},{"び","bi"},{"ぶ","bu"},{"べ","be"},{"ぼ","bo"},
    {"ぱ","pa"},{"ぴ","pi"},{"ぷ","pu"},{"ぺ","pe"},{"ぽ","po"},
    {"ま","ma"},{"み","mi"},{"む","mu"},{"め","me"},{"も","mo"},
    {"や","ya"},{"ゆ","yu"},{"よ","yo"},
    {"ら","ra"},{"り","ri"},{"る","ru"},{"れ","re"},{"ろ","ro"},
    {"わ","wa"},{"を","wo"},{"ん","n"},{"っ","cl"},
    {"きゃ","kya"},{"きゅ","kyu"},{"きょ","kyo"},{"ぎゃ","gya"},{"ぎゅ","gyu"},{"ぎょ","gyo"},
    {"しゃ","sha"},{"しゅ","shu"},{"しぇ","she"},{"しょ","sho"},
    {"じゃ","ja"},{"じゅ","ju"},{"じぇ","je"},{"じょ","jo"},
    {"ちゃ","cha"},{"ちゅ","chu"},{"ちぇ","che"},{"ちょ","cho"},
    {"にゃ","nya"},{"にゅ","nyu"},{"にょ","nyo"},{"ひゃ","hya"},{"ひゅ","hyu"},{"ひょ","hyo"},
    {"びゃ","bya"},{"びゅ","byu"},{"びょ","byo"},{"ぴゃ","pya"},{"ぴゅ","pyu"},{"ぴょ","pyo"},
    {"みゃ","mya"},{"みゅ","myu"},{"みょ","myo"},{"りゃ","rya"},{"りゅ","ryu"},{"りょ","ryo"},
    {"ふぁ","fa"},{"ふぃ","fi"},{"ふぇ","fe"},{"ふぉ","fo"},{"てぃ","ti"},{"でぃ","di"},
    {"つぁ","tsa"},{"つぃ","tsi"},{"つぇ","tse"},{"つぉ","tso"},{"うぃ","wi"},{"うぇ","we"},{"うぉ","wo"}
};
String mora(const String& value)
{
    for (const auto& [k, r] : kana) if (value == String::fromUTF8(k)) return r;
    return {};
}
bool isKana(juce::juce_wchar c) { return (c >= 0x3041 && c <= 0x30ff) || (c >= 0xff66 && c <= 0xff9f); }
bool isHan(juce::juce_wchar c)
{
    return (c >= 0x3400 && c <= 0x9fff) || (c >= 0xf900 && c <= 0xfaff)
        || (c >= 0x20000 && c <= 0x323af) || c == 0x3005 || c == 0x3007;
}
bool asciiWord(juce::juce_wchar c)
{ return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'); }
String systemReading(const String& input, String& diagnostic)
{
#if JUCE_WINDOWS && defined(__MSIME_H__)
    // SDK IFELanguage ABI, not a private IME vtable. COM apartment belongs to
    // this call only when CoInitializeEx succeeds; an existing apartment is kept.
    const auto init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    struct Apartment { HRESULT hr; ~Apartment() { if (SUCCEEDED(hr)) CoUninitialize(); } } apartment{init};
    if (FAILED(init) && init != RPC_E_CHANGED_MODE) { diagnostic = "jp.pronunciation.providerUnavailable"; return {}; }
    CLSID clsid{};
    const GUID languageId{0x019f7152, 0xe6db, 0x11d0, {0x83, 0xc3, 0x00, 0xc0, 0x4f, 0xdd, 0xb8, 0x2e}};
    IFELanguage* language = nullptr;
    if (FAILED(CLSIDFromProgID(L"MSIME.Japan", &clsid))
        || FAILED(CoCreateInstance(clsid, nullptr, CLSCTX_INPROC_SERVER, languageId, reinterpret_cast<void**>(&language)))
        || language == nullptr)
    { diagnostic = "jp.pronunciation.providerUnavailable"; return {}; }
    struct Language { IFELanguage* value; bool opened = false; ~Language() { if (opened) value->Close(); value->Release(); } } owner{language};
    if (FAILED(language->Open())) { diagnostic = "jp.pronunciation.providerUnavailable"; return {}; }
    owner.opened = true;
    auto source = SysAllocString(input.toWideCharPointer());
    if (source == nullptr) { diagnostic = "jp.pronunciation.providerFailed"; return {}; }
    BSTR converted = nullptr;
    const auto hr = language->GetPhonetic(source, 1, static_cast<LONG>(SysStringLen(source)), &converted);
    const auto result = SUCCEEDED(hr) && converted != nullptr ? String(converted) : String{};
    SysFreeString(converted); SysFreeString(source);
    if (result.isEmpty()) diagnostic = "jp.pronunciation.providerFailed";
    return result;
#else
    juce::ignoreUnused(input);
    diagnostic = "jp.pronunciation.providerUnavailable";
    return {};
#endif
}
}

juce::String kanaMoraToRomaji(juce::String value)
{
    value = value.trim();
    const auto converted = mora(hiragana(value));
    return converted.isNotEmpty() ? converted : value;
}

JapanesePronunciationResult convertJapanesePronunciation(const juce::String& input, JapanesePronunciationMode mode)
{
    JapanesePronunciationResult result;
    result.input = result.reading = result.output = input;
    result.provider = "offline-kana";
    const auto fail = [&](const char* key)
    { result.status = JapanesePronunciationResult::Status::unsupported; result.output = input; result.diagnostic = key; result.moraCount = 0; return result; };
    if (input.length() > 1024) return fail("jp.pronunciation.tooLong");
    bool han = false;
    for (auto c : input) han = han || isHan(c);
    if (han)
    {
        if (mode == JapanesePronunciationMode::kanaOnly) return fail("jp.pronunciation.needsReading");
        result.provider = "MSIME.Japan/IFELanguage.GetPhonetic";
        result.reading = systemReading(input, result.diagnostic);
        if (result.reading.isEmpty())
        { result.reading = input; result.status = JapanesePronunciationResult::Status::unsupported; return result; }
    }
    const auto hira = hiragana(result.reading);
    String output, previous;
    bool previousMora = false;
    for (int i = 0; i < hira.length();)
    {
        const auto c = hira[i];
        if (isHan(c)) return fail("jp.pronunciation.providerFailed");
        if (!isKana(c))
        {
            if (previousMora && asciiWord(c)) output += " ";
            output += String::charToString(c); previousMora = false; previous.clear(); ++i; continue;
        }
        String token;
        int consumed = 1;
        if (c == 0x30fc)
        {
            if (previous.isEmpty() || !String("aeiou").containsChar(previous.getLastCharacter()))
                return fail("jp.pronunciation.unsupportedKana");
            token = String::charToString(previous.getLastCharacter());
        }
        else
        {
            if (i + 1 < hira.length()) token = mora(hira.substring(i, i + 2));
            if (token.isNotEmpty()) consumed = 2;
            else token = mora(hira.substring(i, i + 1));
            if (token.isEmpty()) return fail("jp.pronunciation.unsupportedKana");
        }
        if (previousMora || (output.isNotEmpty() && asciiWord(output.getLastCharacter()))) output += " ";
        output += token; previous = token; previousMora = true; i += consumed; ++result.moraCount;
    }
    result.output = output;
    result.status = output == input ? JapanesePronunciationResult::Status::unchanged : JapanesePronunciationResult::Status::converted;
    return result;
}
}
