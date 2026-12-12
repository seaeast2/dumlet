#include "../stdafx.h"
#include "FrontendSession.h"
#include "Lexer.h"
#include "Parser.h"
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

namespace dumlet {

static bool ReadSource(const std::string& filename, std::string& contents) {
    std::ifstream input(filename, std::ios::binary);
    if (!input) return false;
    contents.assign(std::istreambuf_iterator<char>(input), {});
    return !input.bad();
}

bool FrontendSession::Parse(const std::vector<std::string>& inputs) {
    for (const auto& path : inputs) {
        const auto name = ExtractFilename(GetFilename(path));
        ParseFile(path, name, {});
    }
    if (diagnostics_.Count() || context_.has_error()) return false;
    if (!parse_only_) builder_.Commit();
    return true;
}

void FrontendSession::Import(const Token& name) {
    // Register the module before recursing so mutually importing files terminate.
    if (files_.count(name.text)) return;
    if (import_depth_ >= 128) {
        diagnostics_.Error(name.span, "import nesting limit exceeded");
        return;
    }
    const auto filename = name.text + ".dum";
    const auto path = context_.FindImportFile(filename);
    if (path.empty()) {
        files_[name.text] = State::Failed;
        std::string message = "cannot find import '" + filename + "'";
        const auto& paths = context_.GetImportPaths();
        if (paths.empty()) message += " (no -I directories)";
        for (const auto& dir : paths) message += "\n  searched " + dir;
        diagnostics_.Error(name.span, message);
        return;
    }
    ++import_depth_;
    ParseFile(path, name.text, name.span);
    --import_depth_;
}

void FrontendSession::ParseFile(const std::string& path, const std::string& name, SourceSpan origin) {
    if (!files_.emplace(name, State::Loading).second) return;
    std::string contents;
    if (!ReadSource(path, contents)) {
        diagnostics_.Error(origin, "cannot open '" + path + "'");
        files_[name] = State::Failed;
        return;
    }
    context_.AddImportFile(GetFilename(path));
    const auto before = diagnostics_.Count();
    const auto& file = sources_.Add(path, std::move(contents));
    auto tokens = Lexer(file, diagnostics_).Scan();
    if (before == diagnostics_.Count()) {
        Parser parser(*this, file, tokens);
        parser.ParseCompilationUnit();
    }
    files_[name] = before == diagnostics_.Count() ? State::Complete : State::Failed;
}

bool FrontendSession::DumpTokens(const std::string& path) {
    std::string contents;
    if (!ReadSource(path, contents)) {
        diagnostics_.Error({}, "cannot open '" + path + "'");
        return false;
    }
    const auto& file = sources_.Add(path, std::move(contents));
    auto tokens = Lexer(file, diagnostics_).Scan();
    rapidjson::StringBuffer buf;
    rapidjson::Writer<rapidjson::StringBuffer> writer(buf);
    writer.StartArray();
    for (const auto& token : tokens) {
        writer.StartObject();
        writer.Key("kind"); writer.String(TokenKindName(token.kind));
        writer.Key("text"); writer.String(token.text.data(), static_cast<rapidjson::SizeType>(token.text.size()));
        writer.Key("line"); writer.Uint64(token.span.Line());
        writer.Key("column"); writer.Uint64(token.span.Column());
        writer.EndObject();
    }
    writer.EndArray();
    std::cout << buf.GetString() << '\n';
    return diagnostics_.Count() == 0;
}
}
