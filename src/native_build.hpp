#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "kon_version.h"
#include "native_build_policy.hpp"
#include "native_process.hpp"
#include "native_ps3_hd.hpp"
#include "ui_text.hpp"
#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#else
#include "native_sha256.hpp"
#include <cstdlib>
#include <sys/statvfs.h>
#include <sys/utsname.h>
#include <sys/vfs.h>
#include <unistd.h>
#endif
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <exception>
#include <fstream>
#include <functional>
#include <iostream>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>
// Builds the player's game on their own PC from their own disc, as the release
// package contains none of the game's code: psp_recomp translates the decrypted
// executable (analysis/executables/pkon.elf) into C++, the PC frame-rate patch is
// applied, zig compiles it and links it with the port's runtime libraries.
//
// Everything stays inside the installation folder:
//   recomp/          the toolkit from the package (zig, python, psp_recomp, libs;
//                    Linux uses the system's python3)
//   recomp_cache/    generated code, objects and stamps (rebuilt when needed)
//   bin/             the built game
// Updates replace recomp/; only what changed is rebuilt (a new runtime only
// relinks; a new translator or patch regenerates and recompiles the units
// whose source changed).
namespace kon {
#ifndef _WIN32
inline std::string sha256_bytes(const void* data,std::size_t size){return sha256_hex(data,size);}
#else
inline std::string sha256_bytes(const void* data,std::size_t size){
    BCRYPT_ALG_HANDLE alg=nullptr;BCRYPT_HASH_HANDLE hash=nullptr;unsigned char digest[32]{};
    if(BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)!=0)throw std::runtime_error(kon::tr("SHA-256 no disponible","SHA-256 unavailable"));
    auto status=BCryptCreateHash(alg,&hash,nullptr,0,nullptr,0,0);
    const auto* p=static_cast<const unsigned char*>(data);
    while(!status && size){
        const ULONG n=ULONG(std::min<std::size_t>(size,1u<<30));
        status=BCryptHashData(hash,const_cast<PUCHAR>(p),n,0);
        p+=n;size-=n;
    }
    if(!status)status=BCryptFinishHash(hash,digest,32,0);
    if(hash)BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(alg,0);
    if(status)throw std::runtime_error(kon::tr("No se pudo calcular SHA-256","Could not compute SHA-256"));
    static const char* hex="0123456789abcdef";std::string out;for(const auto b:digest){out+=hex[b>>4];out+=hex[b&15];}
    return out;
}
#endif
inline std::string read_file(const std::filesystem::path& path){
    std::ifstream in(path,std::ios::binary);if(!in)throw std::runtime_error(std::string(kon::tr("No se puede leer ","Cannot read "))+path.string());
    std::ostringstream s;s<<in.rdbuf();return s.str();
}
inline std::string read_text_or_empty(const std::filesystem::path& path){std::ifstream in(path,std::ios::binary);std::ostringstream s;s<<in.rdbuf();return s.str();}
inline void write_text(const std::filesystem::path& path,const std::string& text){
    std::ofstream out(path,std::ios::binary|std::ios::trunc);
    out<<text;
    out.close();
    if(!out)throw std::runtime_error(std::string(kon::tr("No se pudo escribir ","Could not write "))+path.string());
}

// Keep exceptions on the launching thread, including errors from file I/O
// and the progress callback. Join every started worker before unwinding.
template<class Work>
void run_build_workers(unsigned count,std::atomic<bool>& failed,Work work){
    std::mutex mutex;
    std::exception_ptr error;
    std::vector<std::jthread> pool;
    pool.reserve(count);
    for(unsigned n=0;n<count && !failed;++n){
        pool.emplace_back([&]{
            try{work();}
            catch(...){
                failed=true;
                std::lock_guard lock(mutex);
                if(!error)error=std::current_exception();
            }
        });
    }
    for(auto& thread:pool)thread.join();
    if(error)std::rethrow_exception(error);
}
inline std::string sha256_of_file(const std::filesystem::path& path){const auto s=read_file(path);return sha256_bytes(s.data(),s.size());}

#ifdef _WIN32
inline std::wstring quoted(const std::filesystem::path& p){return L"\""+p.wstring()+L"\"";}

