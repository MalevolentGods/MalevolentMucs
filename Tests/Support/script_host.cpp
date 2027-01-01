// script_host.cpp - runs the shell script stored behind this program (Windows
// tests only, see script.h). Uses the sh.exe that comes with Git.
#include "Platform/win_launch.h"
#include "Tests/Support/script.h"

#include <cstdio>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    wchar_t self[32768];
    GetModuleFileNameW(nullptr, self, 32768);
    std::string all;
    {
        std::ifstream f(self, std::ios::binary);
        all.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    }
    // The mark also appears in this program's own data.
    const std::string mark = mm::test::kScriptMark;
    const auto at = all.rfind(mark);
    if (at == std::string::npos) return 126;

    // sh gets the text as an argument, so that stdin stays free for the script.
    std::vector<std::string> args{"-c", "PATH=/usr/bin:$PATH\n" + all.substr(at + mark.size()), argv[0]};
    for (int i = 1; i < argc; ++i) args.push_back(argv[i]);
    HANDLE std_handles[3] = {GetStdHandle(STD_INPUT_HANDLE), GetStdHandle(STD_OUTPUT_HANDLE), GetStdHandle(STD_ERROR_HANDLE)};
    for (HANDLE h : std_handles) SetHandleInformation(h, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    mm::win::Child sh;
    if (mm::win::launch(MM_TEST_SH, args, std_handles[0], std_handles[1], std_handles[2], sh) != 0) return 127;
    WaitForSingleObject(sh.process.h, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(sh.process.h, &code);
    return static_cast<int>(code);
}
