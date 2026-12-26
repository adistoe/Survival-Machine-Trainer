// Minimal test helpers: TEST registers a function, CHECK and EQUAL report failures.
#pragma once
#include <iostream>
#include <sstream>
#include <string>

namespace test {

struct Case {
    const char *group, *name;
    void (*run)();
    Case* next;

    Case(const char* group, const char* name, void (*run)());
};

void Fail(const char* file, int line, const std::string& what);

inline std::string Show(const std::wstring& s) {
    std::string r = "\"";
    for (wchar_t c : s)
        r += c < 128 ? (char)c : '?';
    return r + "\"";
}

inline std::string Show(const wchar_t* s) {
    return Show(std::wstring(s));
}

template <class T>
std::string Show(const T& v) {
    std::ostringstream s;
    s << v;
    return s.str();
}

template <class A, class B>
void Equal(const A& a, const B& b, const char* file, int line) {
    if (!(a == b))
        Fail(file, line, Show(a) + " instead of " + Show(b));
}

}  // namespace test

#define TEST(group, name)                                                                                              \
    static void group##_##name();                                                                                      \
    static test::Case group##_##name##_case(#group, #name, group##_##name);                                            \
    static void group##_##name()
#define CHECK(x) ((x) ? (void)0 : test::Fail(__FILE__, __LINE__, #x))
#define EQUAL(actual, expected) test::Equal(actual, expected, __FILE__, __LINE__)