// Copies every resource of a compiled .res file (icon, version) into an executable
// (zig c++ does not link .res files); same as tools/embed_resources.py.
inline void embed_resources(const std::filesystem::path& res,const std::filesystem::path& exe){
    const auto data=read_file(res);
    auto u16=[&](std::size_t at){
        if(at>data.size() || data.size()-at<2)throw std::runtime_error(kon::tr("Archivo .res truncado","Truncated .res file"));
        return std::uint16_t(std::uint8_t(data[at])|(std::uint8_t(data[at+1])<<8));
    };
    auto u32=[&](std::size_t at){return std::uint32_t(u16(at))|(std::uint32_t(u16(at+2))<<16);};
    struct Id{bool number;WORD value;std::wstring name;LPCWSTR get()const{return number?MAKEINTRESOURCEW(value):name.c_str();}};
    auto read_id=[&](std::size_t& at,std::size_t limit){
        Id id{};
        if(at>limit || limit-at<2)throw std::runtime_error(kon::tr("Cabecera .res truncada","Truncated .res header"));
        if(u16(at)==0xFFFF){
            if(limit-at<4)throw std::runtime_error(kon::tr("Identificador .res truncado","Truncated .res identifier"));
            id.number=true;id.value=u16(at+2);at+=4;
        }else{
            for(;;){
                if(at>limit || limit-at<2)throw std::runtime_error(kon::tr("Nombre de recurso .res sin terminador","Unterminated .res resource name"));
                const auto ch=u16(at);at+=2;
                if(!ch)break;
                id.name+=wchar_t(ch);
            }
        }
        return id;
    };
    struct ResourceUpdateGuard{
        HANDLE handle=nullptr;
        ~ResourceUpdateGuard(){if(handle)EndUpdateResourceW(handle,TRUE);}
    } guard{BeginUpdateResourceW(exe.wstring().c_str(),FALSE)};
    if(!guard.handle)throw std::runtime_error(kon::tr("No se pudo poner el icono al juego","Could not set the game icon"));
    for(std::size_t at=0;at+8<=data.size();){
        const std::size_t size=u32(at),header=u32(at+4);
        if(header<32 || header>data.size()-at || size>data.size()-at-header)
            throw std::runtime_error(kon::tr("Cabecera .res inválida","Invalid .res header"));
        const std::size_t header_end=at+header;
        std::size_t p=at+8;
        const auto type=read_id(p,header_end),name=read_id(p,header_end);
        p=(p+3)&~std::size_t(3);
        if(p>header_end || header_end-p<8)throw std::runtime_error(kon::tr("Metadatos .res truncados","Truncated .res metadata"));
        const WORD language=u16(p+6);
        if(!(type.number && type.value==0 && name.number && name.value==0))
            if(!UpdateResourceW(guard.handle,type.get(),name.get(),language,const_cast<char*>(data.data()+header_end),DWORD(size)))
                throw std::runtime_error(kon::tr("No se pudo poner el icono al juego","Could not set the game icon"));
        const std::size_t step=(header+size+3)&~std::size_t(3);
        if(step<header || step>data.size()-at)break;
        at+=step;
    }
    HANDLE h=guard.handle;guard.handle=nullptr;
    if(!EndUpdateResourceW(h,FALSE))throw std::runtime_error(kon::tr("No se pudo poner el icono al juego","Could not set the game icon"));
}
#endif

