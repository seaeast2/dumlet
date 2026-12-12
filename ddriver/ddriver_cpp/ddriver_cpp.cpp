// ddriver_cpp.cpp : 이 파일에는 'main' 함수가 포함됩니다. 거기서 프로그램 실행이 시작되고 종료됩니다.
//

#include <iostream>

#include <vector>
#include <direct.h>
#include <process.h>
#include <cstdio>
#include <fstream>
#include <utility>
#include <stdlib.h>

#include "Context.h"
#include "Utils.h"

#define MAX_PATH 512

/*

* 기본 import 검색위치
     1. 컴파일러 위치
     2. 작업 디렉토리 위치

* 기본 input 파일 검색 위치
    * 만약 input 파일이 절대 경로를 가지고 있다면 절대 경로 그대로 놔둔다.
    * 상대경로를 가지고 있다면
        * 우선 작업 디렉토리를 기준으로 상대경로를 검색하여 파일을 찾는다.
        * 위의 작업이 실패하면 컴파일러 위치를 기준으로 상대경로를 검색하여 파일을 찾는다.
        * 위의 작업이 실패하면 사용자가 import
 
* 기본 output 파일 위치
    * 만약 oupput 파일이 절대 경로를 가지고 있으면 절대 경로로 정한다.
    * 만약 상대경로를 가지고 있다면, 현재 작업 디렉토리를 기준으로 한다.
*/



/*
* 목적 : import path 를 생성한다.
*   사용자가 지정한 import 경로는 절대경로이거나 상대경로 일 수 있다.
*   상대경로면 기준이 무엇인지 모호하다. 따라서 최대한 가능한 조합을 모두 생성한다.
*       - import path 조합 : (컴파일러 위치, 작업 디렉토리) x import 상대경로
*/
void MakeImportPaths(Context& context) {
    for (auto raw_import_path : context.GetRawImportPaths()) 
    {
        if (IsAbsolutePath(raw_import_path))
        {// 절대 경로면 별다른 처리 없이 final import path 에 입력
            if (IsPathExist(raw_import_path))// 해당 경로가 실재 존재하는지 검사
                context.AddFinalImportPath(raw_import_path);
        }
        else
        {// 상대경로면 컴파일러 위치, 작업 디렉토리 기준으로 경로의 존재 유무 검사
            std::string comp_base_path = context.compiler_path() + "\\" + RemovePrefix(raw_import_path);
            if (IsPathExist(comp_base_path))
                context.AddFinalImportPath(comp_base_path);

            std::string cwd_base_path = context.cwd() + "\\" + RemovePrefix(raw_import_path);
            if (IsPathExist(cwd_base_path))
                context.AddFinalImportPath(cwd_base_path);
        }
    }
}

/*
* 목적 : input 파일의 완전한 경로를 추가한다.
*/
bool MakeInputFilePaths(Context& context) {
    for (const auto& input : context.GetRawInputFiles()) {
        std::vector<std::string> candidates;
        if (IsAbsolutePath(input)) candidates.push_back(input);
        else {
            const auto relative = RemovePrefix(input);
            candidates.push_back(AdjustedInputFilePath(context.compiler_path(), relative));
            candidates.push_back(AdjustedInputFilePath(context.cwd(), relative));
            for (const auto& dir : context.GetFinalImportPaths())
                candidates.push_back(AdjustedInputFilePath(dir, relative));
        }
        bool found = false;
        for (auto& path : candidates) {
            if (!IsPathExist(path)) continue;
            context.AddFinalInputFile(path);
            found = true;
            break;
        }
        if (!found) {
            std::cerr << "Cannot open input file " << input << '\n';
            return false;
        }
    }
    return !context.GetRawInputFiles().empty();
}

void MakeOutputFilePath(Context& context)
{
    if (IsAbsolutePath(context.raw_output_file()))
    {
        context.set_final_output_file(context.raw_output_file());
    }
    else
    {
        std::string output_pathfile = AdjustedInputFilePath(context.cwd(), RemovePrefix(context.raw_output_file()));
        context.set_final_output_file(output_pathfile);
    }
}

// The Windows CRT joins spawn arguments into a command line. Quote path
// arguments with spaces, including any backslashes before the closing quote.
static std::string QuoteArgument(const std::string& value)
{
    if (value.find_first_of(" \t") == std::string::npos && !value.empty())
        return value;
    const auto last = value.find_last_not_of('\\');
    const auto trailing = last == std::string::npos ? value.size() : value.size() - last - 1;
    return "\"" + value + std::string(trailing, '\\') + "\"";
}

static bool RunTool(std::vector<std::string> args, const std::string& output, bool verbose)
{
    const auto program = args.front();
    std::vector<const char*> argv;
    for (auto& arg : args) {
        if (arg.find('"') != std::string::npos) {
            std::cerr << "Invalid quote in path\n";
            return false;
        }
        arg = QuoteArgument(arg);
        argv.push_back(arg.c_str());
        if (verbose) std::cout << arg << ' ';
    }
    if (verbose) std::cout << std::endl;
    argv.push_back(nullptr);
    const auto status = _spawnv(_P_WAIT, program.c_str(), argv.data());
    if (status != 0) {
        std::cerr << program << " failed (" << status << ")\n";
        return false;
    }
    std::ifstream artifact(output, std::ios::binary | std::ios::ate);
    if (!artifact || artifact.tellg() <= 0) {
        std::cerr << "Missing or empty output " << output << '\n';
        return false;
    }
    return true;
}

