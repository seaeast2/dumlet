#pragma once

#include <rapidjson/prettywriter.h>
#include <rapidjson/stringbuffer.h>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace dumlet::backend::lowering {

// Only used during compilation. Pinned user slots occupy the leading words
// of the debug frame. Temporary values and saved registers follow them.
struct DebugVariable {
    std::string name, type;
    int offset;
    unsigned declarationLine;
};

struct DebugFunction {
    std::string file, name, symbol, returnType;
    std::vector<DebugVariable> params, locals;
    std::set<unsigned> lines;
};

inline std::string debugObject(ASTContext& context, const std::vector<DebugFunction>& functions) {
    rapidjson::StringBuffer buffer;
    rapidjson::PrettyWriter<rapidjson::StringBuffer> out(buffer);
    auto text = [&](const std::string& value) { out.String(value.c_str()); };
    auto variables = [&](const std::vector<DebugVariable>& list) {
        out.StartArray();
        for (const auto& var : list) {
            out.StartObject();
            out.Key(".type"); text(var.type);
            out.Key(".name"); text(var.name);
            out.Key("offset"); out.Int(var.offset);
            out.Key("line"); out.Uint(var.declarationLine);
            out.EndObject();
        }
        out.EndArray();
    };

    out.StartObject();
    out.Key("type_infos"); out.StartObject();
    std::set<std::string> arrays;
    for (auto* array : context.GetArrayTypes()) {
        const auto base = array->GetOriginTy()->GetName();
        auto name = base;
        for (int dim = 0; dim < array->GetDimension(); ++dim) name += "[]";
        if (!arrays.insert(name).second) continue;
        out.Key(name.c_str()); out.StartArray();
        out.StartObject(); out.Key(".type"); text("array"); out.EndObject();
        out.StartObject(); out.Key(".name"); text(name); out.EndObject();
        out.StartObject(); out.Key("base"); text(base); out.EndObject();
        out.StartObject(); out.Key("depth"); out.Int(array->GetDimension()); out.EndObject();
        out.EndArray();
    }
    for (auto* cd : context.GetClassDecls()) {
        out.Key(cd->GetName().c_str()); out.StartObject();
        out.Key(".type"); text("class");
        out.Key(".name"); text(cd->GetName());
        for (auto* field : cd->GetAllFields()) {
            out.Key(field->GetName().c_str());
            text(field->GetType()->GetName());
        }
        out.EndObject();
    }
    out.EndObject();

    std::map<std::string, std::vector<const DebugFunction*>> files;
    for (auto& function : functions) files[function.file].push_back(&function);
    out.Key("debug_infos"); out.StartObject();
    for (const auto& file : files) {
        out.Key(file.first.c_str()); out.StartObject();
        for (auto* fn : file.second) {
            out.Key(fn->symbol.c_str()); out.StartObject();
            out.Key(".type"); text("function");
            out.Key(".name"); text(fn->name);
            out.Key(".mangled_name"); text(fn->symbol);
            out.Key("return_type"); text(fn->returnType);
            out.Key("params"); variables(fn->params);
            out.Key("locals"); variables(fn->locals);
            out.Key("line_infos"); out.StartObject();
            for (unsigned line : fn->lines) {
                out.Key(std::to_string(line).c_str());
                out.StartArray(); out.EndArray();
            }
            out.Key("lines"); out.StartArray();
            for (unsigned line : fn->lines) out.Uint(line);
            out.EndArray();
            out.EndObject();
            out.EndObject();
        }
        out.EndObject();
    }
    out.EndObject();
    out.EndObject();
    return {buffer.GetString(), buffer.GetSize()};
}

}
