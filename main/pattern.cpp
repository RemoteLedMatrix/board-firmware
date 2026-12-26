#include "pattern.h"

#include <climits>
#include <cstdlib>

#ifndef LLONG_MAX
#define LLONG_MAX __LONG_LONG_MAX__
#define LLONG_MIN (-LLONG_MAX - 1LL)
#endif

#include "lua.hpp"

namespace {

constexpr int INSTRUCTION_LIMIT = 10'000;
constexpr int HOOK_STEP = 1'000;

constexpr const char *ENVIRONMENT = "environment";

constexpr const char *CONTEXT = "context";

constexpr const char *SAFE_GLOBALS[] = {
    "assert", "error", "ipairs", "next", "pairs", "select", "tonumber", "tostring", "type", nullptr,
};

constexpr const char *SAFE_MATH[] = {
    "abs", "acos", "asin", "atan", "ceil", "cos", "deg", "exp", "floor", "fmod", "huge", "log", "max", "maxinteger",
    "min", "mininteger", "modf", "pi", "rad", "random", "sin", "sqrt", "tan", "tointeger", "type", "ult", nullptr,
};

constexpr const char *SAFE_STRING[] = {
    "byte", "char", "format", "len", "lower", "rep", "reverse", "sub", "upper", nullptr,
};

constexpr const char *SAFE_TABLE[] = {
    "concat", "insert", "pack", "remove", "sort", "unpack", nullptr,
};

int safe_rep(lua_State *state) {
    size_t length = 0;
    size_t separator_length = 0;

    luaL_checklstring(state, 1, &length);
    luaL_checkinteger(state, 2);
    luaL_optlstring(state, 3, "", &separator_length);

    if (length == 0 && separator_length == 0) {
        lua_pushliteral(state, "");
        return 1;
    }

    lua_pushvalue(state, lua_upvalueindex(1));
    lua_insert(state, 1);
    lua_call(state, lua_gettop(state) - 1, 1);
    return 1;
}

void copy_fields(lua_State *state, const char *const *names) {
    for (; *names != nullptr; names++) {
        lua_getfield(state, -1, *names);
        lua_setfield(state, -3, *names);
    }
}

void add_library(lua_State *state, const char *name, lua_CFunction open, const char *const *names) {
    lua_newtable(state);
    luaL_requiref(state, name, open, 0);
    copy_fields(state, names);
    lua_pop(state, 1);
    lua_setfield(state, -2, name);
}

int create_environment(lua_State *state) {
    lua_newtable(state);

    luaL_requiref(state, LUA_GNAME, luaopen_base, 0);
    copy_fields(state, SAFE_GLOBALS);
    lua_pop(state, 1);

    add_library(state, LUA_MATHLIBNAME, luaopen_math, SAFE_MATH);
    add_library(state, LUA_STRLIBNAME, luaopen_string, SAFE_STRING);
    add_library(state, LUA_TABLIBNAME, luaopen_table, SAFE_TABLE);

    lua_getfield(state, -1, LUA_STRLIBNAME);
    lua_getfield(state, -1, "rep");
    lua_pushcclosure(state, safe_rep, 1);
    lua_setfield(state, -2, "rep");

    lua_pushliteral(state, "");
    lua_getmetatable(state, -1);
    lua_pushvalue(state, -3);
    lua_setfield(state, -2, "__index");
    lua_pop(state, 3);

    lua_setfield(state, LUA_REGISTRYINDEX, ENVIRONMENT);
    return 0;
}

int create_context(lua_State *state) {
    const auto *context = static_cast<const PatternContext *>(lua_touserdata(state, 1));

    lua_createtable(state, 0, 4);
    lua_pushinteger(state, context->elapsed_millis);
    lua_setfield(state, -2, "elapsed_millis");
    lua_pushinteger(state, context->unix_millis);
    lua_setfield(state, -2, "unix_millis");
    lua_pushinteger(state, context->display_width);
    lua_setfield(state, -2, "display_width");
    lua_pushinteger(state, context->display_height);
    lua_setfield(state, -2, "display_height");

    lua_setfield(state, LUA_REGISTRYINDEX, CONTEXT);
    return 0;
}

Pattern *&owner(lua_State *state) {
    return *static_cast<Pattern **>(lua_getextraspace(state));
}

}

