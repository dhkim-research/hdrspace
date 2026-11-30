#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace hdrspace::text {

std::string trim(const std::string& text);

std::string normalizedTextBoxValue(std::string text);

std::string readFile(const fs::path& path);

std::string shellQuote(const std::string& value);

bool tryParseInteger(const std::string& text, int& value);

bool tryParseFloating(const std::string& text, double& value);

std::vector<std::string> splitWhitespace(const std::string& text);

std::vector<std::string> splitShellLike(const std::string& text);

std::string createViewLower(std::string text);

}
