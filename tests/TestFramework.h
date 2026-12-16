#pragma once
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>
struct TestCase { const char* name; std::function<void()> run; };
inline std::vector<TestCase>& allTests() { static std::vector<TestCase> t; return t; }
inline int& failures() { static int f = 0; return f; }
inline int& checks() { static int f = 0; return f; }
struct Reg { Reg (const char* n, std::function<void()> f) { allTests().push_back ({ n, std::move (f) }); } };
#define CAT2(a, b) a##b
#define CAT(a, b) CAT2 (a, b)
#define TEST(name) static void CAT (t_, __LINE__)(); static Reg CAT (r_, __LINE__) (name, CAT (t_, __LINE__)); static void CAT (t_, __LINE__)()
#define CHECK(c) do { ++checks(); if (! (c)) { ++failures(); std::printf ("    FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)
#define NEAR(a, b, tol) do { ++checks(); const double va = (a), vb = (b); if (! (std::abs (va - vb) <= (tol))) { ++failures(); std::printf ("    FAIL %s:%d  %s = %.6f, expected %.6f +/- %g\n", __FILE__, __LINE__, #a, va, vb, (double) (tol)); } } while (0)
#define INFO(...) do { std::printf ("    "); std::printf (__VA_ARGS__); std::printf ("\n"); } while (0)
inline int runAll (const char* filter = nullptr)
{
    int failed = 0;
    for (auto& t : allTests())
    {
        if (filter && std::string (t.name).find (filter) == std::string::npos) continue;
        const int before = failures(); std::printf ("[ RUN  ] %s\n", t.name); std::fflush (stdout); t.run();
        const bool ok = failures() == before; failed += ! ok;
        std::printf ("[ %s ] %s\n", ok ? "PASS" : "FAIL", t.name);
    }
    std::printf ("\n%zu tests, %d checks, %d tests failed\n", allTests().size(), checks(), failed);
    return failed ? 1 : 0;
}
