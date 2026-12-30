#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <sched.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

constexpr int interval_us = 5;
constexpr double offered = 1'000'000.0 / interval_us;
constexpr std::array queue_names{"mutex", "spsc"};

bool pinToCpu(pid_t pid, int cpu) {
    cpu_set_t mask;
    CPU_ZERO(&mask);
    CPU_SET(cpu, &mask);
    return ::sched_setaffinity(pid, sizeof(mask), &mask) == 0;
}

class ChildProcess {
public:
    explicit ChildProcess(std::vector<std::string> arguments, std::optional<int> cpu = std::nullopt)
        : output_(std::tmpfile()) {
        if (!output_) {
            throw std::runtime_error("Could not open child process output.");
        }
        std::vector<char*> argv;
        for (auto& argument : arguments) {
            argv.push_back(argument.data());
        }
        argv.push_back(nullptr);
        pid_ = ::fork();
        if (pid_ == -1) {
            throw std::runtime_error("Could not fork child process.");
        }
        if (pid_ == 0) {
            const int fd = ::fileno(output_.get());
            if (::dup2(fd, STDOUT_FILENO) == -1 || ::dup2(fd, STDERR_FILENO) == -1) {
                ::_exit(1);
            }
            if (fd > STDERR_FILENO) {
                ::close(fd);
            }
            if (cpu && !pinToCpu(0, *cpu)) {
                std::perror("sched_setaffinity");
                ::_exit(1);
            }
            ::execv(argv.front(), argv.data());
            std::perror("execv");
            ::_exit(1);
        }
    }

    ~ChildProcess() {
        if (pid_ > 0) {
            ::kill(pid_, SIGKILL);
            while (::waitpid(pid_, nullptr, 0) == -1 && errno == EINTR) {
            }
        }
    }

    ChildProcess(const ChildProcess&) = delete;
    ChildProcess& operator=(const ChildProcess&) = delete;

    pid_t pid() const { return pid_; }
    void interrupt() const { ::kill(pid_, SIGINT); }

    std::string readOutput() const {
        std::string result;
        std::array<char, 4096> chunk;
        off_t offset = 0;
        for (;;) {
            const auto count = ::pread(::fileno(output_.get()), chunk.data(), chunk.size(), offset);
            if (count == -1 && errno == EINTR) {
                continue;
            }
            if (count <= 0) {
                return result;
            }
            result.append(chunk.data(), static_cast<std::size_t>(count));
            offset += count;
        }
    }

    bool finished() {
        if (pid_ > 0 && ::waitpid(pid_, &status_, WNOHANG) == pid_) {
            pid_ = -1;
        }
        return pid_ == -1;
    }

    void waitForSuccess(Clock::duration timeout, std::string_view name) {
        const auto deadline = Clock::now() + timeout;
        while (!finished() && Clock::now() < deadline) {
            std::this_thread::sleep_for(1ms);
        }
        if (!finished() || !WIFEXITED(status_) || WEXITSTATUS(status_) != 0) {
            throw std::runtime_error(std::string(name) + " failed or timed out.\n" + readOutput());
        }
    }

    std::string waitForOutput(std::string_view marker) {
        const auto deadline = Clock::now() + 3s;
        while (Clock::now() < deadline) {
            auto output = readOutput();
            if (output.find(marker) != std::string::npos) {
                return output;
            }
            if (finished()) {
                break;
            }
            std::this_thread::sleep_for(5ms);
        }
        throw std::runtime_error("Expected server output: " + std::string(marker) + readOutput());
    }

private:
    struct CloseFile {
        void operator()(std::FILE* file) const { std::fclose(file); }
    };
    std::unique_ptr<std::FILE, CloseFile> output_;
    pid_t pid_ = -1;
    int status_ = 0;
};

struct Options {
    fs::path build_dir = fs::read_symlink("/proc/self/exe").parent_path().parent_path();
    fs::path output;
    std::uint32_t pairs = 5;
    std::uint32_t buys = 10'000;
    std::optional<std::array<int, 3>> cpus;
};

std::uint32_t parseUnsigned(std::string_view value) {
    std::uint32_t number = 0;
    const auto end = value.data() + value.size();
    const auto parsed = std::from_chars(value.data(), end, number);
    if (parsed.ec != std::errc{} || parsed.ptr != end) {
        throw std::runtime_error("Expected an unsigned integer for " + std::string(value));
    }
    return number;
}

