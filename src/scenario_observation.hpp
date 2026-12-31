// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include "service_clock.hpp"

namespace cx::scenario_observation {
struct FileError {
    string code, message;
};
using ReadResult = std::expected<string, FileError>;
using WriteResult = std::expected<void, FileError>;

template<class F>
concept Reader = requires(F &files, const Path &path) {
    { files.read(path) } -> std::same_as<ReadResult>;
};
template<class F>
concept Writer = requires(F &files, const Path &path, const string &bytes) {
    { files.write(path, bytes) } -> std::same_as<WriteResult>;
};

struct Disk {
    [[nodiscard]] ReadResult read(const Path &path) const {
        try {
            return cx::read(path);
        } catch (const internal::Failure &error) {
            return std::unexpected(FileError{error.code, error.what()});
        } catch (const fs::filesystem_error &error) {
            return std::unexpected(FileError{"read", error.what()});
        }
    }
    [[nodiscard]] WriteResult write(const Path &path, const string &bytes) const {
        try {
            cx::write(path, bytes);
            return {};
        } catch (const internal::Failure &error) {
            return std::unexpected(FileError{error.code, error.what()});
        } catch (const fs::filesystem_error &error) {
            return std::unexpected(FileError{"write", error.what()});
        }
    }
};

// Service failures become command failures at this boundary. Never parse a
// fallback value or report a successful call after a failed publication.
template<Reader F>
Json load(F *files, const Path &path) {
    if (!files)
        fail("scenario", "missing scenario file reader");
    auto bytes = files->read(path);
    if (!bytes)
        fail(bytes.error().code, bytes.error().message);
    return Json::parse(*bytes);
}

template<services::ObservationClock C, Writer F>
class Recorder {
    C *clock;
    F *files;

public:
    Recorder(C *clock, F *files) : clock(clock), files(files) {
        if (!clock)
            fail("scenario", "missing observation clock");
        if (!files)
            fail("scenario", "missing scenario file writer");
    }

    template<class Run>
    [[nodiscard]] internal::ProcessResult measure(Json &evidence, Run run) {
        auto wall = clock->wall_now();
        if (!wall)
            fail("scenario", wall.error().message);
        evidence["unixMs"] = std::chrono::duration_cast<std::chrono::milliseconds>(
            wall->time_since_epoch()).count();
        auto start = clock->monotonic_now();
        if (!start)
            fail("scenario", start.error().message);
        auto result = run();
        auto stop = clock->monotonic_now();
        if (!stop)
            fail("scenario", stop.error().message);
        auto interval = services::elapsed(*start, *stop);
        if (!interval)
            fail("scenario", interval.error().message);
        evidence["elapsedMs"] = std::chrono::duration<double, std::milli>(*interval).count();
        return result;
    }

    void publish(const Path &path, const Json &record) {
        auto written = files->write(path, record.dump(2) + "\n");
        if (!written)
            fail(written.error().code, written.error().message);
    }
};
} // namespace cx::scenario_observation