bool RunDumlet(Context& context)
{
    std::vector<std::string> args{context.compiler_path() + "\\dumlet.exe"};
    if (context.verbos()) args.push_back("-v");
    if (context.init_once()) args.push_back("-init_once");
    if (context.arc()) args.push_back("-r");
    if (context.debug()) args.push_back("-d");
    for (const auto& path : context.GetFinalImportPaths()) {
        args.push_back("-I");
        args.push_back(path);
    }
    for (const auto& file : context.GetFinalInputFiles())
        args.push_back(file);
    const auto output = context.final_output_file() + ".ssa";
    args.push_back("-o");
    args.push_back(output);
    return RunTool(std::move(args), output, context.verbos());
}

bool RunQBE(Context& context)
{
    std::vector<std::string> args{context.compiler_path() + "\\qbe.exe"};
    if (context.debug()) args.push_back("-g");
    const auto output = context.final_output_file() + ".vm";
    args.push_back("-o");
    args.push_back(output);
    args.push_back(context.final_output_file() + ".ssa");
    const bool existed = IsPathExist(output);
    if (RunTool(std::move(args), output, context.verbos())) return true;
    // QBE can fail after emitting a prefix of the program. Discard a new
    // incomplete file, leaving any path that predated this invocation alone.
    if (!existed) std::remove(output.c_str());
    return false;
}

int main(int argc, char* argv[])
{
    Context context;
    char buf[MAX_PATH];

    // 컴파일러 경로 얻기 (dl.exe 위치에 dumlet.exe, qbe.exe 가 항상 같이 있다고 가정)
    std::string dl_fullpath = argv[0];
    std::string dl_path, dl_filename;
    SplitFilenameAndPath(dl_fullpath, dl_path, dl_filename);
    context.set_compiler_path(dl_path);

    // 현재 작업 디렉토리 얻기
    if (_getcwd(buf, sizeof(buf)) == NULL) {
        std::cerr << "현재 작업 디렉토리를 가져올 수 없습니다." << std::endl;
        return 1;
    }
    context.set_cwd(buf);

    // 현재 작업 디렉토리와 실행파일이 같은곳에 있는경우, 컴파일러 경로가 빈문자열이 될 수 있는데,
    // 이때 현재 작업디렉토리와 같은 위치로 맞추어 준다.
    if (context.compiler_path().empty())
        context.set_compiler_path(context.cwd());

    if (argc == 1)
    {
        std::cout << "Usage : " << std::endl;
        std::cout << "      dl.exe [-v] [-c] [-r] [-d] [-I import_path] input -o output" << std::endl;
        std::cout << "          -v : verbose" << std::endl;
        std::cout << "          -c : init once" << std::endl;
        std::cout << "          -I : import path" << std::endl;
        std::cout << "          -r : automatic reference counting" << std::endl;
        std::cout << "          -d : emit debug information for ddb" << std::endl;
        return 0;
    }


    // 옵션 처리
    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        if ((arg == "-o" || arg == "-I") && i + 1 == argc) {
            std::cerr << "Missing argument for " << arg << '\n';
            return 1;
        }
        if (arg == "-v") { // 장황하게 출력
            context.set_verbos(true);
        }
        else if (arg == "-c") { // 한번만 초기화
            context.set_Init_once(true);
        }
        else if (arg == "-I") { // 추가 파일 탐색 위치
            if (i + 1 < argc) {
                std::string import_path = argv[i + 1];
                context.AddRawImportPath(import_path);
                i++;
            }
        }
        else if (arg == "-o") { // 원시 출력파일
            if (i + 1 < argc) {
                std::string output_file = argv[i + 1];
                context.set_raw_output_file(output_file);
                i++;
            }
        }
        else if (arg == "-r") { // arc
            context.set_arc(true);
        }
        else if (arg == "-d") { // 디버그
            context.set_debug(true);
        }
        else { // 원시 입력파일
            context.AddRawInputFile(arg);
        }
    }

    // 가능한 import 경로 생성
    MakeImportPaths(context);

    // Input file들의 절대 경로 생성
    if (context.raw_output_file().empty() || !MakeInputFilePaths(context)) {
        std::cerr << "dl.exe requires input files and -o output\n";
        return 1;
    }

    // output 파일의 절대 경로 생성
    MakeOutputFilePath(context);

    if (context.verbos())
    {
        for (auto raw_import_path : context.GetRawImportPaths())
            std::cout << "raw import path : " << raw_import_path << std::endl;

        for (auto import_path : context.GetFinalImportPaths())
            std::cout << "import path : " << import_path << std::endl;

        for (auto input_file : context.GetFinalInputFiles())
            std::cout << "input file : " << input_file << std::endl;

        std::cout << "output file : " << context.final_output_file() << std::endl;
    }

    // 컴파일러 실행
    if (!RunDumlet(context))
        return 1;

    // qbe 실행
    return RunQBE(context) ? 0 : 1;
}
