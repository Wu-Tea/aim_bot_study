#pragma once

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <functional>
#include <iomanip>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace native_test {

struct TestContext {
    std::filesystem::path artifact_directory;
    std::string runner_name;
    std::string suite_name;
    std::string case_name;

    std::filesystem::path artifact_path(
        const std::filesystem::path& filename) const {
        return artifact_directory / filename;
    }
};

class InvalidFixtureError final : public std::runtime_error {
public:
    explicit InvalidFixtureError(const std::string& message)
        : std::runtime_error(message) {}
};

[[noreturn]] inline void invalid_fixture(const std::string& message) {
    throw InvalidFixtureError(message);
}

using TestBody = std::function<void(const TestContext&)>;

struct TestCase {
    std::string suite;
    std::string name;
    TestBody body;
    const char* source;
};

class Registry {
public:
    void add_case(
        std::string suite,
        std::string name,
        std::function<void()> body,
        const char* source = __builtin_FILE()) {
        add_context_case(
            std::move(suite),
            std::move(name),
            [body = std::move(body)](const TestContext&) { body(); }, source);
    }

    void add_context_case(
        std::string suite,
        std::string name,
        TestBody body,
        const char* source = __builtin_FILE()) {
        if (suite.empty() || name.empty() || !body) {
            throw std::invalid_argument(
                "native test registration requires suite, case, and body");
        }
        const auto duplicate = std::find_if(
            cases_.begin(),
            cases_.end(),
            [&](const TestCase& existing) {
                return existing.suite == suite && existing.name == name;
            });
        if (duplicate != cases_.end()) {
            throw std::invalid_argument(
                "duplicate native test case: " + suite + "." + name);
        }
        cases_.push_back({std::move(suite), std::move(name), std::move(body), source});
    }

    const std::vector<TestCase>& cases() const noexcept { return cases_; }

private:
    std::vector<TestCase> cases_;
};

struct RunOptions {
    std::optional<std::string> suite;
    std::optional<std::string> case_name;
    std::filesystem::path artifact_directory = "native-test-artifacts";
    bool list_only = false;
    bool list_sources = false;
};

inline RunOptions parse_options(int argc, char** argv) {
    RunOptions options;
    for (int index = 1; index < argc; ++index) {
        const std::string_view argument(argv[index]);
        const auto read_value = [&](const char* option) -> std::string {
            if (index + 1 >= argc) {
                throw std::invalid_argument(
                    std::string(option) + " requires a value");
            }
            return argv[++index];
        };
        if (argument == "--suite") {
            options.suite = read_value("--suite");
        } else if (argument == "--case") {
            options.case_name = read_value("--case");
        } else if (argument == "--artifacts") {
            options.artifact_directory = read_value("--artifacts");
        } else if (argument == "--list") {
            options.list_only = true;
        } else if (argument == "--list-sources") {
            options.list_only = true;
            options.list_sources = true;
        } else if (argument == "--help") {
            std::cout
                << "options: [--suite <exact>] [--case <exact or suite.case>] "
                   "[--artifacts <directory>] [--list | --list-sources]\n";
            options.list_only = true;
        } else {
            throw std::invalid_argument(
                "unknown native test option: " + std::string(argument));
        }
    }
    return options;
}

inline bool selected(const TestCase& test, const RunOptions& options) {
    if (options.suite.has_value() && test.suite != *options.suite) {
        return false;
    }
    if (!options.case_name.has_value()) return true;
    return test.name == *options.case_name ||
        test.suite + "." + test.name == *options.case_name;
}

inline int run(
    const Registry& registry,
    int argc,
    char** argv,
    std::string runner_name) {
    try {
        const RunOptions options = parse_options(argc, argv);
        std::vector<const TestCase*> selected_cases;
        for (const auto& test : registry.cases()) {
            if (selected(test, options)) selected_cases.push_back(&test);
        }

        if (options.list_only) {
            for (const auto* test : selected_cases) {
                if (options.list_sources) std::cout << test->source << '\t';
                std::cout << test->suite << "." << test->name << '\n';
            }
            return 0;
        }
        if (selected_cases.empty()) {
            std::cerr << "[" << runner_name
                      << "] no cases matched the requested filter\n";
            return 2;
        }
        std::filesystem::create_directories(options.artifact_directory);

        int passed = 0;
        int failed = 0;
        int invalid = 0;
        const auto runner_started = std::chrono::steady_clock::now();
        for (const auto* test : selected_cases) {
            const auto started = std::chrono::steady_clock::now();
            const TestContext context{
                options.artifact_directory,
                runner_name,
                test->suite,
                test->name,
            };
            try {
                test->body(context);
                ++passed;
                const auto elapsed = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - started);
                std::cout << "[PASS] " << test->suite << "." << test->name
                          << " (" << std::fixed << std::setprecision(2)
                          << elapsed.count() << " ms)\n";
            } catch (const InvalidFixtureError& error) {
                ++invalid;
                std::cerr << "[INVALID] " << test->suite << "." << test->name
                          << ": " << error.what() << '\n';
            } catch (const std::exception& error) {
                ++failed;
                std::cerr << "[FAIL] " << test->suite << "." << test->name
                          << ": " << error.what() << '\n';
            } catch (...) {
                ++failed;
                std::cerr << "[FAIL] " << test->suite << "." << test->name
                          << ": unknown exception\n";
            }
        }
        const auto elapsed = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - runner_started);
        std::cout << "[" << runner_name << "] selected="
                  << selected_cases.size() << " passed=" << passed
                  << " failed=" << failed << " invalid=" << invalid
                  << " elapsed_ms=" << std::fixed << std::setprecision(2)
                  << elapsed.count() << '\n';
        if (invalid != 0) return 3;
        return failed == 0 ? 0 : 1;
    } catch (const std::exception& error) {
        std::cerr << "[" << runner_name << "] " << error.what() << '\n';
        return 2;
    }
}

}  // namespace native_test
