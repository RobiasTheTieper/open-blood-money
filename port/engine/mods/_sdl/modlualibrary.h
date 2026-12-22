#pragma once
extern "C" {
#include "lua.h"
#include "lauxlib.h"
}
#include <string.h>

// Both functions extend the obm table at the top of the stack.
void ModLuaRegisterMissionLibrary(lua_State *L);
// Returns a registry reference to the function that ends all of them.
int ModLuaRegisterInteractions(lua_State *L);

namespace ModLibrary {
// Non-owning absolute stack slots. Intermediate results live until the
// enclosing Lua call returns, or until a loop restores its stack mark.
// Keep these trivial: Lua errors can unwind a binding via longjmp.
struct Value {
    lua_State *L;
    int index;
    Value(lua_State *state, int i) : L(state), index(lua_absindex(state, i)) {}
    static Value top(lua_State *L) { return { L, -1 }; }
    static Value table(lua_State *L)
    {
        luaL_checkstack(L, 4, nullptr);
        lua_newtable(L);
        return top(L);
    }
    static Value nil(lua_State *L)
    {
        luaL_checkstack(L, 4, nullptr);
        lua_pushnil(L);
        return top(L);
    }
    static Value arg(lua_State *L, int n) { return lua_isnone(L, n) ? nil(L) : Value(L, n); }
    int type() const { return lua_type(L, index); }
    explicit operator bool() const { return lua_toboolean(L, index); }
    bool isFalse() const { return type() == LUA_TBOOLEAN && !*this; }
    bool same(Value v) const { return lua_rawequal(L, index, v.index); }
    bool is(const char *s) const
    {
        return type() == LUA_TSTRING && lua_rawlen(L, index) == strlen(s) && !strcmp(lua_tostring(L, index), s);
    }
    double number(double fallback = 0) const { return *this ? luaL_checknumber(L, index) : fallback; }
    const char *text() const
    {
        luaL_checkstack(L, 4, nullptr);
        return luaL_tolstring(L, index, nullptr);
    }
    int length() const { return int(lua_rawlen(L, index)); }
    void push() const
    {
        luaL_checkstack(L, 4, nullptr);
        lua_pushvalue(L, index);
    }
    int result() const
    {
        push();
        return 1;
    }
    void add(Value v) const { v.push(); }
    void add(int v) const { lua_pushinteger(L, v); }
    void add(double v) const { lua_pushnumber(L, v); }
    void add(bool v) const { lua_pushboolean(L, v); }
    void add(const char *v) const { lua_pushstring(L, v); }
    Value operator[](const char *name) const
    {
        if (!*this)
            return nil(L);
        luaL_checkstack(L, 4, nullptr);
        lua_getfield(L, index, name);
        return top(L);
    }
    Value item(int n) const
    {
        luaL_checkstack(L, 4, nullptr);
        lua_geti(L, index, n);
        return top(L);
    }
    Value get(Value key) const
    {
        key.push();
        lua_gettable(L, index);
        return top(L);
    }
    template <class T> void set(const char *name, T v) const
    {
        luaL_checkstack(L, 4, nullptr);
        add(v);
        lua_setfield(L, index, name);
    }
    template <class T> void set(int n, T v) const
    {
        luaL_checkstack(L, 4, nullptr);
        add(v);
        lua_seti(L, index, n);
    }
    template <class T> void set(Value key, T v) const
    {
        key.push();
        add(v);
        lua_settable(L, index);
    }
    template <class... T> Value callN(int results, T... args) const
    {
        luaL_checkstack(L, 8 + sizeof...(args) + results, nullptr);
        int base = lua_gettop(L);
        push();
        int pushed[] = { 0, (add(args), 0)... };
        (void)pushed;
        lua_call(L, sizeof...(args), results);
        return Value(L, base + 1);
    }
    template <class... T> Value call(T... args) const { return callN(1, args...); }
    template <class... T> void run(T... args) const { callN(0, args...); }
    template <class... T> Value method(const char *name, T... args) const { return (*this)[name].call(*this, args...); }
    template <class F> void each(F f) const
    {
        int base = lua_gettop(L);
        for (int i = 1, n = length(); i <= n; i++) {
            Value v = item(i);
            if (v.type() == LUA_TNIL) {
                lua_pop(L, 1);
                break;
            }
            f(v, i);
            lua_settop(L, base);
        }
    }
};
inline Value obm(lua_State *L)
{
    return { L, lua_upvalueindex(1) };
}
inline int boolean(lua_State *L, bool b)
{
    lua_pushboolean(L, b);
    return 1;
}
inline Value closure(lua_State *L, lua_CFunction fn, Value state)
{
    obm(L).push();
    state.push();
    lua_pushcclosure(L, fn, 2);
    return Value::top(L);
}
} // namespace ModLibrary
