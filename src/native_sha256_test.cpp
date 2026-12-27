// SHA-256 of memory blocks (native_sha256.hpp) against the FIPS 180-4 examples.
#include "native_sha256.hpp"
#include <cstdio>
#include <string>

int main(){
    int failures=0;
    const auto check=[&](const std::string& input,const char* expected){
        const auto got=kon::sha256_hex(input.data(),input.size());
        if(got!=expected){
            ++failures;
            std::printf("FAIL sha256(%zu bytes)=%s\n",input.size(),got.c_str());
        }
    };
    check("","e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    check("abc","ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    check("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq","248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    check(std::string(1000000,'a'),"cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    if(failures)return 1;
    std::printf("PASS native_sha256_test\n");
    return 0;
}
