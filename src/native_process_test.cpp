// Commands of the game build (native_process.hpp): on Windows they must stay
// exactly the command lines the launcher has always run; on Linux they run
// without a shell, with the output appended to the log.
#include "native_process.hpp"
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>

namespace {
int failures = 0;

void expect(bool ok, const char* what) {
    if (ok) return;
    ++failures;
    std::printf("FAIL %s\n", what);
}

std::wstring quoted(const std::filesystem::path& p) {
    return L"\"" + p.wstring() + L"\"";
}

// The strings native_build.hpp and native_install.hpp built before Command.
void windows_command_lines() {
    const std::filesystem::path zig = "C:/Juegos/K On/recomp/zig/zig.exe";
    const std::filesystem::path corpus = "C:/Juegos/K On/recomp_cache/corpus";
    const std::filesystem::path include = "C:/Juegos/K On/recomp/include";
    const std::filesystem::path source = "C:/Juegos/K On/recomp_cache/corpus/generated_unit_1.cpp";
    const std::filesystem::path object = "C:/Juegos/K On/recomp_cache/obj/generated_unit_1.o";
    const std::wstring flags = L"-target x86_64-windows-gnu -O2 -DNDEBUG -std=c++20 -fno-sanitize=undefined -g0";
    kon::Command compile(zig);
    compile.arg("c++").args("-target x86_64-windows-gnu -O2 -DNDEBUG -std=c++20 -fno-sanitize=undefined -g0")
        .path("-I", corpus).arg("-isystem").path(include).arg("-c").path(source).arg("-o").path(object);
    expect(compile.command_line() == quoted(zig) + L" c++ " + flags + L" -I" + quoted(corpus) + L" -isystem " + quoted(include)
               + L" -c " + quoted(source) + L" -o " + quoted(object),
           "compile command line");

    const std::filesystem::path rsp = "C:/Juegos/K On/recomp_cache/link.rsp";
    const std::filesystem::path staging = "C:/Juegos/K On/bin/game.new.exe";
    kon::Command link(zig);
    link.arg("c++").args("-target x86_64-windows-gnu").arg("-O2").path("@", rsp).arg("-o").path(staging);
    expect(link.command_line() == quoted(zig) + L" c++ -target x86_64-windows-gnu -O2 @" + quoted(rsp) + L" -o " + quoted(staging),
           "link command line");

    const std::filesystem::path recomp = "C:/Juegos/K On/recomp/psp_recomp.exe";
    const std::filesystem::path elf = "C:/Juegos/K On/analysis/executables/pkon.elf";
    kon::Command translate(recomp);
    translate.path(elf).arg("--auto").path(corpus).arg("0x08804000").arg("16384");
    expect(translate.command_line() == quoted(recomp) + L" " + quoted(elf) + L" --auto " + quoted(corpus) + L" 0x08804000 16384",
           "psp_recomp command line");

    const std::filesystem::path python = "C:/Juegos/K On/recomp/python/python.exe";
    const std::filesystem::path script = "C:/Juegos/K On/recomp/langpack/tools/kon_langpack.py";
    const std::filesystem::path std_cpk = "C:/Juegos/K On/analysis/extracted/jp/PSP_GAME/USRDIR/std.cpk";
    const std::filesystem::path out = "C:/Juegos/K On/assets/locales/es.new/std.cpk";
    const std::filesystem::path translation = "C:/Juegos/K On/recomp/langpack/translation";
    kon::Command pack(python);
    pack.arg("-I").path(script).arg("--std").path(std_cpk).arg("--lang").arg("es").arg("--out").path(out)
        .arg("--elf").path(elf).arg("--translation").path(translation);
    expect(pack.command_line() == quoted(python) + L" -I " + quoted(script) + L" --std " + quoted(std_cpk) + L" --lang es --out "
               + quoted(out) + L" --elf " + quoted(elf) + L" --translation " + quoted(translation),
           "language pack command line");

    const std::filesystem::path tool = "C:/Juegos/K On/tools/pspdecrypt.exe";
    const std::filesystem::path eboot = "C:/Juegos/K On/analysis/extracted/jp/PSP_GAME/SYSDIR/EBOOT.BIN";
    kon::Command decrypt(tool);
    decrypt.path(eboot).arg("-o").path(elf);
    expect(decrypt.command_line() == L"\"" + tool.wstring() + L"\" \"" + eboot.wstring() + L"\" -o \"" + elf.wstring() + L"\"",
           "pspdecrypt command line");

    kon::Command spaced("tool");
    spaced.args("  -a  -b ");
    expect(spaced.command_line() == L"\"tool\" -a -b", "repeated spaces are one separator");
}

#ifndef _WIN32
std::string read(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void linux_runs() {
    const auto folder = std::filesystem::temp_directory_path() / ("kon_process_test_" + std::to_string(::getpid()));
    std::filesystem::create_directories(folder / "work dir");
    const auto log = folder / "build log.txt";
    {
        std::ofstream first(log);
        first << "start\n";
    }

    kon::Command shell("sh");
    shell.arg("-c").arg("pwd; echo \"$1\"; echo err >&2; exit 3").arg("sh").path(folder / "a b");
    expect(shell.argv().size() == 5, "argv keeps paths with spaces whole");
    expect(kon::run_command(shell, folder / "work dir", log) == 3, "exit code returned");
    const auto text = read(log);
    expect(text.rfind("start\n", 0) == 0, "log is appended to");
    expect(text.find((folder / "work dir").string() + "\n") != std::string::npos, "runs in the given folder");
    expect(text.find((folder / "a b").string() + "\n") != std::string::npos, "path argument passed as one argument");
    expect(text.find("err\n") != std::string::npos, "standard error goes to the log");

    kon::Command silent("/bin/sh");
    silent.arg("-c").arg("exit 0");
    expect(kon::run_command(silent, folder, {}) == 0, "runs without a log");

    kon::Command missing(folder / "no such program");
    expect(kon::run_command(missing, folder, log) == -1, "missing program reports -1");

    std::error_code ignore;
    std::filesystem::remove_all(folder, ignore);
}
#endif
} // namespace

int main() {
    windows_command_lines();
#ifndef _WIN32
    linux_runs();
#endif
    if (failures) return 1;
    std::printf("PASS native_process_test\n");
    return 0;
}