Options parseOptions(int argc, char* argv[]) {
    Options options;
    for (int index = 1; index < argc; ++index) {
        const std::string_view argument = argv[index];
        if (argument == "--cpus" && argc - index > 3) {
            cpu_set_t available;
            CPU_ZERO(&available);
            if (::sched_getaffinity(0, sizeof(available), &available) == -1) {
                throw std::runtime_error("Could not read available CPUs.");
            }
            std::array<int, 3> cpus;
            for (int& cpu : cpus) {
                const auto value = parseUnsigned(argv[++index]);
                if (value >= CPU_SETSIZE || !CPU_ISSET(value, &available)) {
                    throw std::runtime_error("Choose CPUs available to this process.");
                }
                cpu = static_cast<int>(value);
            }
            if (cpus[0] == cpus[1] || cpus[0] == cpus[2] || cpus[1] == cpus[2]) {
                throw std::runtime_error("Choose distinct CPUs for the gateway, worker, and client.");
            }
            options.cpus = cpus;
            continue;
        }
        if (++index == argc) {
            throw std::runtime_error("Missing value for " + std::string(argument));
        }
        const std::string_view value = argv[index];
        if (argument == "--pairs") {
            options.pairs = parseUnsigned(value);
        } else if (argument == "--buys") {
            options.buys = parseUnsigned(value);
        } else if (argument == "--build-dir") {
            options.build_dir = value;
        } else if (argument == "--output") {
            options.output = value;
        } else {
            throw std::runtime_error("Unknown option " + std::string(argument));
        }
    }
    if (options.pairs == 0 || options.buys == 0) {
        throw std::runtime_error("Pairs and buys must be positive.");
    }
    if (options.output.empty()) {
        options.output = options.build_dir / "fixed-rate-queues.json";
    }
    return options;
}

struct Trial {
    std::uint64_t pair;
    std::size_t mode;
    double achieved = 0;
    std::array<double, 3> p50{};
    std::array<unsigned, 3> p95{};
};

constexpr std::array<std::string_view, 3> labels{"Send lateness", "Send-to-RESTED", "Scheduled-to-RESTED"};
constexpr std::array keys{"send_lateness", "send_to_rested", "scheduled_to_rested"};

void readTrial(std::string output, std::uint32_t buys, Trial& trial) {
    double reported_offer = 0;
    std::array<bool, labels.size()> found{};
    std::istringstream lines(std::move(output));
    std::string line;
    while (std::getline(lines, line)) {
        if (std::sscanf(line.c_str(), "Fixed-rate rates: offered=%lf buys/s achieved=%lf buys/s",
                        &reported_offer, &trial.achieved) == 2) {
            continue;
        }
        for (std::size_t index = 0; index < labels.size(); ++index) {
            if (line.starts_with(labels[index])) {
                unsigned samples = 0;
                found[index] = std::sscanf(line.c_str() + labels[index].size(),
                                           " summary: samples=%u p50=%lf us p95=%u us",
                                           &samples, &trial.p50[index], &trial.p95[index]) == 3 && samples == buys;
            }
        }
    }
    if (reported_offer != offered || trial.achieved <= 0 || !std::ranges::all_of(found, [](bool value) { return value; })) {
        throw std::runtime_error("Client did not report all expected buys and timing metrics.");
    }
}

Trial runTrial(const Options& options, std::uint64_t pair, std::size_t mode) {
    const auto bin_dir = fs::is_directory(options.build_dir / "bin") ? options.build_dir / "bin" : options.build_dir;
    std::vector<std::string> args{(bin_dir / "rialto_server").string(), "--tcp-nodelay"};
    if (mode == 1) {
        args.emplace_back("--spsc-commands");
    }
    ChildProcess server(std::move(args));
    server.waitForOutput("Listening on 127.0.0.1:9000\n");

    std::optional<int> client_cpu;
    if (options.cpus) {
        const auto& cpus = *options.cpus;
        const auto main_thread = server.pid();
        const auto thread_dir = fs::path("/proc") / std::to_string(main_thread) / "task";
        int workers = 0;
        for (const auto& entry : fs::directory_iterator(thread_dir)) {
            const auto thread = static_cast<pid_t>(parseUnsigned(entry.path().filename().string()));
            if (thread != main_thread) {
                ++workers;
                if (!pinToCpu(thread, cpus[1])) {
                    throw std::runtime_error("Could not pin the engine worker.");
                }
            }
        }
        if (workers != 1 || !pinToCpu(main_thread, cpus[0])) {
            throw std::runtime_error("Expected one engine worker and a pinnable gateway thread.");
        }
        client_cpu = cpus[2];
    }
    ChildProcess client({(bin_dir / "rialto_client").string(), "--fixed-rate", std::to_string(interval_us),
                         std::to_string(options.buys)}, client_cpu);
    client.waitForSuccess(20s + std::chrono::microseconds{static_cast<std::int64_t>(options.buys) * interval_us}, "Client");
    Trial trial{pair, mode};
    readTrial(client.readOutput(), options.buys, trial);
    const auto log = server.waitForOutput("Resting orders at disconnect: " + std::to_string(options.buys) + '\n');
    std::size_t rested = 0;
    for (auto offset = log.find("\nRESTED client_id="); offset != std::string::npos;
         offset = log.find("\nRESTED client_id=", offset + 1)) {
        ++rested;
    }
    if (rested != options.buys) {
        throw std::runtime_error("Server did not report every buy as rested.");
    }
    server.interrupt();
    server.waitForSuccess(4s, "Server");
    return trial;
}

