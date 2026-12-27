// The processor's name as Windows gives it, shortened for the panel.
#pragma once

#include <string>

namespace redux {

/**
 * "13th Gen Intel(R) Core(TM) i5-13600K" -> "i5-13600K"; "Intel(R) Core(TM) i7-9700K CPU @ 3.60GHz" -> "i7-9700K";
 * "Intel(R) Core(TM) Ultra 7 265K" -> "Ultra 7 265K"; "AMD Ryzen 7 7800X3D 8-Core Processor" -> "Ryzen 7 7800X3D"
 */
inline std::string shortCpuName(std::string s) {
    const auto drop = [&s](const std::string& what) {
        for (size_t at = s.find(what); at != std::string::npos; at = s.find(what)) s.erase(at, what.size());
    };
    const auto tidy = [&s] {
        for (size_t at = s.find("  "); at != std::string::npos; at = s.find("  ")) s.erase(at, 1);
        while (!s.empty() && s.back() == ' ') s.pop_back();
        while (!s.empty() && s.front() == ' ') s.erase(s.begin());
    };
    tidy();
    if (const size_t intel = s.find("Intel"); intel != std::string::npos) {
        s.erase(0, intel + 5);                      // with any "13th Gen " before it
        if (const size_t at = s.find('@'); at != std::string::npos) s.resize(at);  // older ones end in their speed
        for (const char* part : {"(R)", "(TM)", "(r)", "(tm)", "Processor"}) drop(part);
        s = " " + s + " ";
        if (const size_t cpu = s.find(" CPU "); cpu != std::string::npos) s.erase(cpu, 4);
        tidy();
        if (s.rfind("Core i", 0) == 0 || s.rfind("Core Ultra", 0) == 0) s.erase(0, 5);
        return s;
    }
    if (s.rfind("AMD ", 0) == 0) s = s.substr(4);
    if (const size_t core = s.find(" Core Processor"); core != std::string::npos && core > 0) {
        if (const size_t sp = s.rfind(' ', core - 1); sp != std::string::npos) s = s.substr(0, sp);
    } else if (const size_t core2 = s.find("-Core Processor"); core2 != std::string::npos) {
        if (const size_t sp = s.rfind(' ', core2); sp != std::string::npos) s = s.substr(0, sp);
    }
    return s;
}

}  // namespace redux