// Platform names of the package's tools and of the game it builds.
#ifdef _WIN32
inline constexpr const char* kZigProgram="zig.exe";
inline constexpr const char* kRecompProgram="psp_recomp.exe";
inline constexpr const char* kGameProgram="K-On Houkago Live Recompiled (juego).exe";
inline constexpr const char* kBuildTarget="-target x86_64-windows-gnu";
inline constexpr const char* kLogHint="recomp_cache\\compilacion.log";
#else
inline constexpr const char* kZigProgram="zig";
inline constexpr const char* kRecompProgram="psp_recomp";
inline constexpr const char* kGameProgram="kon-game";
// glibc 2.31 (2020): the game runs on the distributions of the last years.
inline constexpr const char* kBuildTarget="-target x86_64-linux-gnu.2.31";
inline constexpr const char* kLogHint="recomp_cache/compilacion.log";
#endif
// "<what failed> (see recomp_cache/compilacion.log)" in the interface language.
inline std::string build_error(const char* es,const char* en){
    return std::string(kon::tr(es,en))+kon::tr(" (mira "," (see ")+kLogHint+")";
}
inline void set_environment(const char* name,const std::filesystem::path& value){
#ifdef _WIN32
    const std::wstring wide(name,name+std::strlen(name));
    SetEnvironmentVariableW(wide.c_str(),value.wstring().c_str());
#else
    setenv(name,value.c_str(),1);
#endif
}
// Physical memory still free, for the number of parallel compilers.
inline std::uint64_t available_memory(){
#ifdef _WIN32
    MEMORYSTATUSEX memory{};memory.dwLength=sizeof(memory);
    return GlobalMemoryStatusEx(&memory)?memory.ullAvailPhys:0;
#else
    // MemAvailable counts the page cache the kernel can give back, as
    // ullAvailPhys does on Windows; free pages alone are often a few GiB.
    std::ifstream meminfo("/proc/meminfo");
    std::string line;
    while (std::getline(meminfo, line)) {
        constexpr std::string_view key = "MemAvailable:";
        if (line.rfind(key, 0) != 0) continue;
        const std::uint64_t kib = std::strtoull(line.c_str() + key.size(), nullptr, 10);
        if (kib > 0) return kib * 1024;
    }
    const long pages = sysconf(_SC_AVPHYS_PAGES);
    const long page = sysconf(_SC_PAGESIZE);
    return pages > 0 && page > 0 ? std::uint64_t(pages) * std::uint64_t(page) : 0;
#endif
}

inline void append_text(const std::filesystem::path& path, const std::string& text) {
    std::ofstream out(path, std::ios::binary | std::ios::app);
    out << text;
}

inline std::string gibibytes(std::uint64_t bytes) {
    char text[32];
    std::snprintf(text, sizeof text, "%.1f GiB", double(bytes) / double(1ull << 30));
    return text;
}

#ifndef _WIN32
// The file system holding the game folder, by the magic numbers of
// <linux/magic.h>: an SD card or a shared drive is often not ext4.
inline std::string filesystem_name(unsigned long magic) {
    switch (magic) {
    case 0xEF53: return "ext4";
    case 0x9123683E: return "btrfs";
    case 0x58465342: return "xfs";
    case 0xF2F52010: return "f2fs";
    case 0x2011BAB0: return "exfat";
    case 0x7366746E: return "ntfs3";
    case 0x5346544E: return "ntfs";
    case 0x65735546: return "fuse";
    case 0x4D44: return "vfat";
    case 0x01021994: return "tmpfs";
    case 0x794C7630: return "overlayfs";
    case 0x01021997: return "9p";
    case 0x6969: return "nfs";
    case 0xFE534D42: return "smb2";
    case 0xFF534D42: return "cifs";
    default: break;
    }
    char text[24];
    std::snprintf(text, sizeof text, "0x%lx", magic);
    return text;
}

inline std::string cpu_model() {
    std::ifstream cpuinfo("/proc/cpuinfo");
    std::string line;
    while (std::getline(cpuinfo, line)) {
        if (line.rfind("model name", 0) != 0) continue;
        const auto colon = line.find(':');
        if (colon == std::string::npos) break;
        return line.substr(line.find_first_not_of(' ', colon + 1));
    }
    return "unknown";
}
#endif

// One line of compilacion.log on the machine the compilers run on, so that a
// log sent with a report says what crashed where.
inline std::string build_machine_summary(unsigned workers, const std::filesystem::path& folder) {
    std::string line = "[build] threads=" + std::to_string(std::thread::hardware_concurrency());
    line += " free_memory=" + gibibytes(available_memory());
    line += " compilers=" + std::to_string(workers);
#ifndef _WIN32
    line += " cpu=\"" + cpu_model() + "\"";
    utsname system{};
    if (uname(&system) == 0) line += std::string(" kernel=") + system.release;
    struct statfs filesystem{};
    if (statfs(folder.c_str(), &filesystem) == 0) line += " folder_fs=" + filesystem_name(static_cast<unsigned long>(filesystem.f_type));
    struct statvfs space{};
    if (statvfs(folder.c_str(), &space) == 0) line += " folder_free=" + gibibytes(std::uint64_t(space.f_bavail) * space.f_frsize);
#else
    std::error_code error;
    const auto space = std::filesystem::space(folder, error);
    if (!error) line += " folder_free=" + gibibytes(space.available);
#endif
    return line + "\n";
}