double median(std::vector<double> values) {
    std::ranges::sort(values);
    return (values[(values.size() - 1) / 2] + values[values.size() / 2]) / 2;
}

void writeReport(const Options& options, const std::vector<Trial>& trials) {
    std::ofstream output(options.output);
    output.exceptions(std::ios::badbit | std::ios::failbit);
    output << std::setprecision(15) << "{\n  \"pairs\": " << options.pairs << ",\n  \"buys_per_trial\": " << options.buys
           << ",\n  \"interval_us\": " << interval_us << ",\n  \"offered_buys_per_sec\": " << offered
           << ",\n  \"tcp_nodelay\": true,\n  \"cpus\": ";
    if (options.cpus) {
        const auto& cpus = *options.cpus;
        output << "{\"gateway\": " << cpus[0] << ", \"worker\": " << cpus[1] << ", \"client\": " << cpus[2] << "}";
    } else {
        output << "null";
    }
    output << ",\n  \"trials\": [\n";
    for (std::size_t index = 0; index < trials.size(); ++index) {
        const auto& trial = trials[index];
        output << "    {\"pair\": " << trial.pair << ", \"command_queue\": \"" << queue_names[trial.mode]
               << "\", \"achieved_buys_per_sec\": " << trial.achieved;
        for (std::size_t metric = 0; metric < keys.size(); ++metric) {
            output << ", \"" << keys[metric] << "\": {\"p50_us\": " << trial.p50[metric]
                   << ", \"p95_us\": " << trial.p95[metric] << "}";
        }
        output << "}" << (index + 1 == trials.size() ? "\n" : ",\n");
    }
    output << "  ],\n  \"medians\": {\n";
    for (std::size_t mode = 0; mode < queue_names.size(); ++mode) {
        std::vector<double> rates;
        std::array<std::vector<double>, keys.size()> p95;
        for (const auto& trial : trials) {
            if (trial.mode == mode) {
                rates.push_back(trial.achieved);
                for (std::size_t metric = 0; metric < keys.size(); ++metric) {
                    p95[metric].push_back(trial.p95[metric]);
                }
            }
        }
        output << "    \"" << queue_names[mode] << "\": {\"achieved_buys_per_sec\": " << median(std::move(rates));
        for (std::size_t metric = 0; metric < keys.size(); ++metric) {
            output << ", \"" << keys[metric] << "_p95_us\": " << median(std::move(p95[metric]));
        }
        output << "}" << (mode + 1 == queue_names.size() ? "\n" : ",\n");
    }
    output << "  }\n}\n";
    output.close();
}

} // namespace

int main(int argc, char* argv[]) {
    if (argc == 2 && std::string_view(argv[1]) == "--help") {
        std::cout << "Usage: fixed_rate_queues_bench [--build-dir <dir>] [--pairs <count>] [--buys <count>] "
                     "[--cpus <gateway> <worker> <client>] [--output <file>]\n";
        return 0;
    }
    try {
        const auto options = parseOptions(argc, argv);
        std::vector<Trial> trials;
        for (std::uint64_t pair = 1; pair <= options.pairs; ++pair) {
            const std::size_t first = pair % 2 == 1 ? 0 : 1;
            for (const auto mode : {first, 1 - first}) {
                std::cout << "Pair " << pair << ", " << queue_names[mode] << std::endl;
                trials.push_back(runTrial(options, pair, mode));
            }
        }
        writeReport(options, trials);
        std::cout << "Saved trial results and medians to " << options.output << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
