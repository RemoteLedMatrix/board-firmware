#include <atomic>
#include <cstdio>
#include <set>
#include <string>
#include <tuple>

#include "layout.h"
#include "pattern.h"

namespace {

constexpr size_t MEMORY_LIMIT = 48 * 1024;

int failures = 0;

void check(bool condition, const std::string &name) {
    if (!condition) {
        std::printf("FAILED: %s\n", name.c_str());
        failures++;
    }
}

void check_equal(const std::string &actual, const std::string &expected, const std::string &name) {
    check(actual == expected, name + ": expected \"" + expected + "\", got \"" + actual + "\"");
}

std::string run(const std::string &code, int x = 0, int y = 0, const PatternContext &context = {}) {
    const std::atomic<bool> interrupt = false;
    Pattern pattern(MEMORY_LIMIT, interrupt);
    bool lit = false;

    if (!pattern.load(code) || !pattern.set_context(context) || !pattern.pixel(x, y, lit)) {
        return pattern.error();
    }

    return lit ? "1" : "0";
}

void test_results() {
    const std::string stripes = "function f(x, y, context) return (x + y + context.elapsed_millis // 250) % 4 == 0 end";

    check_equal(run(stripes), "1", "stripes");
    check_equal(run(stripes, 1), "0", "stripes, x = 1");
    check_equal(run(stripes, 1, 0, {.elapsed_millis = 750}), "1", "stripes, 750 ms");

    check_equal(run("function f(x, y, context) return math.type(x) == 'integer' and math.type(y) == 'integer' end"), "1",
                "integer arguments");

    const PatternContext context = {
        .elapsed_millis = 10'000'000'000,
        .unix_millis = 1'767'225'600'123,
        .display_width = 16,
        .display_height = 8,
    };

    check_equal(run("function f(x, y, context) return context.elapsed_millis == 10000000000 "
                    "and context.unix_millis == 1767225600123 and math.type(context.unix_millis) == 'integer' "
                    "and context.display_width == 16 and context.display_height == 8 end",
                    0, 0, context),
                "1", "context");
    check_equal(run("function f() return ('%4d'):format(42):sub(3, 3) == '4' end"), "1", "string methods");
    check_equal(run("function f() return ('ab'):rep(2, '-') == 'ab-ab' end"), "1", "string.rep");
}

void test_failures() {
    check_equal(run("function f("), "pattern:1: <name> or '...' expected near <eof>", "syntax error");
    check_equal(run("x = 1"), "pattern must define function f(x, y, context)", "no function");
    check_equal(run("function f() return 1 end"), "f(0, 0) at 0 ms must return a boolean", "number result");
    check_equal(run("function f() end"), "f(0, 0) at 0 ms must return a boolean", "no result");
    check_equal(run("function f() error({}) end"), "f(0, 0) at 0 ms failed: unknown error", "table as an error");
    check_equal(run("\x1bLua"), "attempt to load a binary chunk (mode is 't')", "bytecode");
}

void test_sandbox() {
    for (const char *name : {"os", "io", "require", "load", "print", "pcall", "setmetatable", "coroutine", "utf8",
                             "debug", "string.find", "string.gsub", "math.randomseed", "_G", "collectgarbage"}) {
        check_equal(run(std::string("function f() return ") + name + " == nil end"), "1", std::string("no ") + name);
    }

    check_equal(run("function f() return (''):find('a') end"),
                "f(0, 0) at 0 ms failed: pattern:1: attempt to call a nil value (method 'find')", "no string methods");
}

void test_limits() {
    const std::string exceeded = "instruction limit exceeded";

    check_equal(run("while true do end"), exceeded, "endless loop in the chunk");
    check_equal(run("function f() while true do end end"), "f(0, 0) at 0 ms failed: " + exceeded, "endless loop in f");
    check_equal(run("function f() for i = 1, 4000 do end return true end"), "1", "long but allowed loop");
    check_equal(run("function f() return (''):rep(math.maxinteger) == '' end"), "1", "repeated empty string");
    check_equal(run("local s = ('x'):rep(20000) function f() return true end"), "1", "allowed memory");
    check_equal(run("local s = ('x'):rep(30000) function f() return true end"), "not enough memory", "exceeded memory");
    check_equal(run("local s = ('x'):rep(1000000) function f() return true end"), "not enough memory", "memory");
    check_equal(run("function f() local t = {} for i = 1, 100 do t[i] = ('x'):rep(50000) .. i end return true end"),
                "f(0, 0) at 0 ms failed: not enough memory", "memory in f");

    const std::string nested = "function f() return " + std::string(150, '(') + "true" + std::string(150, ')') + " end";
    check(run(nested).find("C stack overflow") != std::string::npos, "nesting");
    check(run("local function s() table.sort({1, 2}, s) end function f() s() return true end")
              .find("C stack overflow") != std::string::npos,
          "recursion through C");
}

void test_interrupt() {
    std::atomic<bool> interrupt = false;
    Pattern pattern(MEMORY_LIMIT, interrupt);
    bool lit = false;

    check(pattern.load("function f() for i = 1, 4000 do end return true end"), "load before the interrupt");
    check(pattern.set_context({}), "context before the interrupt");
    interrupt = true;
    check(!pattern.pixel(0, 0, lit), "interrupted call");
    check_equal(pattern.error(), "f(0, 0) at 0 ms failed: interrupted", "interrupt");
}

void test_memory_is_collected() {
    const std::atomic<bool> interrupt = false;
    Pattern pattern(MEMORY_LIMIT, interrupt);
    bool lit = false;

    check(pattern.load("function f(x, y, context) return #(('x'):rep(5000) .. context.elapsed_millis) > 0 end"), "load garbage");

    for (int millis = 0; millis < 20'000; millis++) {
        if (!pattern.set_context({.elapsed_millis = millis}) || !pattern.pixel(0, 0, lit)) {
            check_equal(pattern.error(), "", "garbage collection");
            return;
        }
    }
}

void test_context_is_replaced() {
    const std::atomic<bool> interrupt = false;
    Pattern pattern(MEMORY_LIMIT, interrupt);
    bool lit = false;

    check(pattern.load("function f(x, y, context) local clean = context.extra == nil and context.unix_millis == 0 "
                       "context.extra = 1 context.unix_millis = nil return clean end"),
          "load a pattern which changes the context");

    for (int frame = 0; frame < 1'000; frame++) {
        if (!pattern.set_context({}) || !pattern.pixel(0, 0, lit) || !lit) {
            check(false, "every frame has a new context");
            return;
        }
    }
}

void check_position(const Layout &layout, int x, int y, size_t module, int digit, int mask, const std::string &name) {
    const Position position = locate(layout, x, y);
    check(position.module == module && position.digit == digit && position.mask == mask, name);
}

void test_layout() {
    const Layout standard;
    check_position(standard, 0, 0, 1, 0, 0x80, "top left");
    check_position(standard, 15, 7, 0, 7, 0x01, "bottom right");

    check_position({.from_left = true}, 0, 0, 0, 0, 0x80, "chain from the left");
    check_position({.rotation = 1}, 0, 0, 1, 7, 0x80, "quarter turn");
    check_position({.rotation = 2}, 0, 0, 1, 7, 0x01, "half turn");
    check_position({.rotation = 3}, 0, 0, 1, 0, 0x01, "three quarters");

    const Layout serpentine = {.columns = 2, .rows = 2, .serpentine = true};
    check_position(serpentine, 0, 0, 1, 0, 0x80, "serpentine, first row");
    check_position(serpentine, 0, 8, 2, 7, 0x01, "serpentine, second row");

    for (uint8_t rotation = 0; rotation < 4; rotation++) {
        for (bool turns : {false, true}) {
            const Layout layout = {.columns = 3, .rows = 2, .rotation = rotation, .serpentine = turns};
            std::set<std::tuple<size_t, int, int>> positions;

            for (int y = 0; y < layout.height(); y++) {
                for (int x = 0; x < layout.width(); x++) {
                    const Position position = locate(layout, x, y);
                    check(position.module < layout.modules() && position.digit < 8, "position is inside the chain");
                    positions.emplace(position.module, position.digit, position.mask);
                }
            }

            check(positions.size() == 3 * 2 * 64, "every pixel has its own position");
        }
    }
}

}

int main() {
    test_results();
    test_failures();
    test_sandbox();
    test_limits();
    test_interrupt();
    test_memory_is_collected();
    test_context_is_replaced();
    test_layout();

    if (failures == 0) {
        std::printf("All tests passed\n");
    }

    return failures == 0 ? 0 : 1;
}
