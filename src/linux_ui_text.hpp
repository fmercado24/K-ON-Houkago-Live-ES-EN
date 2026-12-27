#pragma once
// Text for the Linux windows (in-game menu, launcher): DejaVu Sans rasterized
// with stb_truetype into SDL textures, one per glyph and pixel size, cached.
// Every file that includes this header gets its own private copy of
// stb_truetype (STBTT_STATIC), so it may be used by several programs.
#include <SDL3/SDL.h>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

namespace kon {
// UTF-8 (SDL, files, messages) to the wide text that UiText draws.
inline std::wstring widen_utf8(std::string_view text){
    std::wstring out;
    for(std::size_t i=0;i<text.size();){
        const auto c=static_cast<unsigned char>(text[i++]);
        std::uint32_t value=c;
        unsigned extra=0;
        if(c>=0xF0){extra=3;value=c&0x07u;}
        else if(c>=0xE0){extra=2;value=c&0x0Fu;}
        else if(c>=0xC0){extra=1;value=c&0x1Fu;}
        if(i+extra>text.size())break;
        for(unsigned n=0;n<extra;++n)value=(value<<6)|(static_cast<unsigned char>(text[i++])&0x3Fu);
        out+=wchar_t(value);
    }
    return out;
}

// A TrueType font file held in memory.
class UiFont {
public:
    bool load(const std::filesystem::path& file){
        std::ifstream in(file,std::ios::binary);
        if(!in)return false;
        data_.assign(std::istreambuf_iterator<char>(in),std::istreambuf_iterator<char>());
        if(data_.empty())return false;
        const auto* bytes=reinterpret_cast<const unsigned char*>(data_.data());
        loaded_=stbtt_InitFont(&info_,bytes,stbtt_GetFontOffsetForIndex(bytes,0))!=0;
        return loaded_;
    }
    explicit operator bool() const{return loaded_;}
    const stbtt_fontinfo& info() const{return info_;}
private:
    std::vector<char> data_;
    stbtt_fontinfo info_{};
    bool loaded_=false;
};

// The fonts of the package (assets/fonts), or the same family installed in
// the system when the package lacks them (development builds).
inline std::filesystem::path find_ui_font(const std::filesystem::path& root,bool bold){
    const char* name=bold?"DejaVuSans-Bold.ttf":"DejaVuSans.ttf";
    const std::filesystem::path candidates[]={
        root/"assets"/"fonts"/name,
        std::filesystem::path("/usr/share/fonts/truetype/dejavu")/name,
        std::filesystem::path("/usr/share/fonts/TTF")/name,
        std::filesystem::path("/usr/share/fonts/dejavu-sans-fonts")/name,
        std::filesystem::path("/usr/share/fonts/dejavu")/name,
    };
    for(const auto& candidate:candidates){
        std::error_code error;
        if(std::filesystem::is_regular_file(candidate,error))return candidate;
    }
    return {};
}

class UiText {
public:
    explicit UiText(SDL_Renderer* renderer):renderer_(renderer){}
    ~UiText(){clear();}
    UiText(const UiText&)=delete;
    UiText& operator=(const UiText&)=delete;