struct GameBuild {
    using BuildProgress = std::function<void(const std::string& phase,unsigned percent)>;
    std::filesystem::path root;
    std::filesystem::path kit()const{return root/"recomp";}
    std::filesystem::path cache()const{return root/"recomp_cache";}
    std::filesystem::path game()const{return root/"bin"/kGameProgram;}
    std::filesystem::path elf()const{return root/"analysis"/"executables"/"pkon.elf";}
    std::filesystem::path log()const{return cache()/"compilacion.log";}
    bool has_toolkit()const{return std::filesystem::is_regular_file(kit()/"zig"/kZigProgram);}
    // Python: the package's own on Windows, the system's python3 on Linux.
    std::filesystem::path python()const{
#ifdef _WIN32
        return kit()/"python"/"python.exe";
#else
        return "python3";
#endif
    }
    // The package's identity (written by tools/make_release.py): when it differs
    // from the one the game was built with, something has to be rebuilt.
    std::string kit_id()const{return read_text_or_empty(kit()/"kit_id.txt");}
    bool game_up_to_date()const{
        std::error_code ec;
        return std::filesystem::is_regular_file(game(),ec) && !ec && !kit_id().empty() && read_text_or_empty(cache()/"built_with.txt")==kit_id();
    }
    bool up_to_date()const{return game_up_to_date() && language_packs_up_to_date() && ps3_hd_up_to_date();}
    void build(BuildProgress progress={}){
        if(!has_toolkit())throw std::runtime_error(kon::tr("Falta la carpeta recomp junto al juego (vuelve a descomprimir el paquete)","The recomp folder is missing next to the game (extract the package again)"));
        std::filesystem::create_directories(cache());
        write_text(log(),"K-On! Houkago Live!! Recompiled " KON_VERSION_STRING "\n");
        if(!game_up_to_date()){
            // zig keeps its caches inside the installation folder too.
            set_environment("ZIG_GLOBAL_CACHE_DIR",cache()/"zig-global");
            set_environment("ZIG_LOCAL_CACHE_DIR",cache()/"zig-local");
            const auto corpus=generate(progress);
            const auto objects=compile(corpus,progress);
            link(objects,progress);
            write_text(cache()/"built_with.txt",kit_id());
        }
        build_language_packs(progress);
        build_ps3_hd(progress);
        if(progress)progress(kon::tr("Juego preparado.","Game prepared."),100);
    }
    // Language packs (assets/locales/<id>): translated copies of the player's
    // Japanese disc files, made by recomp/langpack (tools/kon_langpack.py and
    // the translation/ folder of the repository). Each one records what it was
    // made from in pack_id.txt and is rebuilt when that changes.
    std::filesystem::path langpack()const{return kit()/"langpack";}
    std::filesystem::path japanese_std()const{return root/"analysis"/"extracted"/"jp"/"PSP_GAME"/"USRDIR"/"std.cpk";}
    std::filesystem::path pack_folder(const std::string& id)const{return root/"assets"/"locales"/id;}
    std::vector<std::string> pack_languages()const{
        std::vector<std::string> ids;std::error_code ec;
        const auto folder=langpack()/"translation";
        if(!std::filesystem::is_regular_file(langpack()/"tools"/"kon_langpack.py",ec) || !std::filesystem::is_directory(folder,ec))return ids;
        for(const auto& e:std::filesystem::directory_iterator(folder,ec)){
            const auto id=e.path().filename().string();
            const bool plain=!id.empty() && std::all_of(id.begin(),id.end(),[](unsigned char c){return (c>='a'&&c<='z')||c=='-';});
            if(plain && id!="ja" && std::filesystem::is_regular_file(e.path()/"kks.json",ec))ids.push_back(id);
        }
        std::sort(ids.begin(),ids.end());return ids;
    }
    // What a pack depends on: the package's tools and translations, the disc
    // file and the executable. Empty when nothing can be built (no Japanese disc).
    std::string pack_identity()const{
        std::error_code ec;
        if(pack_languages().empty() || !std::filesystem::is_regular_file(japanese_std(),ec) || !std::filesystem::is_regular_file(elf(),ec))return {};
        std::vector<std::filesystem::path> files;
        for(const auto& e:std::filesystem::recursive_directory_iterator(langpack(),ec))
            if(e.is_regular_file(ec) && e.path().extension()!=".pyc")files.push_back(e.path());
        std::sort(files.begin(),files.end());
        std::string identity="langpack-1 std="+std::to_string(std::filesystem::file_size(japanese_std(),ec))+" elf="+sha256_of_file(elf());
        for(const auto& f:files)identity+=" "+f.lexically_relative(langpack()).generic_string()+"="+sha256_of_file(f);
        return sha256_bytes(identity.data(),identity.size());
    }
    // HD textures from the PS3 disc (native_ps3_hd.hpp): what they depend on,
    // empty when there is nothing to build them from.
    std::string ps3_hd_identity()const{
        std::error_code ec;
        const auto tools=langpack()/"tools";
        if(!std::filesystem::is_regular_file(ps3_std_cpk(root),ec) || !std::filesystem::is_regular_file(japanese_std(),ec)
           || !std::filesystem::is_regular_file(tools/"kon_ps3_hd.py",ec))return {};
        std::string identity="ps3hd-1 psp="+std::to_string(std::filesystem::file_size(japanese_std(),ec))
            +" ps3="+std::to_string(std::filesystem::file_size(ps3_std_cpk(root),ec));
        for(const char* name:{"kon_ps3_hd.py","kon_texture_text.py","kon_text.py","cpk_archive.py","kon_fmdx.py"}){
            const auto file=tools/name;
            identity+=std::string(" ")+name+"="+(std::filesystem::is_regular_file(file,ec)?sha256_of_file(file):std::string("-"));
        }
        return sha256_bytes(identity.data(),identity.size());
    }
    // Built, or failed with these same files (tried again when they change).
    bool ps3_hd_up_to_date()const{
        const auto identity=ps3_hd_identity();
        if(identity.empty())return true;
        return read_text_or_empty(ps3_hd_folder(root)/"pack_id.txt")==identity || read_text_or_empty(cache()/"ps3_hd_failed.txt")==identity;
    }
    bool language_packs_up_to_date()const{
        const auto identity=pack_identity();
        if(identity.empty())return true;
        for(const auto& id:pack_languages())
            if(read_text_or_empty(pack_folder(id)/"pack_id.txt")!=identity)return false;
        return true;
    }
private:
    // A pack that fails is logged and skipped: the game still runs in Japanese
    // and the next start tries again.
    void build_language_packs(const BuildProgress& progress){
        const auto identity=pack_identity();
        if(identity.empty())return;
        const auto ids=pack_languages();
        for(std::size_t n=0;n<ids.size();++n){
            const auto& id=ids[n];const auto folder=pack_folder(id);
            if(read_text_or_empty(folder/"pack_id.txt")==identity)continue;
            if(progress)progress(std::string(kon::tr("Preparando la traducción (","Preparing the translation ("))+id+kon::tr(", 1-2 minutos)...",", 1-2 minutes)..."),unsigned(90+n*9/ids.size()));
            else std::cout<<kon::tr("  Preparando la traducción ","  Preparing the translation ")<<id<<"...\n"<<std::flush;
            auto staging=folder;staging+=".nuevo";
            std::error_code ec;std::filesystem::remove_all(staging,ec);
            const auto out=staging/"PSP_GAME"/"USRDIR"/"std.cpk";
            Command command(python());
            command.arg("-I").path(langpack()/"tools"/"kon_langpack.py").arg("--std").path(japanese_std())
                .arg("--lang").arg(id).arg("--out").path(out).arg("--elf").path(elf()).arg("--translation").path(langpack()/"translation");
            if(run_command(command,root,log()) || !std::filesystem::is_regular_file(out,ec)){
                std::filesystem::remove_all(staging,ec);
                if(progress)progress(std::string(kon::tr("No se pudo preparar la traducción ","Could not prepare the translation "))+id+kon::tr(" (mira "," (see ")+kLogHint+")",unsigned(90+n*9/ids.size()));
                continue;
            }
            write_text(staging/"pack_id.txt",identity);
            std::filesystem::remove_all(folder,ec);
            std::filesystem::rename(staging,folder,ec);
            if(ec)std::filesystem::remove_all(staging,ec);
        }
    }
    // A failure is logged and the game runs without them.
    void build_ps3_hd(const BuildProgress& progress){
        if(ps3_hd_up_to_date())return;
        const auto identity=ps3_hd_identity();
        const auto message=kon::tr("Preparando las texturas HD del disco de PS3 (2-5 minutos)...","Preparing the HD textures of the PS3 disc (2-5 minutes)...");
        if(progress)progress(message,99);
        else std::cout<<"  "<<message<<"\n"<<std::flush;
        const auto folder=ps3_hd_folder(root);
        std::error_code ec;
        Command command(python());
        command.arg("-I").path(langpack()/"tools"/"kon_ps3_hd.py").arg("--psp").path(japanese_std())
            .arg("--ps3").path(ps3_std_cpk(root)).arg("--out").path(folder);
        if(run_command(command,root,log()) || !ps3_hd_installed(root)){
            std::filesystem::remove_all(folder,ec);
            write_text(cache()/"ps3_hd_failed.txt",identity);
            const std::string failed=std::string(kon::tr("No se pudieron preparar las texturas HD (mira ","Could not prepare the HD textures (see "))+kLogHint+")";
            if(progress)progress(failed,99);
            else std::cout<<"  "<<failed<<"\n"<<std::flush;
            return;
        }
        write_text(folder/"pack_id.txt",identity);
    }
    // 1. Translation: regenerated when the disc, the translator or the patch changes.
    std::filesystem::path generate(const BuildProgress& progress){
        const auto corpus=cache()/"corpus";
        std::string identity=sha256_of_file(elf())+" "+sha256_of_file(kit()/kRecompProgram);
        for(const auto& e:std::filesystem::directory_iterator(kit()/"patches"))if(e.path().extension()==".py")identity+=" "+e.path().filename().string()+"="+sha256_of_file(e.path());
        if(std::filesystem::is_regular_file(corpus/"generated_registry.cpp") && read_text_or_empty(corpus/".identity")==identity){
            if(progress)progress(kon::tr("Traducción del juego: ya hecha.","Game translation: already done."),25);
            else std::cout<<kon::tr("  Traducción del juego: ya hecha.\n","  Game translation: already done.\n");
            return corpus;
        }
        if(progress)progress(kon::tr("Traduciendo el código del juego a PC (1-3 minutos)...","Translating the game code to PC (1-3 minutes)..."),8);
        else std::cout<<kon::tr("  Traduciendo el código del juego a PC (1-3 minutos)...\n","  Translating the game code to PC (1-3 minutes)...\n")<<std::flush;
        const auto staging=cache()/"corpus.nuevo";std::filesystem::remove_all(staging);std::filesystem::create_directories(staging);
        set_environment("PSPRECOMP_PLAIN_AUTO","1");
        Command translate(kit()/kRecompProgram);
        translate.path(elf()).arg("--auto").path(staging).arg("0x08804000").arg("16384");
        if(run_command(translate,root,log()))
            throw std::runtime_error(build_error("La traducción del juego ha fallado","Game translation failed"));
        if(read_text_or_empty(staging/"auto_codegen_report.json").find("\"import_wrappers\": 238")==std::string::npos)
            throw std::runtime_error(build_error("La traducción no es la esperada","Unexpected translation result"));
        if(progress)progress(kon::tr("Aplicando el parche de FPS de PC...","Applying the PC FPS patch..."),22);
        else std::cout<<kon::tr("  Aplicando el parche de FPS de PC...\n","  Applying the PC FPS patch...\n")<<std::flush;
        Command patch(python());
        patch.arg("-I").path(kit()/"patches"/"apply_logic_rate_patch.py").path(staging);
        if(run_command(patch,root,log()))
            throw std::runtime_error(build_error("El parche de FPS ha fallado","The FPS patch failed"));
        Command audio_sync(python());
        audio_sync.arg("-I").path(kit()/"patches"/"apply_audio_sync_patch.py").path(staging);
        if(run_command(audio_sync,root,log()))
            throw std::runtime_error(build_error("El parche de sincronía del audio ha fallado","The audio sync patch failed"));
        write_text(staging/".identity",identity);
        std::filesystem::remove_all(corpus);std::filesystem::rename(staging,corpus);
        return corpus;
    }
    // 2. Compilation: one object per unit, recompiled only when its source,
    // the runtime headers or the flags change.
    std::vector<std::filesystem::path> compile(const std::filesystem::path& corpus,const BuildProgress& progress){
        static const std::string flags=std::string(kBuildTarget)+" -O2 -DNDEBUG -std=c++20 -fno-sanitize=undefined -g0";
        std::string headers;for(const auto& e:std::filesystem::recursive_directory_iterator(kit()/"include"))if(e.is_regular_file())headers+=sha256_of_file(e.path());
        headers+=read_text_or_empty(kit()/"zig"/"version.txt");headers+=sha256_of_file(corpus/"generated_units.hpp");
        headers+=flags;
        const auto header_key=sha256_bytes(headers.data(),headers.size());
        const auto obj=cache()/"obj";std::filesystem::create_directories(obj);
        struct Job{std::filesystem::path source,object,key_file;std::string key;};
        std::vector<Job> all,todo;
        for(const auto& e:std::filesystem::directory_iterator(corpus)){
            const auto& p=e.path();if(p.extension()!=".cpp" || p.filename().string().rfind("generated_",0)!=0)continue;
            const auto source=read_file(p);std::string key=sha256_bytes(source.data(),source.size())+header_key;key=sha256_bytes(key.data(),key.size());
            Job job{p,obj/(p.stem().string()+".o"),obj/(p.stem().string()+".key"),key};
            if(!(std::filesystem::is_regular_file(job.object) && read_text_or_empty(job.key_file)==key))todo.push_back(job);
            all.push_back(job);
        }
        std::sort(all.begin(),all.end(),[](const Job& a,const Job& b){return a.object<b.object;});
        if(todo.empty()){
            if(progress)progress(kon::tr("Compilación: ya hecha.","Compilation: already done."),92);
            else std::cout<<kon::tr("  Compilación: ya hecha.\n","  Compilation: already done.\n");
        }else{
            if(progress)progress(std::string(kon::tr("Compilando el juego (","Compiling the game ("))+"0 / "+std::to_string(todo.size())+")...",26);
            else std::cout<<"  "<<kon::tr("Compilando el juego (","Compiling the game (")<<todo.size()<<kon::tr(" partes; la primera vez tarda varios minutos)...\n"," parts; the first time takes several minutes)...\n")<<std::flush;
            std::atomic<std::size_t> done = 0;
            std::mutex print;
            // One part, tried up to `attempts` times; true when it compiled.
            const auto compile_job = [&](const Job& job, unsigned attempts) {
                std::filesystem::remove(job.key_file);
                Command command(kit() / "zig" / kZigProgram);
                command.arg("c++").args(flags).path("-I", corpus).arg("-isystem").path(kit() / "include");
                command.arg("-c").path(job.source).arg("-o").path(job.object);
                for (unsigned attempt = 1; attempt <= attempts; ++attempt) {
                    const int code = run_command(command, root, log());
                    if (code == 0) return true;
                    std::lock_guard lock(print);
                    append_text(log(), "[build] " + job.source.stem().string() + " failed with exit code " + std::to_string(code) + "\n");
                }
                return false;
            };
            // Compiles the jobs with this many compilers at once; false when a part failed.
            const auto compile_jobs = [&](const std::vector<Job>& jobs, unsigned count, unsigned attempts) {
                std::atomic<std::size_t> next = 0;
                std::atomic<bool> failed = false;
                run_build_workers(count, failed, [&] {
                    for (std::size_t i; !failed && (i = next++) < jobs.size();) {
                        const auto& job = jobs[i];
                        if (!compile_job(job, attempts)) {
                            failed = true;
                            break;
                        }
                        std::lock_guard lock(print);
                        write_text(job.key_file, job.key);
                        const auto n = ++done;
                        if (progress) {
                            const unsigned pct = 26u + unsigned((n * 66u) / todo.size());
                            progress(std::string(kon::tr("Compilando el juego (", "Compiling the game (")) + std::to_string(n) + " / " + std::to_string(todo.size()) + ")...", pct);
                        } else {
                            std::cout << "\r  " << n * 100 / todo.size() << " %   " << std::flush;
                        }
                    }
                });
                return !failed;
            };
            const unsigned workers = native_build_workers(std::thread::hardware_concurrency(), todo.size(), available_memory());
            append_text(log(), build_machine_summary(workers, root));
            bool compiled = compile_jobs(todo, workers, 1);
            if (!compiled) {
                // A compiler that crashes with several running at once (a
                // handheld at full load, a slow SD card) often works alone:
                // what is left is compiled one part at a time, and only a part
                // that fails twice in a row stops the build.
                std::vector<Job> rest;
                for (const auto& job : todo) {
                    if (read_text_or_empty(job.key_file) != job.key) rest.push_back(job);
                }
                append_text(log(), "[build] parts left: " + std::to_string(rest.size()) + ", trying them again one at a time\n");
                compiled = compile_jobs(rest, 1, 2);
            }
            if (!progress) std::cout << "\n";
            if (!compiled) throw std::runtime_error(build_error("La compilación ha fallado", "Compilation failed"));
        }
        std::vector<std::filesystem::path> objects;for(const auto& j:all)objects.push_back(j.object);
        return objects;
    }
    // 3. Linking with the port's runtime (recomp/lib), then the icon.
    void link(const std::vector<std::filesystem::path>& objects,const BuildProgress& progress){
        if(progress)progress(kon::tr("Montando el ejecutable del juego...","Assembling the game executable..."),95);
        else std::cout<<kon::tr("  Montando el ejecutable...\n","  Assembling the executable...\n")<<std::flush;
        std::filesystem::create_directories(game().parent_path());
        auto slash=[](const std::filesystem::path& p){
            const auto u8=p.generic_u8string();
            return "\""+std::string(reinterpret_cast<const char*>(u8.data()),u8.size())+"\"";
        };
        std::string rsp;for(const auto& o:objects)rsp+=slash(o)+"\n";
#ifdef _WIN32
        for(const char* lib:{"libkon_host.a","libkon_native_media.a","libkon_native_vulkan.a","libpsprecomp_core.a"})rsp+=slash(kit()/"lib"/lib)+"\n";
        rsp+="-luser32 -lgdi32 -lwinmm -liphlpapi -lole32 -ldbghelp -lhid -lws2_32 -lcomdlg32 -lkernel32 -lshell32 -loleaut32 -luuid -ladvapi32\n";
#else
        // SDL3 is the package's own shared library (lib/), found next to the
        // game through its run path.
        for(const char* lib:{"libkon_host.a","libkon_native_media.a","libpsprecomp_core.a"})rsp+=slash(kit()/"lib"/lib)+"\n";
        rsp+=slash(root/"lib"/"libSDL3.so.0")+"\n";
        rsp+="-ldl -lpthread -lm \"-Wl,-rpath,$ORIGIN/../lib\"\n";
#endif
        write_text(cache()/"link.rsp",rsp);
        // Linked in the cache and then moved, with its symbols (crash reports), next to the
        // data; a failed link never leaves a broken game behind.
        const auto staging=cache()/game().filename();std::filesystem::remove(staging);
        Command assemble(kit()/"zig"/kZigProgram);
        assemble.arg("c++").args(kBuildTarget).arg("-O2").path("@",cache()/"link.rsp").arg("-o").path(staging);
        if(run_command(assemble,root,log()) || !std::filesystem::is_regular_file(staging))
            throw std::runtime_error(build_error("No se pudo montar el ejecutable","Could not assemble the executable"));
#ifdef _WIN32
        embed_resources(kit()/"app.res",staging);
#endif
        std::error_code e;
        std::filesystem::rename(staging,game(),e);
        if(e)throw std::system_error(e,kon::tr("No se pudo reemplazar el ejecutable. Cierra el juego antes de actualizarlo","Could not replace the executable. Close the game before updating it"));
#ifdef _WIN32
        auto pdb=staging;pdb.replace_extension(".pdb");auto lib=staging;lib.replace_extension(".lib");
        if(std::filesystem::is_regular_file(pdb)){auto to=game();to.replace_extension(".pdb");std::filesystem::rename(pdb,to,e);}
        std::filesystem::remove(lib,e);
#endif
    }
};
}
