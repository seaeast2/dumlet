#include "stdafx.h"

#include "DumletExceptions.h"
#include "frontend/Diagnostic.h"


dumlet::DumletException::DumletException(SourceSpan token, const std::string& msg) :
	std::exception(), token_(token), message_(msg) {}

dumlet::DumletException::DumletException(std::string source_file, SourceSpan token, const std::string& msg) :
	std::exception(), source_file_(source_file), token_(token), message_(msg) {}

const char* dumlet::DumletException::what() const noexcept {
    return message_.c_str();
}

void dumlet::DumletException::Report() const {
    if (!token_ && !source_file_.empty()) std::cerr << source_file_ << " ";
    PrintDiagnostic(token_, message_);
}


// DumletParseException ================================
dumlet::DumletParseException::DumletParseException(SourceSpan token, const std::string& msg) : 
	dumlet::DumletException(token, msg)
{}

dumlet::DumletParseException::DumletParseException(std::string source_file, SourceSpan token, const std::string& msg) :
	dumlet::DumletException(source_file, token, msg) {}

// DumletParseException ================================
dumlet::DumletGenericsException::DumletGenericsException(SourceSpan token, const std::string& msg) :
	dumlet::DumletException(token, msg)
{}

dumlet::DumletGenericsException::DumletGenericsException(std::string source_file, SourceSpan token, const std::string& msg) :
	dumlet::DumletException(source_file, token, msg) {}

// DumletSemaException ================================
dumlet::DumletSemaException::DumletSemaException(SourceSpan token, const std::string& msg) :
	dumlet::DumletException(token, msg)
{}

dumlet::DumletSemaException::DumletSemaException(std::string source_file, SourceSpan token, const std::string& msg) :
	dumlet::DumletException(source_file, token, msg) {}