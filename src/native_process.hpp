#pragma once
// Running the build tools (psp_recomp, zig, Python, pspdecrypt) hidden, with
// their output appended to a log. A Command lists the program and its
// arguments; Windows receives it as one command line (paths in quotes, other
// arguments as written, separated by single spaces), Linux as an argv array.
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace kon {
class Command {
public:
    // A program found by path, or by name in PATH on Linux (python3).
    explicit Command(std::filesystem::path program):program_(std::move(program)){}
    // An argument written as is ("--auto", "0x08804000").
    Command& arg(std::string_view text){
        parts_.push_back({std::string(text),{},false});
        return *this;
    }
    // A path: quoted on Windows.
    Command& path(const std::filesystem::path& value){
        parts_.push_back({{},value,true});
        return *this;
    }
    // A path glued to a prefix in one argument: -I<folder>, @<response file>.
    Command& path(std::string_view prefix,const std::filesystem::path& value){
        parts_.push_back({std::string(prefix),value,true});
        return *this;
    }
    // Several arguments separated by spaces ("-O2 -DNDEBUG -std=c++20").
    Command& args(std::string_view text){
        std::size_t at=0;
        while(at<text.size()){
            const auto space=text.find(' ',at);
            const auto end=space==std::string_view::npos?text.size():space;
            if(end>at)arg(text.substr(at,end-at));
            at=end+1;
        }
        return *this;
    }
    const std::filesystem::path& program() const{return program_;}
    // The Windows command line; built on every platform so that
    // native_process_test can check it.
    std::wstring command_line() const{
        std::wstring line=quote(program_);
        for(const auto& part:parts_){
            line+=L" ";
            line+=std::wstring(part.text.begin(),part.text.end());
            if(part.has_path)line+=quote(part.path);
        }
        return line;
    }
    std::vector<std::string> argv() const{
        std::vector<std::string> out{program_.string()};
        for(const auto& part:parts_)out.push_back(part.text+(part.has_path?part.path.string():std::string()));
        return out;
    }
private:
    struct Part {std::string text;std::filesystem::path path;bool has_path=false;};
    static std::wstring quote(const std::filesystem::path& p){return L"\""+p.wstring()+L"\"";}
    std::filesystem::path program_;
    std::vector<Part> parts_;
};

// Runs the command hidden in `cwd`, appending its output to `log` (or
// discarding it when `log` is empty); returns the exit code, -1 when it could
// not be started.
inline int run_command(const Command& command,const std::filesystem::path& cwd,const std::filesystem::path& log){
#ifdef _WIN32
    std::wstring line=command.command_line();
    SECURITY_ATTRIBUTES sa{sizeof sa,nullptr,TRUE};
    HANDLE out=INVALID_HANDLE_VALUE;
    if(!log.empty())out=CreateFileW(log.wstring().c_str(),FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE,&sa,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    STARTUPINFOW si{};
    si.cb=sizeof si;
    si.dwFlags=STARTF_USESHOWWINDOW;
    si.wShowWindow=SW_HIDE;
    if(out!=INVALID_HANDLE_VALUE){
        si.dwFlags|=STARTF_USESTDHANDLES;
        si.hStdOutput=out;
        si.hStdError=out;
        si.hStdInput=GetStdHandle(STD_INPUT_HANDLE);
    }
    PROCESS_INFORMATION pi{};
    const BOOL ok=CreateProcessW(nullptr,line.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW,nullptr,cwd.wstring().c_str(),&si,&pi);
    if(out!=INVALID_HANDLE_VALUE)CloseHandle(out);
    if(!ok)return -1;
    WaitForSingleObject(pi.hProcess,INFINITE);
    DWORD code=1;
    GetExitCodeProcess(pi.hProcess,&code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return int(code);
#else
    const auto arguments=command.argv();
    std::vector<char*> argv;
    for(const auto& a:arguments)argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    const std::string output=log.empty()?std::string("/dev/null"):log.string();
    posix_spawn_file_actions_addopen(&actions,0,"/dev/null",O_RDONLY,0);
    posix_spawn_file_actions_addopen(&actions,1,output.c_str(),O_WRONLY|O_CREAT|O_APPEND,0644);
    posix_spawn_file_actions_adddup2(&actions,1,2);
    // The working folder: spawned through a shell-free chdir in the child.
    const std::string folder=cwd.string();
    posix_spawn_file_actions_addchdir_np(&actions,folder.c_str());
    pid_t pid=0;
    const bool by_name=!command.program().has_parent_path();
    const int started=by_name
        ? posix_spawnp(&pid,arguments[0].c_str(),&actions,nullptr,argv.data(),environ)
        : posix_spawn(&pid,arguments[0].c_str(),&actions,nullptr,argv.data(),environ);
    posix_spawn_file_actions_destroy(&actions);
    if(started!=0)return -1;
    int status=0;
    while(waitpid(pid,&status,0)<0){
        if(errno!=EINTR)return -1;
    }
    if(WIFEXITED(status))return WEXITSTATUS(status);
    return 128+(WIFSIGNALED(status)?WTERMSIG(status):0);
#endif
}
}
