#pragma once

class Context
{
private:
	bool verbos_ = false;
	bool init_once_ = false;
	bool arc_ = false;
	bool debug_ = false;

	std::string compiler_path_; // 컴파일러 경로
	std::string cwd_; // 현재 작업 디렉토리 (current working directory)

	std::vector<std::string> raw_import_paths_; // 원시 import 경로들
	std::vector<std::string> final_import_paths_; // 컴파일러 경로, 현재 작업 디렉토리 x 원시 import 경로를 조합한 최종 import 경로들

	std::vector<std::string> raw_input_files_;
	std::vector<std::string> final_input_files_;

	std::string raw_output_file_; // 상대 주소 가능
	std::string final_output_file_; // full path 포함
	std::string output_filename_;

public:
	Context() {}
	~Context() {}

	void set_verbos(bool v);
	bool verbos();

	void set_Init_once(bool c);
	bool init_once();

	void set_arc(bool r);
	bool arc();

	void set_debug(bool d);
	bool debug();

	void set_compiler_path(std::string path);
	std::string compiler_path();

	void set_cwd(std::string cwd);
	std::string cwd();

	void AddRawImportPath(std::string path);
	std::vector<std::string>& GetRawImportPaths();

	void AddFinalImportPath(std::string path);
	std::vector<std::string>& GetFinalImportPaths();

	void AddRawInputFile(std::string input_file);
	std::vector<std::string>& GetRawInputFiles();
	
	void AddFinalInputFile(std::string input_file);
	std::vector<std::string>& GetFinalInputFiles();

	void set_raw_output_file(std::string output_file);
	std::string raw_output_file();

	void set_final_output_file(std::string output_file);
	std::string final_output_file();

	std::string output_filename();
};

