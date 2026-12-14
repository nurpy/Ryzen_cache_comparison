
#pragma once

#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using CpuMap = std::map<int, std::vector<std::pair<int, int>>>;

std::string run_command(const char* cmd);
std::vector<std::string> split(std::string_view str, char delim);
CpuMap parse_cpus(std::string_view cpu_info);
