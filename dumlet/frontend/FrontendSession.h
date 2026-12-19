#pragma once

#include "AstBuilder.h"
#include "Diagnostic.h"
#include "Token.h"
#include "../ASTContext.h"

namespace dumlet {
class FrontendSession {
    friend class Parser;
    enum class State { Loading, Complete, Failed };
    SourceManager sources_;
    Diagnostics diagnostics_;
    ASTContext& context_;
    AstBuilder builder_;
    unsigned closure_count_ = 0;
    unsigned import_depth_ = 0;
    bool parse_only_;
    std::unordered_map<std::string, State> files_;

    void Import(const Token& name);
    void ParseFile(const std::string& filename, const std::string& name, SourceSpan origin);
public:
    explicit FrontendSession(ASTContext& context, bool parse_only)
        : context_(context), parse_only_(parse_only) {}
    const SourceManager& Sources() const { return sources_; }
    bool Parse(const std::vector<std::string>& inputs);
    bool DumpTokens(const std::string& filename);
};
}
