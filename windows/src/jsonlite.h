#pragma once
#include <map>
#include <string>
#include <vector>
namespace cronq {
namespace json {
bool ParseFlat(const std::string&, std::map<std::string, std::string>* out);
// Nested objects/arrays are returned as validated JSON, strings are decoded.
// ParseFlat deliberately retains its stricter command-envelope behavior.
bool ParseObject(const std::string&, std::map<std::string, std::string>* out);
bool ParseArray(const std::string&, std::vector<std::string>* out);
bool ParseInt(const std::string&, int minimum, int maximum, int* out);
std::string Escape(const std::string&);
}  // namespace json
}  // namespace cronq
