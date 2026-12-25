#include "NativeAnalysisCache.h"
#include <juce_cryptography/juce_cryptography.h>
#include <list>
#include <map>
#include <mutex>
#include <algorithm>
namespace hachi::acache {
namespace {
thread_local int bypass=0;
thread_local int refresh=0;
constexpr size_t memoryBudget=128u*1024*1024;
constexpr juce::int64 diskBudget=2LL*1024*1024*1024;
struct Store {
    std::mutex mutex;
    std::list<std::pair<std::string,std::shared_ptr<const Block>>> hot;
    std::map<std::string,Stats> counters;
    size_t bytes=0;juce::int64 pending=0;
};
Store& store(){static Store s;return s;}
std::string family(const std::string& name){return name.substr(0,name.find('_'));}
juce::File root(){
    const auto path=juce::SystemStats::getEnvironmentVariable("HACHISHIFTER_ANALYSIS_CACHE",{});
    if(path=="off"||path=="0")return {};
    if(path.isNotEmpty())return juce::File::isAbsolutePath(path)?juce::File(path):juce::File{};
    auto base=juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
    const auto local=juce::SystemStats::getEnvironmentVariable("LOCALAPPDATA",{});
    if(juce::File::isAbsolutePath(local))base=juce::File(local);
    return base.getChildFile("HachiShifter/cache/analysis-v1");
}
void remember(const std::string& name,std::shared_ptr<const Block> data){
    auto& s=store();std::scoped_lock lock(s.mutex);
    for(auto i=s.hot.begin();i!=s.hot.end();++i)if(i->first==name){s.bytes-=i->second->size();s.hot.erase(i);break;}
    while(!s.hot.empty()&&(s.bytes+data->size()>memoryBudget||s.hot.size()>=1024)){s.bytes-=s.hot.back().second->size();s.hot.pop_back();}
    s.hot.emplace_front(name,data);s.bytes+=data->size();
}
auto entriesIn(const juce::File& dir){
    // Only private entries with the complete generated filename participate.
    auto files=dir.findChildFiles(juce::File::findFiles,false,"*.hsa");
    files.removeIf([](auto f){const auto tag=f.getFileNameWithoutExtension();const auto head=tag.upToFirstOccurrenceOf("_",false,false);
        return head.isEmpty()||head.length()>32||!head.containsOnly("abcdefghijklmnopqrstuvwxyz0123456789-")||tag.length()!=head.length()+65||!tag.getLastCharacters(64).containsOnly("0123456789abcdef")||f.isSymbolicLink();});
    return files;
}
void prune(const juce::File& dir){
    const auto files=entriesIn(dir);
    struct Entry{juce::File file;juce::int64 size,time;};std::vector<Entry> entries;juce::int64 sum=0;
    for(auto& f:files){entries.push_back({f,f.getSize(),f.getLastModificationTime().toMilliseconds()});sum+=entries.back().size;}
    if(sum<=diskBudget)return;
    std::sort(entries.begin(),entries.end(),[](auto& a,auto& b){return a.time<b.time;});
    for(auto& e:entries){if(sum<=diskBudget*9/10)break;if(e.file.deleteFile())sum-=e.size;}
}
}
Bypass::Bypass(){++bypass;}Bypass::~Bypass(){--bypass;}
Refresh::Refresh(){++refresh;}Refresh::~Refresh(){--refresh;}
bool allowRead() noexcept{return !bypass&&!refresh;}
Key::Key(std::string s):category(std::move(s)){
    if(bypass||category.empty()||category.size()>32||category.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-")!=std::string::npos||root()==juce::File{}){category.clear();return;}
    text(category);add(std::uint32_t(0x12345678));add(sizeof(size_t));
}
void Key::bytes(const void* p,size_t n){
    if(category.empty())return;
    const std::uint64_t size=n;const auto pos=parts.size();parts.resize(pos+8);std::memcpy(parts.data()+pos,&size,8);
    if(!n)return;
    if(n>256){auto hash=juce::SHA256(p,n).getRawData();auto* a=static_cast<const unsigned char*>(hash.getData());parts.insert(parts.end(),a,a+32);}
    else{auto* a=static_cast<const unsigned char*>(p);parts.insert(parts.end(),a,a+n);}
}
std::string Key::id()const{return category.empty()||bypass?std::string{}:category+"_"+juce::SHA256(parts.data(),parts.size()).toHexString().toStdString();}
Reader::Reader(const Key& key)noexcept{try{
    if(refresh)return;
    name=key.id();if(name.empty())return;
    const auto dir=root();if(dir==juce::File{})return;
    auto& s=store();{std::scoped_lock lock(s.mutex);for(auto i=s.hot.begin();i!=s.hot.end();++i)if(i->first==name){data=i->second;s.hot.splice(s.hot.begin(),s.hot,i);return;}}
    auto file=dir.getChildFile(name+".hsa");juce::FileInputStream in(file);if(!in.openedOk())return;
    const auto invalid=[&]{std::scoped_lock lock(s.mutex);++s.counters[family(name)].invalid;};
    char head[136];const auto len=in.getTotalLength()-144;
    if(len<=0||len>juce::int64(entryLimit)||in.read(head,136)!=136||std::memcmp(head,"HACHIA01",8)||std::memcmp(head+8,name.data()+name.size()-64,64)||in.readInt64()!=len){invalid();return;}
    auto block=std::make_shared<Block>(size_t(len));
    if(in.read(block->data(),int(len))!=len||std::memcmp(head+72,juce::SHA256(block->data(),block->size()).toHexString().toRawUTF8(),64)){invalid();return;}
    disk=true;data=block;remember(name,block);
    const auto now=juce::Time::getCurrentTime();if((now-file.getLastModificationTime()).inHours()>1)file.setLastModificationTime(now);
}catch(...){data.reset();}}
bool Reader::done()const noexcept{
    if(!data||remaining()!=0)return false;
    if(!accepted)try{auto& s=store();std::scoped_lock lock(s.mutex);auto& m=s.counters[family(name)];++(disk?m.disk:m.memory);accepted=true;}catch(...){}
    return true;
}
void Writer::raw(const void* p,size_t n)noexcept{
    if(failed||!n||bypass)return;
    if(n>entryLimit-buffer.size()){failed=true;return;}
    try{auto* a=static_cast<const unsigned char*>(p);buffer.insert(buffer.end(),a,a+n);}catch(...){failed=true;}
}
void Writer::save(const Key& key)noexcept{try{
    if(failed||buffer.empty())return;auto name=key.id();if(name.empty())return;auto dir=root();if(dir==juce::File{})return;
    auto block=std::make_shared<Block>(std::move(buffer));remember(name,block);
    if(dir.createDirectory().failed())return;
    auto target=dir.getChildFile(name+".hsa");juce::TemporaryFile temp(target,dir.getChildFile(juce::Uuid().toString()+".tmp"));
    {juce::FileOutputStream out(temp.getFile());const auto digest=juce::SHA256(block->data(),block->size()).toHexString();
     if(!out.openedOk()||!out.write("HACHIA01",8)||!out.write(name.data()+name.size()-64,64)||!out.write(digest.toRawUTF8(),64)||!out.writeInt64(juce::int64(block->size()))||!out.write(block->data(),block->size()))return;
     out.flush();if(out.getStatus().failed())return;}
    if(!temp.overwriteTargetFileWithTemporary())return;
    auto& s=store();bool sweep=false;{std::scoped_lock lock(s.mutex);++s.counters[family(name)].writes;
        sweep=s.pending==0;s.pending+=144+block->size();if(s.pending>=32*1024*1024){sweep=true;s.pending=1;}}
    if(sweep)prune(dir);
}catch(...){}}
void clearMemory(){auto& s=store();std::scoped_lock lock(s.mutex);s.hot.clear();s.bytes=0;}
Stats stats(const std::string& category){auto& s=store();std::scoped_lock lock(s.mutex);return s.counters[category];}
Overview inspect(){
    Overview result;auto& s=store();
    {std::scoped_lock lock(s.mutex);result.memoryBytes=s.bytes;
     for(const auto& item:s.counters){const auto& m=item.second;result.total.memory+=m.memory;result.total.disk+=m.disk;
         result.total.invalid+=m.invalid;result.total.writes+=m.writes;}}
    const auto dir=root();if(dir==juce::File{})return result;result.path=dir.getFullPathName().toStdString();
    for(auto& f:entriesIn(dir)){++result.files;result.diskBytes+=f.getSize();}return result;
}
}
