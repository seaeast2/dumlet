#include "stdafx.h"
#include "ASTContext.h"
#include "Sema.h"
#include "ASTPrinter.h"
#include "QBEIRGen.h"
#include "frontend/FrontendSession.h"
#include "frontend/AstDump.h"

int main(int argc, char** argv) {
    dumlet::ASTContext context;
    bool verbose = false, init_once = false;
    bool parse_only = false, dump_ast = false, dump_tokens = false;
    std::vector<std::string> inputs;
    std::string output;
    for (int i = 1; i < argc; ++i) {
        const std::string arg(argv[i]);
        if (arg == "-o" || arg == "-I") {
            if (++i == argc || !*argv[i]) {
                std::cerr << "Error: missing argument for " << arg << '\n';
                return 1;
            }
            if (arg == "-o") output = argv[i];
            else context.AddImportPath(argv[i]);
        } else if (arg == "-v") verbose = true;
        else if (arg == "-init_once") init_once = true;
        else if (arg == "-d") context.set_debug_enabled(true);
        else if (arg == "-r") context.set_arc_enabled(true);
        else if (arg == "--parse-only") parse_only = true;
        else if (arg == "--dump-ast") dump_ast = true;
        else if (arg == "--dump-tokens") dump_tokens = true;
        else if (!arg.empty() && arg.front() == '-') {
            std::cerr << "Error: unknown option " << arg << '\n';
            return 1;
        } else inputs.push_back(arg);
    }
    if (inputs.empty() || (dump_tokens && (inputs.size() != 1 || dump_ast || parse_only))) {
        std::cerr << "Usage: dumlet [-I dir] [-r] [-d] [-init_once] [-v] "
                     "(-o out.ssa | --parse-only | --dump-ast) file.cs ...\n"
                     "       dumlet --dump-tokens file.cs\n";
        return 1;
    }

    // Spans in the AST and its clones refer to files owned by this session.
    dumlet::FrontendSession frontend(context, parse_only || dump_ast);
    try {
        if (dump_tokens) return frontend.DumpTokens(inputs.front()) ? 0 : 1;
        if (!frontend.Parse(inputs)) return 1;
        if (dump_ast) dumlet::DumpAst(context, std::cout);
        if (parse_only || dump_ast) return 0;

        if (output.empty()) {
            std::cerr << "Error: no output file specified\n";
            return 1;
        }
        dumlet::GenericsInstantiator generics(&context);
        if (!generics.Instantiate() || context.has_error()) return 1;
        context.CreateGlobalVarInitFunc(init_once);
        dumlet::Sema sema(&context);
        if (sema.Analyze() == dumlet::EResult::eError || context.has_error()) return 1;

        if (verbose) {
            std::cout << "= AST ==================\n";
            dumlet::ASTPrinter printer;
            printer.Print(&context);
        }
        dumlet::QBEIRGen ir(&sema);
        ir.Generate();
        if (context.has_error()) return 1;
        std::ofstream out(output);
        out << ir.GetTypeStream().str() << '\n' << ir.GetIRStream().str()
            << '\n' << ir.GetGlobalStream().str() << '\n';
        out.close();
        if (!out) {
            std::cerr << "Error: cannot write " << output << '\n';
            return 1;
        }
        std::string obj = ExtractFilename(output) + ".obj.json";
        ir.WriteDebugInfo(obj);
        if (verbose) std::cout << "End !!!!\n";
        return 0;
    } catch (const dumlet::DumletException& error) {
        error.Report();
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
    }
    return 1;
}
