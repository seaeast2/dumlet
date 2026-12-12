#pragma once
#include "frontend/SourceManager.h"

namespace dumlet
{


class DumletException : public std::exception 
{
protected:
	std::string source_file_;
	SourceSpan token_;
	std::string message_;

public:
	DumletException(SourceSpan token, const std::string& msg = "");
	DumletException(std::string source_file, SourceSpan token, const std::string& msg = "");

	void Report() const;
	virtual const char* what() const noexcept override;
};

// Parser 坷幅 贸府
class DumletParseException : public DumletException 
{
public:
	DumletParseException(SourceSpan token, const std::string& msg = "");
	DumletParseException(std::string source_file, SourceSpan token, const std::string& msg = "");
};


// Generics 坷幅 贸府
class DumletGenericsException : public DumletException
{
public:
	DumletGenericsException(SourceSpan token, const std::string& msg = "");
	DumletGenericsException(std::string source_file, SourceSpan token, const std::string& msg = "");
};


// Semantic Analysis 坷幅 贸府
class DumletSemaException : public DumletException
{
public:
	DumletSemaException(SourceSpan token, const std::string& msg = "");
	DumletSemaException(std::string source_file, SourceSpan token, const std::string& msg = "");
};
}