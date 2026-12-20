#include <algorithm>


#include <vector>
#include <string>
#include <iostream>

#include "Context.h"
#include "Utils.h"

void Context::set_verbos(bool v) { verbos_ = v; }
bool Context::verbos() { return verbos_; }

void Context::set_Init_once(bool c) { init_once_ = c; }
bool Context::init_once() { return init_once_; }

void Context::set_arc(bool r)
{
	arc_ = r;
}

bool Context::arc()
{
	return arc_;
}

void Context::set_debug(bool d)
{
	debug_ = d;
}

bool Context::debug()
{
	return debug_;
}

void Context::set_compiler_path(std::string path) {
	compiler_path_ = path;
}
std::string Context::compiler_path() {
	return compiler_path_;
}

void Context::set_cwd(std::string cwd) {
	cwd_ = cwd;
}
std::string Context::cwd() {
	return cwd_;
}

void Context::AddRawImportPath(std::string path) {
	raw_import_paths_.push_back(path);
}
std::vector<std::string>& Context::GetRawImportPaths() {
	return raw_import_paths_;
}

void Context::AddFinalImportPath(std::string path) {
	final_import_paths_.push_back(path);
}
std::vector<std::string>& Context::GetFinalImportPaths() {
	return final_import_paths_;
}

void Context::AddRawInputFile(std::string input_file) {
	raw_input_files_.push_back(input_file);
}
std::vector<std::string>& Context::GetRawInputFiles() {
	return raw_input_files_;
}

void Context::AddFinalInputFile(std::string input_file) {
	final_input_files_.push_back(input_file);

	// input 파일 위치는 기본적으로 import 경로 위치로 등록한다.
	std::string input_path;
	std::string input_filename;
	SplitFilenameAndPath(input_file, input_path, input_filename);
	if (!input_path.empty())
	{
		if (std::find(final_import_paths_.begin(), final_import_paths_.end(), input_path) == final_import_paths_.end())
		{
			final_import_paths_.push_back(input_path);
		}
	}
}
std::vector<std::string>& Context::GetFinalInputFiles() {
	return final_input_files_;
}

void Context::set_raw_output_file(std::string output_file) {
	raw_output_file_ = output_file;

	std::string output_path;
	SplitFilenameAndPath(output_file, output_path, output_filename_);
	/*
	// 경로 분리자가 \ 혹은 / 가 될 수 있으므로 둘중 짧은것을 파일명으로 간주 한다.
	size_t p1 = output_file.find_last_of('\\');
	size_t p2 = output_file.find_last_of('/');
	if (p1 == std::string::npos && 
		p2 != std::string::npos)
	{
		output_filename_ = output_file.substr(p2 + 1);
		return;
	}
	if (p2 == std::string::npos &&
		p1 != std::string::npos)
	{
		output_filename_ = output_file.substr(p1 + 1);
		return;
	}

	if (p1 <= p2) 
		output_filename_ = output_file.substr(p1 + 1);
	else
		output_filename_ = output_file.substr(p2 + 1);
	*/
}
std::string Context::raw_output_file() {
	return raw_output_file_;
}

void Context::set_final_output_file(std::string output_file) {
	final_output_file_ = output_file;
}
std::string Context::final_output_file() {
	return final_output_file_;
}

std::string Context::output_filename() {
	return output_filename_;
}