#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>

struct lua_State;
struct lua_Debug;

struct PatternContext {
    int64_t elapsed_millis = 0;
    int64_t unix_millis = 0;
    int display_width = 0;
    int display_height = 0;
};

class Pattern {
public:
    Pattern(size_t memory_limit, const std::atomic<bool> &interrupt);
    ~Pattern();

    Pattern(const Pattern &) = delete;
    Pattern &operator=(const Pattern &) = delete;

    bool load(const std::string &code);

    bool set_context(const PatternContext &context);

    bool pixel(int x, int y, bool &lit);

    const std::string &error() const { return error_; }

private:
    static void *allocate(void *context, void *pointer, size_t old_size, size_t new_size);
    static void count_hook(lua_State *state, lua_Debug *debug);

    int guarded_call(int arguments, int results);
    bool fail(const std::string &prefix);

    const size_t memory_limit_;

    size_t total_memory_limit_ = std::numeric_limits<size_t>::max();
    const std::atomic<bool> &interrupt_;

    size_t memory_used_ = 0;
    int steps_ = 0;
    int64_t elapsed_millis_ = 0;
    lua_State *state_ = nullptr;
    std::string error_;
};
