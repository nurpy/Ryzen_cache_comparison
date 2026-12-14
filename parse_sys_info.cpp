#include <cstdio>
#include <string>
#include <array>
#include <memory>
#include <iostream>
#include <stdexcept>
#include <vector>
#include <map>
#include<print>


std::string run_command(const char* cmd) {
    std::array<char, 128> buffer;
    std::string result;

    std::unique_ptr<FILE, decltype(&pclose)> pipe(popen(cmd, "r"), pclose);
    if (!pipe) throw std::runtime_error("popen() failed!");

    while (fgets(buffer.data(), buffer.size(), pipe.get()) != nullptr)
        result += buffer.data();

    return result;
}   

std::vector<std::string> split(std::string_view str, char delim){
	std::vector<std::string> ret{};
	std::string curstr{};
	for(char c : str)
	{
		if(c == delim){ 
			if(curstr.length() != 0)
				ret.push_back(curstr);
			curstr = "";
		}
		else{ curstr += c; }

	}
	ret.push_back(curstr);
	return ret;
}

std::map<int, std::vector<std::pair<int, int>>> parse_cpus(std::string_view cpu_info){
	auto split_ret = split(cpu_info,'\n');
	//remove first element of arr
	std::map<int,std::vector<std::pair<int,int>>> cpu_map{};
	
	for(auto val : split_ret){
		//find every cpu number and find every Cache dependency. Store 
		auto line = split(val,' ');
		if(line[0] == "CPU" || line.size() <3) 
			continue;
		
		
		int core_num = std::stoi(line[0]);	
		int cpu_num = std::stoi(line[3]);	
		int cache_num = std::stoi(split(line[4],':').back());
		auto in_map = cpu_map.find(cpu_num);
		if (in_map != cpu_map.end()){
			//cpu in map append	
			in_map->second.push_back({core_num,cache_num});
		}
		else{
			cpu_map[cpu_num] = std::vector<std::pair<int,int>>{ {core_num,cache_num} };
		}
		
		

	}
	
	return cpu_map;
}

/*
int main() {
    std::string output = run_command("lscpu -e");

    std::cout << output;

    auto map = parse_cpus(output);
	std::print("finished\n");
    map.erase(0);
    for(const auto& [key, val] : map ){
	for(const auto& arr : val) { 
		const auto& [x,y] = arr;
		std::cout << key << " " << x << " " << y << "\n";
	}
	}
    return 0;
}   
*/
