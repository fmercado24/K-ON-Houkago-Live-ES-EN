#pragma once
// Text for the game's on-screen keyboard (sceUtilityOsk). The game asks for
// the user name of ¡Conectar! in full-width forms (upper-case letters, kana
// and Japanese symbols: input type 0x5A00) and offers a default name written
// in them, with the long vowel mark. The Spanish and English language packs
// reuse the full-width symbol and kana cells for their own letters, so only
// letters, digits and spaces keep their look there (seen in game: the
// full-width hyphen drew " ;", the question mark " N", the long vowel "Ha").
//
// The PC text box shows plain letters; what the player types becomes what
// the game can draw in the language it runs in.
#include <string>
namespace kon::osk {
inline constexpr wchar_t kIdeographicSpace=0x3000;
inline constexpr wchar_t kLongVowel=0x30FC;
// '!'..'~' plus this offset are their full-width forms (U+FF01..U+FF5E).
inline constexpr wchar_t kFullWidthOffset=0xFEE0;

// Upper-case Latin letter without its accent (plain, full-width or
// Latin-1), or 0 when `c` is not one.
inline wchar_t plain_letter(wchar_t c){
    if(c>=0xFF21 && c<=0xFF3A)return wchar_t(c-kFullWidthOffset);
    if(c>=0xFF41 && c<=0xFF5A)return wchar_t(c-kFullWidthOffset-(L'a'-L'A'));
    if(c>=L'A' && c<=L'Z')return c;
    if(c>=L'a' && c<=L'z')return wchar_t(c-(L'a'-L'A'));
    if(c==0x00FF)return L'Y';
    if(c<0x00C0 || c>0x00FF)return 0;
    // U+00C0..U+00DF, and the same letters in lower case 0x20 higher;
    // '*' marks the signs and letters with no plain form (×, ÷, Þ).
    constexpr char kLatin1[]="AAAAAAACEEEEIIIIDNOOOOO*OUUUUY*S";
    const char letter=kLatin1[(c-0x00C0)&0x1F];
    return letter=='*'?0:wchar_t(letter);
}

inline bool full_width_digit(wchar_t c){return c>=0xFF10 && c<=0xFF19;}

// What the PC text box shows for the game's text: full-width letters,
// digits and signs as plain ones, the ideographic space as a space, and
// (outside Japanese, where it cannot be drawn) the long vowel mark as '-'.
inline std::wstring to_display(const std::wstring& game_text,bool japanese){
    std::wstring out;
    for(const wchar_t c:game_text){
        if(c>=0xFF01 && c<=0xFF5E)out+=wchar_t(c-kFullWidthOffset);
        else if(c==kIdeographicSpace)out+=L' ';
        else if(c==kLongVowel && !japanese)out+=L'-';
        else out+=c;
    }
    return out;
}

// What the game receives for what the player typed: letters (accents
// removed) and digits in full width and upper case, spaces as ideographic
// spaces, nothing at either end. In Japanese, also '-' as the long vowel
// mark, other signs in full width, and kana and Japanese symbols as typed;
// in the other languages everything else is left out.
inline std::wstring to_game(const std::wstring& typed,bool japanese){
    std::wstring out;
    for(const wchar_t c:typed){
        if(const wchar_t letter=plain_letter(c))out+=wchar_t(letter+kFullWidthOffset);
        else if(c>=L'0' && c<=L'9')out+=wchar_t(c+kFullWidthOffset);
        else if(full_width_digit(c))out+=c;
        else if(c==L' ' || c==kIdeographicSpace)out+=kIdeographicSpace;
        else if(!japanese)continue;
        else if(c==L'-')out+=kLongVowel;
        else if(c>L' ' && c<=L'~')out+=wchar_t(c+kFullWidthOffset);
        else if(c>=kIdeographicSpace)out+=c;
    }
    const auto first=out.find_first_not_of(kIdeographicSpace);
    if(first==std::wstring::npos)return {};
    const auto last=out.find_last_not_of(kIdeographicSpace);
    return out.substr(first,last-first+1);
}
}