Pattern::Pattern(size_t memory_limit, const std::atomic<bool> &interrupt)
    : memory_limit_(memory_limit), interrupt_(interrupt) {
    state_ = lua_newstate(allocate, this);

    if (state_ != nullptr) {
        owner(state_) = this;
    }
}

Pattern::~Pattern() {
    if (state_ != nullptr) {
        lua_close(state_);
    }
}

bool Pattern::load(const std::string &code) {
    if (state_ == nullptr) {
        error_ = "not enough memory";
        return false;
    }

    lua_pushcfunction(state_, create_environment);

    if (lua_pcall(state_, 0, 0, 0) != LUA_OK) {
        return fail("");
    }

    lua_gc(state_, LUA_GCCOLLECT);
    total_memory_limit_ = memory_used_ + memory_limit_;

    if (luaL_loadbufferx(state_, code.data(), code.size(), "=pattern", "t") != LUA_OK) {
        return fail("");
    }

    lua_getfield(state_, LUA_REGISTRYINDEX, ENVIRONMENT);
    lua_setupvalue(state_, -2, 1);

    if (guarded_call(0, 0) != LUA_OK) {
        return fail("");
    }

    lua_getfield(state_, LUA_REGISTRYINDEX, ENVIRONMENT);
    const bool defined = lua_getfield(state_, -1, "f") == LUA_TFUNCTION;
    lua_settop(state_, 0);

    if (!defined) {
        error_ = "pattern must define function f(x, y, context)";
    }

    return defined;
}

bool Pattern::set_context(const PatternContext &context) {
    elapsed_millis_ = context.elapsed_millis;

    lua_pushcfunction(state_, create_context);
    lua_pushlightuserdata(state_, const_cast<PatternContext *>(&context));

    return lua_pcall(state_, 1, 0, 0) == LUA_OK || fail("");
}

bool Pattern::pixel(int x, int y, bool &lit) {
    lua_getfield(state_, LUA_REGISTRYINDEX, ENVIRONMENT);
    lua_getfield(state_, -1, "f");
    lua_pushinteger(state_, x);
    lua_pushinteger(state_, y);
    lua_getfield(state_, LUA_REGISTRYINDEX, CONTEXT);

    const bool succeeded = guarded_call(3, 1) == LUA_OK;

    if (succeeded && lua_isboolean(state_, -1)) {
        lit = lua_toboolean(state_, -1) != 0;
        lua_settop(state_, 0);
        return true;
    }

    const std::string call =
        "f(" + std::to_string(x) + ", " + std::to_string(y) + ") at " + std::to_string(elapsed_millis_) + " ms";

    if (!succeeded) {
        return fail(call + " failed: ");
    }

    lua_settop(state_, 0);
    error_ = call + " must return a boolean";
    return false;
}

int Pattern::guarded_call(int arguments, int results) {
    steps_ = 0;
    lua_sethook(state_, count_hook, LUA_MASKCOUNT, HOOK_STEP);
    const int status = lua_pcall(state_, arguments, results, 0);
    lua_sethook(state_, nullptr, 0, 0);
    return status;
}

bool Pattern::fail(const std::string &prefix) {
    const char *message = lua_type(state_, -1) == LUA_TSTRING ? lua_tostring(state_, -1) : "unknown error";

    error_ = prefix + message;
    lua_settop(state_, 0);
    return false;
}

void Pattern::count_hook(lua_State *state, lua_Debug *) {
    Pattern *pattern = owner(state);

    if (pattern->interrupt_) {
        lua_pushliteral(state, "interrupted");
        lua_error(state);
    }

    if (++pattern->steps_ * HOOK_STEP > INSTRUCTION_LIMIT) {
        lua_pushliteral(state, "instruction limit exceeded");
        lua_error(state);
    }
}

void *Pattern::allocate(void *context, void *pointer, size_t old_size, size_t new_size) {
    auto *pattern = static_cast<Pattern *>(context);

    const size_t released = pointer != nullptr ? old_size : 0;

    if (new_size == 0) {
        std::free(pointer);
        pattern->memory_used_ -= released;
        return nullptr;
    }

    const size_t used = pattern->memory_used_ - released + new_size;

    if (used > pattern->total_memory_limit_ && new_size > released) {
        return nullptr;
    }

    void *block = std::realloc(pointer, new_size);

    if (block != nullptr) {
        pattern->memory_used_ = used;
    }

    return block;
}
