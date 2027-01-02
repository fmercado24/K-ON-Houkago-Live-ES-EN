#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <span>
#include <utility>
#include <filesystem>
#include <fstream>
#include <cctype>
#include "native_pack_hash.hpp"
#include "native_uvr.hpp"
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>
// Resource mods by folders, without touching the ISO data:
//   mods/<name>/disc/<path on the disc>   replaces that disc file
//                                         (e.g. disc/PSP_GAME/USRDIR/movie/op.pmf);
//   mods/<name>/textures/<hash>.png|.bmp  replaces a decoded texture of the
//                                         same size (<hash> as written by
//                                         KON_TEXTURE_DUMP: 16 hex digits).
//                                         Twice or four times as wide and
//                                         high (also .uvr, the disc format),
//                                         it is an enlarged copy drawn at
//                                         internal resolution instead, unless
//                                         a same-size one exists too (the
//                                         translated textures stay).
// Folders apply in name order and a later folder wins over an earlier one
// (prefix numbers set the priority: 10-..., 20-...). A folder whose name
// starts with '-' is disabled.
namespace kon {
struct ModFolder {std::string name;std::filesystem::path path;bool enabled=true;};
inline std::vector<ModFolder> list_mods(const std::filesystem::path& root){
    std::vector<ModFolder> mods;std::error_code error;
    const auto directory=root/"mods";
    if(!std::filesystem::is_directory(directory,error))return mods;
    for(const auto& entry:std::filesystem::directory_iterator(directory,error)){
        if(!entry.is_directory(error))continue;
        auto name=entry.path().filename().string();
        mods.push_back({name,entry.path(),!name.starts_with("-")});
    }
    std::sort(mods.begin(),mods.end(),[](const ModFolder& a,const ModFolder& b){return a.name<b.name;});
    return mods;
}
// Texture replacements: an index built at start, pixels decoded on first use
// (by the decoder the host installs, so this header needs no image library).
class TextureMods {
public:
    using Decoder=std::vector<std::uint32_t>(*)(const std::filesystem::path&,unsigned& width,unsigned& height);
    static TextureMods& instance(){static TextureMods mods;return mods;}
    // Later folders override earlier ones; returns the number of textures indexed.
    std::size_t load(const std::vector<ModFolder>& mods,Decoder decoder){
        std::lock_guard lock(mutex_);files_.clear();cache_.clear();decoder_=decoder;std::error_code error;
        packs_.clear();hd_.clear();hd_bytes_=0;
        for(const auto& mod:mods){
            if(!mod.enabled)continue;
            const auto folder=mod.path/"textures";
            if(!std::filesystem::is_directory(folder,error))continue;
            // Only index plain PNGs actually inside textures/. Never use
            // paths from an external INI to open arbitrary files.
            std::ifstream ini(mod.path/"textures.ini");
            bool xxh=false,no_address=false,reduced=false,options=false;
            for(std::string line;std::getline(ini,line);){
                if(auto i=line.find_first_of("#;");i!=std::string::npos)line.resize(i);
                std::erase_if(line,[](unsigned char c){return std::isspace(c);});
                for(char& c:line)c=char(std::tolower(static_cast<unsigned char>(c)));
                if(line.starts_with("["))options=line=="[options]";
                if(!options)continue;
                if(line.starts_with("hash="))xxh=line=="hash=xxh64";
                if(line.starts_with("ignoreaddress="))no_address=line=="ignoreaddress=true";
                if(line.starts_with("reducehash="))reduced=line=="reducehash=true";
            }
            for(const auto& entry:std::filesystem::directory_iterator(folder,error)){
                const auto stem=entry.path().stem().string();auto ext=entry.path().extension().string();
                std::transform(ext.begin(),ext.end(),ext.begin(),[](unsigned char c){return char(std::tolower(c));});
                if(ext!=".png" && ext!=".bmp" && ext!=".uvr")continue;
                if(xxh && no_address && ext==".png" && stem.size()==24 && stem.starts_with("00000000")){
                    if(auto key=parse_hash(stem.substr(8));key && *key && !entry.is_symlink(error))
                        packs_[{*key,reduced}]=entry.path();
                    continue;
                }
                if(ext==".uvr" && !entry.is_regular_file(error))continue;
                const auto hash=parse_hash(stem);
                if(!hash)continue;
                auto& candidates=files_[*hash];
                // Newest last: a later folder wins, and an unreadable file
                // gives way to the one before it.
                const auto size=image_size(entry.path());
                candidates.push_back({entry.path(),size.first,size.second});
            }
        }
        std::size_t count=packs_.size();
        for(const auto& [hash,candidates]:files_)count+=candidates.size();
        packed_.store(!packs_.empty());
        active_.store(count!=0);return count;
    }
    // by_pixels: the key is the hash of the original decoded pixels (an
    // enlarged copy in textures/); otherwise a PPSSPP-style pack hash.
    struct PackKey {std::uint64_t id=0;bool reduced=false;bool by_pixels=false;auto operator<=>(const PackKey&)const=default;};
    // An enlarged copy of the texture whose decoded pixels have this hash, or
    // no key. Callers ask only when there is no same-size replacement.
    PackKey enlargement(std::uint64_t hash,unsigned width,unsigned height){
        if(!active())return {};
        std::lock_guard lock(mutex_);
        if(enlarged_candidate(hash,width,height))return {hash,false,true};
        return {};
    }
    bool packed()const{return packed_.load(std::memory_order_relaxed);}
    PackKey identify(pack::Bytes src,unsigned width,unsigned height,unsigned stride,unsigned bits,
                     unsigned dim,pack::Bytes clut,unsigned format){
        if(!packed())return {};
        const auto top=dim^(clut.empty()?0u:pack::hash32(clut)^format);
        std::lock_guard lock(mutex_);
        for(bool reduced:{true,false}){
            const auto hash=pack::data_hash(src,width,height,stride,bits,reduced);
            PackKey key{(std::uint64_t(top)<<32)|hash,reduced};
            if(hash && packs_.contains(key))return key;
        }
        return {};
    }
    using Image=std::shared_ptr<const std::vector<std::uint32_t>>;
    Image enlarged(PackKey key,unsigned width,unsigned height,unsigned& factor){
        if(!key.id)return {};
        std::lock_guard lock(mutex_);
        std::filesystem::path path;
        const Replacement* candidate=nullptr;
        if(key.by_pixels){
            candidate=enlarged_candidate(key.id,width,height);
            if(!candidate)return {};
            path=candidate->path;
        }else{
            const auto file=packs_.find(key);
            if(file==packs_.end())return {};
            path=file->second;
        }
        auto cached=hd_.find(key);
        if(cached==hd_.end()){
            unsigned w=0,h=0;std::vector<std::uint32_t> pixels;
            try{pixels=decode(path,w,h);}catch(const std::exception&){pixels.clear();}
            if(pixels.empty() || pixels.size()!=std::size_t(w)*h || w>4096 || h>4096){
                std::fprintf(stderr,"mod_texture_unreadable=%s\n",path.string().c_str());
                if(key.by_pixels)forget(key.id,*candidate);
                else packs_.erase(key);
                return {};
            }
            const auto bytes=pixels.size()*4u;
            while(!hd_.empty() && hd_bytes_+bytes>kEnlargedBytes){
                const auto oldest=std::min_element(hd_.begin(),hd_.end(),[](const auto& a,const auto& b){
                    return a.second.used<b.second.used;
                });
                hd_bytes_-=oldest->second.pixels->size()*4u;
                hd_.erase(oldest);
            }
            cached=hd_.emplace(key,Loaded{w,h,std::make_shared<const std::vector<std::uint32_t>>(std::move(pixels))}).first;
            hd_bytes_+=bytes;
        }
        auto& hit=cached->second;hit.used=++clock_;
        for(unsigned scale:{4u,2u}){
            if(hit.width==width*scale && hit.height==height*scale){
                if(!hit.reported){
                    std::fprintf(stderr,"HD texture matched %016llx %ux%u scale=%u\n",
                        static_cast<unsigned long long>(key.id),width,height,scale);
                    hit.reported=true;
                }
                factor=scale;return hit.pixels;
            }
        }
        return {};
    }
    bool active()const{return active_.load(std::memory_order_relaxed);}
    // Replacement pixels for a texture (same size only), or nullptr.
    std::shared_ptr<const std::vector<std::uint32_t>> find(std::uint64_t hash,unsigned width,unsigned height){
        if(!active())return nullptr;
        std::lock_guard lock(mutex_);
        auto cached=cache_.find(hash);
        if(cached==cache_.end()){
            const auto file=files_.find(hash);if(file==files_.end())return nullptr;
            // The newest of that size; a file whose size is unknown may be it.
            const Replacement* same=nullptr;
            for(auto it=file->second.rbegin();it!=file->second.rend() && !same;++it)
                if((it->width==width && it->height==height) || !it->width)same=&*it;
            if(!same)return nullptr;
            unsigned w=0,h=0;std::vector<std::uint32_t> pixels;
            try{pixels=decode(same->path,w,h);}catch(...){pixels.clear();}
            Loaded loaded;
            if(!pixels.empty() && pixels.size()==std::size_t(w)*h){loaded.width=w;loaded.height=h;loaded.pixels=std::make_shared<const std::vector<std::uint32_t>>(std::move(pixels));}
            else std::fprintf(stderr,"mod_texture_unreadable=%s\n",same->path.string().c_str());
            cached=cache_.emplace(hash,std::move(loaded)).first;
        }
        if(!cached->second.pixels || cached->second.width!=width || cached->second.height!=height)return nullptr;
        return cached->second.pixels;
    }
    static std::optional<std::uint64_t> parse_hash(const std::string& text){
        if(text.size()<16)return std::nullopt;
        std::uint64_t value=0;
        for(std::size_t i=0;i<16;++i){
            const char c=text[i];unsigned digit;
            if(c>='0' && c<='9')digit=unsigned(c-'0');else if(c>='a' && c<='f')digit=unsigned(c-'a'+10);else if(c>='A' && c<='F')digit=unsigned(c-'A'+10);else return std::nullopt;
            value=(value<<4)|digit;
        }
        if(text.size()>16 && text[16]!='_')return std::nullopt; // "<hash>_<w>x<h>" as dumped is accepted
        return value;
    }
    // Width and height from the first bytes of a PNG, BMP or UVR file;
    // {0, 0} when they cannot be read.
    static std::pair<unsigned,unsigned> image_size(const std::filesystem::path& file){
        std::array<std::uint8_t,32> head{};
        std::ifstream input(file,std::ios::binary);
        input.read(reinterpret_cast<char*>(head.data()),head.size());
        const auto got=static_cast<std::size_t>(input.gcount());
        const auto be32=[&](std::size_t at){return unsigned(head[at])<<24|unsigned(head[at+1])<<16|unsigned(head[at+2])<<8|unsigned(head[at+3]);};
        const auto le32=[&](std::size_t at){return std::uint32_t(head[at])|std::uint32_t(head[at+1])<<8|std::uint32_t(head[at+2])<<16|std::uint32_t(head[at+3])<<24;};
        static constexpr std::uint8_t png[8]{0x89,'P','N','G','\r','\n',0x1A,'\n'};
        if(got>=24 && std::equal(std::begin(png),std::end(png),head.begin()) && std::memcmp(head.data()+12,"IHDR",4)==0)
            return {be32(16),be32(20)};
        if(got>=26 && head[0]=='B' && head[1]=='M'){
            const auto width=static_cast<std::int32_t>(le32(18));
            const auto height=static_cast<std::int32_t>(le32(22));
            if(width>0 && height!=0)return {unsigned(width),unsigned(height<0?-std::int64_t(height):height)};
        }
        if(const auto uvr=uvr::info(std::span<const std::uint8_t>(head.data(),got)))return {uvr->width,uvr->height};
        return {0,0};
    }
private:
    struct Replacement {std::filesystem::path path;unsigned width=0,height=0;}; // size 0: unknown
    struct Loaded {unsigned width=0,height=0;Image pixels;std::uint64_t used=0;bool reported=false;};
    std::vector<std::uint32_t> decode(const std::filesystem::path& file,unsigned& width,unsigned& height)const{
        auto ext=file.extension().string();
        std::transform(ext.begin(),ext.end(),ext.begin(),[](unsigned char c){return char(std::tolower(c));});
        if(ext==".uvr")return uvr::decode_file(file,width,height);
        if(!decoder_)return {};
        return decoder_(file,width,height);
    }
    const Replacement* enlarged_candidate(std::uint64_t hash,unsigned width,unsigned height)const{
        const auto file=files_.find(hash);
        if(file==files_.end())return nullptr;
        for(auto it=file->second.rbegin();it!=file->second.rend();++it){
            for(unsigned scale:{2u,4u})
                if(it->width==width*scale && it->height==height*scale)return &*it;
        }
        return nullptr;
    }
    void forget(std::uint64_t hash,const Replacement& replacement){
        const auto file=files_.find(hash);
        if(file==files_.end())return;
        std::erase_if(file->second,[&](const Replacement& r){return &r==&replacement;});
    }
    // Decoded enlarged textures kept in memory (the least recently used go first).
#ifdef __ANDROID__
    static constexpr std::size_t kEnlargedBytes=64u*1024u*1024u;
#else
    static constexpr std::size_t kEnlargedBytes=256u*1024u*1024u;
#endif
    std::map<PackKey,std::filesystem::path> packs_;
    std::map<PackKey,Loaded> hd_;
    std::size_t hd_bytes_=0;
    std::uint64_t clock_=0;
    std::atomic<bool> packed_{false};
    std::mutex mutex_;std::map<std::uint64_t,std::vector<Replacement>> files_;std::map<std::uint64_t,Loaded> cache_;
    Decoder decoder_=nullptr;std::atomic<bool> active_{false};
};
}
