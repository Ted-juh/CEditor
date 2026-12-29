/* Test use only. MSVC's standard library survives the min/max macros of <windows.h>;
   libstdc++ does not, and for MinGW it defines NOMINMAX itself. So: parse the standard headers
   first (their include guards keep them from being read again under the macros), then undo
   libstdc++'s NOMINMAX, so only a source file's own NOMINMAX counts, as under MSVC. */
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <numeric>
#include <optional>
#include <random>
#include <set>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>
#undef NOMINMAX
