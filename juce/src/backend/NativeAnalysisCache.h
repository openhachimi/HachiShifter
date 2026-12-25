#pragma once
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>

// Worker-only. Codec dependencies are deliberately confined to the host.
namespace hachi::acache {
using Block=std::vector<unsigned char>;
constexpr size_t entryLimit=128u*1024*1024;
struct Key {
    explicit Key(std::string family);
    bool enabled()const noexcept{return !category.empty();}
    void bytes(const void*,size_t);
    template<class T> void add(const T& v){static_assert(std::is_arithmetic_v<T>||std::is_enum_v<T>);bytes(&v,sizeof v);}
    template<class T> void add(const std::vector<T>& v){static_assert(std::is_arithmetic_v<T>);bytes(v.data(),v.size()*sizeof(T));}
    void text(const std::string& s){bytes(s.data(),s.size());}
    std::string id() const;
private:
    std::string category;Block parts;
};
struct Reader {
    explicit Reader(const Key&) noexcept;
    explicit operator bool()const{return data!=nullptr;}
    std::shared_ptr<const Block> storage()const noexcept{return data;}
    bool skip(size_t n)noexcept{if(!data||n>remaining())return false;pos+=n;return true;}
    size_t remaining()const{return data?data->size()-pos:0;}
    bool raw(void* dst,size_t n){if(!data||remaining()<n)return false;if(n)std::memcpy(dst,data->data()+pos,n);pos+=n;return true;}
    template<class T> bool get(T& v){static_assert(std::is_arithmetic_v<T>||std::is_enum_v<T>);return raw(&v,sizeof v);}
    template<class T> bool get(std::vector<T>& v,size_t limit){static_assert(std::is_arithmetic_v<T>);std::uint64_t n=0;
        if(!get(n)||n>limit||n>remaining()/sizeof(T))return false;
        v.resize(size_t(n));return raw(v.data(),v.size()*sizeof(T));}
    bool done()const noexcept;
private:
    std::shared_ptr<const Block> data;std::string name;size_t pos=0;bool disk=false;mutable bool accepted=false;
};
struct Writer {
    void raw(const void* src,size_t n) noexcept;
    template<class T> void put(const T& v){static_assert(std::is_arithmetic_v<T>||std::is_enum_v<T>);raw(&v,sizeof v);}
    template<class T> void put(const std::vector<T>& v){static_assert(std::is_arithmetic_v<T>);put(std::uint64_t(v.size()));raw(v.data(),v.size()*sizeof(T));}
    void save(const Key&) noexcept;
private:
    Block buffer;bool failed=false;
};
struct Stats{std::uint64_t memory=0,disk=0,writes=0,invalid=0;};
Stats stats(const std::string& family);
struct Overview { Stats total;std::uint64_t memoryBytes=0,diskBytes=0,files=0;std::string path; };
Overview inspect(); // directory scan; worker only
void clearMemory();
bool allowRead() noexcept;
struct Bypass { Bypass();~Bypass();Bypass(const Bypass&)=delete; };
struct Refresh { Refresh();~Refresh();Refresh(const Refresh&)=delete; };
}
