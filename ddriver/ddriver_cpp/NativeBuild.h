#pragma once

#include <string>
#include <vector>

class Context;
bool RunTool(std::vector<std::string> args, const std::string& output, bool verbose);
bool BuildNative(Context& context, std::vector<std::string> args);
