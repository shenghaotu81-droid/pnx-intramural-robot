#pragma once

#include <exception>
#include <initializer_list>
#include <iostream>
#include <stdexcept>
#include <string>

namespace test
{
    inline void check(bool condition, const std::string &message)
    {
        if (!condition)
            throw std::runtime_error(message);
    }

    struct Case
    {
        const char *name;
        void (*run)();
    };

    inline int run(std::initializer_list<Case> cases)
    {
        int failures = 0;
        for (const auto &test_case : cases)
        {
            try
            {
                test_case.run();
                std::cout << "[通过] " << test_case.name << '\n';
            }
            catch (const std::exception &error)
            {
                ++failures;
                std::cerr << "[失败] " << test_case.name << "：" << error.what() << '\n';
            }
        }
        return failures == 0 ? 0 : 1;
    }
}