    bool load(const std::filesystem::path& root){
        const auto regular=find_ui_font(root,false);
        const auto bold=find_ui_font(root,true);
        const bool regular_loaded=!regular.empty() && regular_.load(regular);
        if(!bold.empty())bold_.load(bold);
        return regular_loaded;
    }
    explicit operator bool() const{return bool(regular_);}
    // The renderer was recreated: its textures are gone.
    void clear(){
        for(auto& [key,glyph]:cache_)if(glyph.texture)SDL_DestroyTexture(glyph.texture);
        cache_.clear();
    }
    int line_height(int px) const{return px+px/4;}
    float width(std::wstring_view text,int px,bool bold=false){
        float total=0;
        for(const wchar_t c:text)total+=glyph(c,px,bold).advance;
        return total;
    }
    // `y` is the top of the line.
    void draw(std::wstring_view text,float x,float y,int px,SDL_Color color,bool bold=false){
        const float baseline=y+ascent(px,bold);
        for(const wchar_t c:text){
            const auto& g=glyph(c,px,bold);
            if(g.texture){
                const SDL_FRect target{x+float(g.x_offset),baseline+float(g.y_offset),float(g.width),float(g.height)};
                SDL_SetTextureColorMod(g.texture,color.r,color.g,color.b);
                SDL_SetTextureAlphaMod(g.texture,color.a);
                SDL_RenderTexture(renderer_,g.texture,nullptr,&target);
            }
            x+=g.advance;
        }
    }
    // Lines no wider than `limit`, breaking at spaces and at '\n'.
    std::vector<std::wstring> wrap(std::wstring_view text,int px,float limit,bool bold=false){
        std::vector<std::wstring> lines;
        std::size_t start=0;
        while(start<=text.size()){
            const auto end=text.find(L'\n',start);
            const auto paragraph=text.substr(start,end==std::wstring_view::npos?std::wstring_view::npos:end-start);
            std::wstring line;
            std::size_t at=0;
            while(at<paragraph.size()){
                auto space=paragraph.find(L' ',at);
                if(space==std::wstring_view::npos)space=paragraph.size();
                const std::wstring word(paragraph.substr(at,space-at));
                const std::wstring candidate=line.empty()?word:line+L" "+word;
                if(!line.empty() && width(candidate,px,bold)>limit){
                    lines.push_back(line);
                    line=word;
                }else{
                    line=candidate;
                }
                at=space+1;
            }
            lines.push_back(line);
            if(end==std::wstring_view::npos)break;
            start=end+1;
        }
        return lines;
    }
private:
    struct Glyph {SDL_Texture* texture=nullptr;int width=0,height=0,x_offset=0,y_offset=0;float advance=0;};
    const UiFont& font(bool bold) const{return bold && bold_?bold_:regular_;}
    float ascent(int px,bool bold) const{
        const auto& f=font(bold);
        if(!f)return float(px);
        int ascent_units=0,descent_units=0,gap_units=0;
        stbtt_GetFontVMetrics(&f.info(),&ascent_units,&descent_units,&gap_units);
        return float(ascent_units)*stbtt_ScaleForPixelHeight(&f.info(),float(px));
    }
    const Glyph& glyph(wchar_t c,int px,bool bold){
        const auto key=std::make_tuple(std::uint32_t(c),px,bold);
        const auto found=cache_.find(key);
        if(found!=cache_.end())return found->second;
        Glyph g;
        const auto& f=font(bold);
        if(f){
            const float scale=stbtt_ScaleForPixelHeight(&f.info(),float(px));
            int index=stbtt_FindGlyphIndex(&f.info(),int(c));
            if(!index)index=stbtt_FindGlyphIndex(&f.info(),'?');
            int advance=0,bearing=0;
            stbtt_GetGlyphHMetrics(&f.info(),index,&advance,&bearing);
            g.advance=float(advance)*scale;
            int x0=0,y0=0,x1=0,y1=0;
            stbtt_GetGlyphBitmapBox(&f.info(),index,scale,scale,&x0,&y0,&x1,&y1);
            g.width=x1-x0;
            g.height=y1-y0;
            g.x_offset=x0;
            g.y_offset=y0;
            if(g.width>0 && g.height>0)g.texture=make_texture(f,index,scale,g.width,g.height);
        }
        return cache_.emplace(key,g).first->second;
    }
    // White pixels whose alpha is the glyph's coverage; colour comes from the
    // texture's colour modulation when drawn.
    SDL_Texture* make_texture(const UiFont& f,int index,float scale,int w,int h){
        std::vector<unsigned char> coverage(std::size_t(w)*std::size_t(h));
        stbtt_MakeGlyphBitmap(&f.info(),coverage.data(),w,h,w,scale,scale,index);
        std::vector<std::uint32_t> pixels(coverage.size());
        for(std::size_t n=0;n<coverage.size();++n)pixels[n]=(std::uint32_t(coverage[n])<<24)|0x00FFFFFFu;
        SDL_Texture* texture=SDL_CreateTexture(renderer_,SDL_PIXELFORMAT_ARGB8888,SDL_TEXTUREACCESS_STATIC,w,h);
        if(!texture)return nullptr;
        SDL_UpdateTexture(texture,nullptr,pixels.data(),w*4);
        SDL_SetTextureBlendMode(texture,SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(texture,SDL_SCALEMODE_NEAREST);
        return texture;
    }
    SDL_Renderer* renderer_;
    UiFont regular_,bold_;
    std::map<std::tuple<std::uint32_t,int,bool>,Glyph> cache_;
};
}
