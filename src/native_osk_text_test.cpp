#include "native_osk_text.hpp"
#include <iostream>
#include <stdexcept>
#include <string>
// The user name typed on PC becomes what the game can draw: full-width
// upper-case letters and digits everywhere, kana and signs only in Japanese.
using namespace kon::osk;
static void check(bool ok,const char* what){if(!ok)throw std::runtime_error(what);}
int main(){try{
    // The game's default name: full-width K, long vowel mark, O, N.
    const std::wstring default_name{0xFF2B,0x30FC,0xFF2F,0xFF2E};
    check(to_display(default_name,false)==L"K-ON","Default name shown with plain letters");
    check(to_display(default_name,true)==std::wstring{L'K',0x30FC,L'O',L'N'},"Japanese keeps the long vowel mark");
    check(to_game(L"K-ON",false)==std::wstring{0xFF2B,0xFF2F,0xFF2E},"Without Japanese the dash is left out");
    check(to_game(to_display(default_name,true),true)==default_name,"Japanese: the default name comes back unchanged");
    check(to_game(L"pepe",false)==std::wstring{0xFF30,0xFF25,0xFF30,0xFF25},"Lower case becomes full-width upper case");
    check(to_game(L"\u00D1o\u00F1o",false)==std::wstring{0xFF2E,0xFF2F,0xFF2E,0xFF2F},"Accents and tildes removed");
    check(to_game(L"Zo\u00EB \u00FF",false)==std::wstring{0xFF3A,0xFF2F,0xFF25,0x3000,0xFF39},"Diaeresis and space");
    check(to_game(L"Ana 12",false)==std::wstring{0xFF21,0xFF2E,0xFF21,0x3000,0xFF11,0xFF12},"Digits in full width");
    check(to_game(L"  A!? ",false)==std::wstring{0xFF21},"Signs left out, spaces trimmed");
    check(to_game(L"A!",true)==std::wstring{0xFF21,0xFF01},"Japanese keeps signs in full width");
    check(to_game(std::wstring{0x3042,0x30A2},true)==std::wstring{0x3042,0x30A2},"Japanese keeps kana");
    check(to_game(std::wstring{0x3042,0x30A2},false).empty(),"Kana left out of the other languages");
    check(to_game(L"\u00D7\u00F7",false).empty(),"Signs of Latin-1 are not letters");
    check(to_game(std::wstring{0xFF41,0xFF3A,0xFF10},false)==std::wstring{0xFF21,0xFF3A,0xFF10},"Full-width input kept, in upper case");
    std::cout<<"PASS: on-screen keyboard text for the user name\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}}
