#include "redux_hook.h"

namespace redux {
void (*g_vrSample)(GetInterface, double) = nullptr;
std::map<std::string, uint32_t> g_recordColumns;
void (*g_frameRecords)(const unsigned char*, size_t, size_t, double) = nullptr;
}
