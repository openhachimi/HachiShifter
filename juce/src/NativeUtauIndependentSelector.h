#pragma once
// Independent metadata-only port of MyRomajiPhonemizer SHA c5b26c625f01fb939db08ea4248128eb5cc3f16b1268f30788dafa78251976a7.
// C++17, std-only. No host DLLs, renderer, models, audio decoding, or configuration writes.
// Exact verified scope: frozen TT11,174 BPM/480 ticks, original 14600-row OTO,
// empty per-note attributes/default subbank, monophonic non-extender notes.
// Strings are UTF-8. Supply NFC+invariant-lower callback for general Unicode inputs;
// default ASCII lower is exact for this score's Latin romaji and U+30FB.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <fstream>
#include <limits>
#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include "NativeUtauIndependentTables.h"
namespace native_utau_independent {
struct Query {
    std::string label;
    int tone=60;
    int positionTicks=0;
    int durationTicks=480;
    std::string phoneticHint;
    std::map<int,std::string> voiceColors;
};
struct Oto {
    std::string alias,file;
    double offset=0,consonant=0,cutoff=0,preutter=0,overlap=0;
    std::vector<std::string> colors={""};
    int sourceOrder=-1,otoLine=-1;
    double sourcePms() const {return offset+preutter;}
    double sourceFixedEndMs() const {return offset+consonant;}
    std::optional<double> sourceSegmentEndMs() const {
        return cutoff<0?std::optional<double>(offset-cutoff):std::nullopt;
    }
};
struct Emission {
    std::string alias;
    int positionTicks=0; // absolute for selectSequence, relative for process
    std::optional<Oto> oto; // FIRST original row for emitted alias, not internal winner
    std::optional<Oto> rawWinner; // internal FindBest winner may be a later duplicate
};
struct Result {
    std::vector<Emission> phonemes;
    const Emission* main() const {return phonemes.empty()?nullptr:&phonemes[0];}
    // For this score phonemes[1..] are outgoing VC for current -> next, not incoming.
};
struct ParsedAlias {std::string base,pitch;int durationMs=0;};
inline std::string trim(std::string s) {
    const auto first=s.find_first_not_of(" \r\n\t");if(first==std::string::npos)return {};
    return s.substr(first,s.find_last_not_of(" \r\n\t")-first+1);
}
inline std::string asciiLower(std::string s) {for(auto& c:s)if(c>='A'&&c<='Z')c=char(c-'A'+'a');return s;}
inline int roundTiesEven(double x) {
    if(!std::isfinite(x))return 0;
    x=std::clamp(x,double(std::numeric_limits<int>::min()),double(std::numeric_limits<int>::max()));
    const double f=std::floor(x),d=x-f;
    return int(d<0.5?f:d>0.5?f+1:(std::fmod(f,2.0)==0.0?f:f+1));
}
inline std::optional<ParsedAlias> parseAlias(const std::string& s) {
    auto last=s.rfind('_');if(last==std::string::npos||last==0||last+1>=s.size())return {};
    auto prev=s.rfind('_',last-1);if(prev==std::string::npos)return {};
    try {const auto num=trim(s.substr(last+1));std::size_t count=0;int duration=std::stoi(num,&count);if(count!=num.size())return {};return ParsedAlias{s.substr(0,prev),s.substr(prev+1,last-prev-1),duration};}catch(...){return {};}
}
inline int pitchToMidi(const std::string& s) {
    static const std::vector<std::string> names={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
    std::size_t i=0;while(i<s.size()&&((s[i]>='A'&&s[i]<='Z')||(s[i]>='a'&&s[i]<='z')||s[i]=='#'))++i;
    try {std::size_t count=0;int octave=std::stoi(s.substr(i),&count);if(count!=s.size()-i)return -1;auto n=std::find(names.begin(),names.end(),s.substr(0,i));return n==names.end()?-1:int(n-names.begin())+(octave+1)*12;}catch(...){return -1;}
}
inline std::string noteName(int midi) {
    static const char* names[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
    if(midi<0)throw std::runtime_error("Negative MIDI unsupported");
    return std::string(names[midi%12])+std::to_string(midi/12-1);
}
inline Query queryFromLabel(Query q) {
    // Installed UNote removes bracket hints and trims, last bracket hint wins.
    std::string label;std::size_t at=0;
    while(at<q.label.size()) {auto a=q.label.find('[',at);if(a==std::string::npos){label+=q.label.substr(at);break;}auto b=q.label.find(']',a+1);if(b==std::string::npos){label+=q.label.substr(at);break;}label+=q.label.substr(at,a-at);q.phoneticHint=trim(q.label.substr(a+1,b-a-1));at=b+1;}
    q.label=trim(label);return q;
}
// Input OTO stream is UTF-8. Preserve order/duplicates; bankRoot uses caller's
// canonical separator and default-subbank policy. This parser does not infer
// prefix.map/character.yaml or silently filter missing WAVs; pass host-qualified
// rows to Selector when using a different bank.
inline std::vector<Oto> readOriginalOto(std::istream& input,const std::string& bankRoot) {
    std::vector<Oto> rows;std::string line;int lineNo=0;
    while(std::getline(input,line)){++lineNo;if(lineNo==1&&line.size()>=3&&line.substr(0,3)=="\xEF\xBB\xBF")line.erase(0,3);if(!line.empty()&&line.back()=='\r')line.pop_back();if(trim(line).empty())continue;auto eq=line.find('=');if(eq==std::string::npos)throw std::runtime_error("Malformed OTO line");std::vector<std::string> cols;std::stringstream ss(line.substr(eq+1));std::string col;while(std::getline(ss,col,','))cols.push_back(col);if(cols.size()!=6)throw std::runtime_error("Unsupported OTO columns");Oto o;o.alias=cols[0];o.file=bankRoot;if(!o.file.empty()&&o.file.back()!='/'&&o.file.back()!='\\')o.file+='/';o.file+=line.substr(0,eq);o.offset=std::stod(cols[1]);o.consonant=std::stod(cols[2]);o.cutoff=std::stod(cols[3]);o.preutter=std::stod(cols[4]);o.overlap=std::stod(cols[5]);o.sourceOrder=int(rows.size());o.otoLine=lineNo;rows.push_back(std::move(o));}
    return rows;
}
class Selector {
public:
    using MsToTick=std::function<int(double)>;
    using Normalize=std::function<std::string(std::string)>;
    Selector(std::vector<Oto> rows,MsToTick convert,Normalize normalize=asciiLower)
        : otos(std::move(rows)),msToTick(std::move(convert)),normal(std::move(normalize)) {
        for(std::size_t i=0;i<otos.size();++i){const auto parsed=parseAlias(otos[i].alias);index[parsed?parsed->base:otos[i].alias].push_back(i);first.emplace(otos[i].alias,i);}
    }
    const Oto* firstOto(const std::string& alias) const {auto i=first.find(alias);return i==first.end()?nullptr:&otos[i->second];}
    const Oto* findBest(const std::vector<std::string>& aliases,const Query& note,int phonemeIndex,int targetDurationTicks,const std::optional<std::string>& targetPitch={}) const {
        const auto colorIt=note.voiceColors.find(phonemeIndex);const std::string color=colorIt==note.voiceColors.end()?"":colorIt->second;
        const std::string pitch=targetPitch.value_or(noteName(note.tone));
        for(const auto& alias:aliases) {auto bucket=index.find(alias);if(bucket==index.end())continue;const Oto* winner=nullptr;bool bestMismatch=true;double bestScore=0;
            for(const auto oi:bucket->second){const auto& o=otos[oi];int pd=std::numeric_limits<int>::max();double dd=std::numeric_limits<double>::max();auto p=parseAlias(o.alias);
                if(p){const int a=pitchToMidi(p->pitch),b=pitchToMidi(pitch);if(a>=0&&b>=0)pd=std::abs(a-b);const int delta=msToTick(p->durationMs)-targetDurationTicks;const double denom=double(msToTick(30));dd=delta>=0?double(delta)/denom:(double(-delta)/denom)*3.0;}
                const double score=double(pd)*1.0+dd;const bool mismatch=std::find(o.colors.begin(),o.colors.end(),color)==o.colors.end();
                if(winner==nullptr||mismatch<bestMismatch||(mismatch==bestMismatch&&score<bestScore)){winner=&o;bestMismatch=mismatch;bestScore=score;}
            }return winner; // stable source-order tie, first existing BASE bucket
        }return nullptr;
    }
    bool sentenceStart(const Query* previous) const {
        if(previous==nullptr)return true;const auto p=normal(previous->phoneticHint.empty()?previous->label:previous->phoneticHint);return contains(tables::sentenceStartIgnoringPhonemes,p);
    }
    Result process(const Query& note,const Query* prevNeighbour,const Query* nextNeighbour) const {
        const bool hint=!note.phoneticHint.empty();std::string phonetic=normal(hint?note.phoneticHint:note.label);bool endingR=false;
        if(endsWith(phonetic," r")){endingR=true;phonetic=trim(phonetic.substr(0,phonetic.size()-2));}
        const std::string base=mapped(tables::lyricAliasMap,phonetic);bool found=false;std::string main;const Oto* mainWinner=nullptr;
        auto tryMain=[&](const std::vector<std::string>& candidates,int dur,const std::optional<std::string>& pitch=std::nullopt){auto o=findBest(candidates,note,0,dur,pitch);if(o){main=o->alias;found=true;mainWinner=o;}return o;};
        auto variants=[&](const std::string& preferred,const std::string& fallback){return endingR?std::vector<std::string>{preferred+" R",preferred,fallback+" R",fallback}:std::vector<std::string>{preferred,fallback};};
        if(base=="br"||base=="\xE3\x83\xBB"){auto oto=findBest({base},note,0,note.durationTicks);return resolved({{oto?oto->alias:base,0}},{oto});}
        if(hint&&phonetic.find('_')!=std::string::npos){auto p=parseAlias(phonetic);if(p){if(!tryMain({p->base},msToTick(p->durationMs),p->pitch)){main=phonetic;found=true;}}else tryMain({phonetic},note.durationTicks);}
        else if(hint)tryMain({phonetic},note.durationTicks);
        else if(sentenceStart(prevNeighbour))tryMain(variants("-"+base,base),note.durationTicks);
        else if(contains(tables::plainVowels,phonetic)||contains(tables::nonVowels,phonetic)){
            const std::string before=mapped(tables::lyricAliasMap,normal(prevNeighbour->phoneticHint.empty()?prevNeighbour->label:prevNeighbour->phoneticHint));const auto v=tables::vowelLookup.find(before);if(v!=tables::vowelLookup.end())tryMain(variants(v->second+" "+base,base),note.durationTicks);
        }else{tryMain(endingR?std::vector<std::string>{base+" R",base}:std::vector<std::string>{base},note.durationTicks);const auto v=tables::vowelLookup.find(phonetic);if(!found&&v!=tables::vowelLookup.end()){const auto vowel=mapped(tables::lyricAliasMap,v->second);tryMain(endingR?std::vector<std::string>{vowel+" R",vowel}:std::vector<std::string>{vowel},note.durationTicks);}}
        if(!found){const auto raw=firstOto(base);main=raw?raw->alias:base+(endingR?" R":"");mainWinner=raw;}
        const std::vector<std::pair<std::string,int>> only={{main,0}};
        if(nextNeighbour==nullptr||!nextNeighbour->phoneticHint.empty())return resolved(only,{mainWinner});
        std::string nextLyric=normal(nextNeighbour->label);if(endsWith(nextLyric," r"))nextLyric=trim(nextLyric.substr(0,nextLyric.size()-2));
        if(contains(tables::plainVowels,nextLyric)||nextLyric=="br"||nextLyric=="\xE3\x83\xBB")return resolved(only,{mainWinner});
        auto v=tables::vowelLookup.find(phonetic),c=tables::consonantLookup.find(nextLyric);if(v==tables::vowelLookup.end()||c==tables::consonantLookup.end())return resolved(only,{mainWinner});
        auto nextOto=findBest({nextLyric},*nextNeighbour,0,nextNeighbour->durationTicks);if(nextOto==nullptr)return resolved(only,{mainWinner});
        const int pre=msToTick(nextOto->overlap<0?nextOto->preutter-nextOto->overlap:nextOto->preutter);
        std::vector<std::string> candidates={v->second+" "+c->second};auto sub=tables::substituteLookup.find(c->second);if(sub!=tables::substituteLookup.end())candidates.push_back(v->second+" "+sub->second);
        const int delta=nextNeighbour->positionTicks-note.positionTicks;const int length=std::min(pre,std::max(30,delta/2));auto vc=findBest(candidates,note,1,pre);
        if(vc)return resolved({{main,0},{vc->alias,delta-length}},{mainWinner,vc});
        auto vo=findBest({v->second},note,1,pre),co=findBest({"-"+c->second,c->second},note,1,pre);
        return resolved({{main,0},{vo?vo->alias:v->second,delta-length},{co?co->alias:c->second,delta-std::min(length,60)}},{mainWinner,vo,co});
    }
    std::vector<Result> selectSequence(std::vector<Query> notes) const {
        // Exact installed reverse traversal + next-phoneme shortening, single-note
        // groups. Explicitly reject unsupported overlap/extender input instead of
        // silently feeding different groups than the host.
        for(std::size_t i=0;i<notes.size();++i){notes[i]=queryFromLabel(notes[i]);if(notes[i].durationTicks<10)notes[i].durationTicks=10;if(!notes[i].label.empty()&&notes[i].label[0]=='+')throw std::runtime_error("Extender requires host-equivalent groups");if(i&&notes[i-1].positionTicks+notes[i-1].durationTicks>notes[i].positionTicks)throw std::runtime_error("Overlapping notes require host exclusion policy");}
        std::vector<Result> result(notes.size());
        for(int i=int(notes.size())-1;i>=0;--i){auto& n=notes[std::size_t(i)];const auto previous=i>0?&notes[std::size_t(i-1)]:nullptr;const auto next=i+1<int(notes.size())?&notes[std::size_t(i+1)]:nullptr;const bool prevAdj=previous&&previous->positionTicks+previous->durationTicks>=n.positionTicks;const bool nextAdj=next&&n.positionTicks+n.durationTicks>=next->positionTicks;
            if(next&&!result[std::size_t(i+1)].phonemes.empty()){const int end=n.positionTicks+n.durationTicks;n.durationTicks+=std::min(0,result[std::size_t(i+1)].phonemes[0].positionTicks-end);}
            result[std::size_t(i)]=process(n,prevAdj?previous:nullptr,nextAdj?next:nullptr);for(auto& p:result[std::size_t(i)].phonemes)p.positionTicks+=n.positionTicks;
        }return result;
    }
private:
    std::vector<Oto> otos;MsToTick msToTick;Normalize normal;
    std::map<std::string,std::vector<std::size_t>> index;
    std::map<std::string,std::size_t> first;
    static bool endsWith(const std::string& s,const std::string& suffix){return s.size()>=suffix.size()&&s.compare(s.size()-suffix.size(),suffix.size(),suffix)==0;}
    static bool contains(const std::vector<std::string>& list,const std::string& value){return std::find(list.begin(),list.end(),value)!=list.end();}
    static std::string mapped(const std::map<std::string,std::string>& m,const std::string& s){auto i=m.find(s);return i==m.end()?s:i->second;}
    Result resolved(const std::vector<std::pair<std::string,int>>& phones,const std::vector<const Oto*>& winners={}) const {Result r;for(std::size_t i=0;i<phones.size();++i){const auto& p=phones[i];Emission e;e.alias=p.first;e.positionTicks=p.second;const auto o=firstOto(e.alias);if(o)e.oto=*o;if(i<winners.size()&&winners[i])e.rawWinner=*winners[i];r.phonemes.push_back(std::move(e));}return r;}
};
} // namespace native_utau_independent
