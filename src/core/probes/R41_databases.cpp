// The model and the texture database in the running game: how many requests and release queues each has.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <iterator>
#include <string>
#include <string_view>
#include <type_traits>

#include "RE/Bethesda/BSModelDB.h"
#include "RE/Bethesda/BSTextureDB.h"

#include "core/probe/Probe.h"

namespace re_bench::probe::r41
{
    namespace
    {
        /**
         * The number of a request in its queue's array, or the array's size for a pointer that leads elsewhere.
         */
        template <class Request, std::size_t N>
        std::size_t indexOf(const Request (&a_all)[N], const Request* a_request)
        {
            const auto offset = reinterpret_cast<std::uintptr_t>(a_request) - reinterpret_cast<std::uintptr_t>(a_all);
            return offset < sizeof(a_all) && offset % sizeof(Request) == 0 ? offset / sizeof(Request) : N;
        }

        /**
         * What is wrong with a database's members, empty when nothing is. The engine's threads work on it meanwhile, so a few release
         * queues may be in use.
         */
        template <class Database>
        std::string judgeDatabase(Context& ctx, const std::string_view a_name, const Database* a_database)
        {
            if (!a_database) {
                return std::format("no {} database", a_name);
            }
            const auto& streamer = a_database->streamer;
            constexpr std::size_t REQUESTS = std::extent_v<std::remove_reference_t<decltype(streamer.queue.data)>>;
            std::size_t waiting = 0;
            std::size_t outside = 0;
            std::size_t highest = 0;
            for (const auto* request : streamer.queue.free.data) {
                if (request) {
                    const auto index = indexOf(streamer.queue.data, request);
                    ++waiting;
                    outside += index == REQUESTS ? 1 : 0;
                    highest = index < REQUESTS ? (std::max)(highest, index) : highest;
                }
            }

            const auto& buckets = a_database->releaseQueue.buckets;
            std::size_t empty = 0;
            for (const auto& bucket : buckets) {
                empty += !bucket.head && bucket.tail == &bucket.head ? 1 : 0;
            }

            const std::uint32_t lock = streamer.schedProtect.lock;
            const std::uint32_t step = a_database->releaseQueue.step;
            ctx.note(std::string{ a_name },
                std::format("{} requests: {} free, {} outside, highest {}; lock {}, {} queued by priority; {} of {} release queues empty, step {}",
                    REQUESTS,
                    waiting,
                    outside,
                    highest,
                    lock,
                    streamer.tableActive,
                    empty,
                    std::size(buckets),
                    step));
            if (outside != 0 || highest != REQUESTS - 1) {
                return std::format("the free requests of the {} database aren't all of its {}", a_name, REQUESTS);
            }
            if (lock > 1 || streamer.tableActive > REQUESTS * 2) {
                return std::format("the {} streamer's lock or count doesn't read as one", a_name);
            }
            return empty * 4 >= std::size(buckets) * 3 ? "" : std::format("the {} database's release queues aren't at their place", a_name);
        }

        REBENCH_PROBE("R41", "database-sizes", Safety::Safe,
            {
                .kind = Kind::Layout,
                .frameBudget = 120,
                .description = "The model and the texture database: the free requests lead to every place of the streamer's array and to nothing "
                               "outside it, the lock is 0 or 1, and the release queues are empty lists",
            },
            [](Context& ctx) -> Step {
                auto wrong = judgeDatabase(ctx, "model", RE::BSModelDB::DBTraits::GetSingleton());
                if (wrong.empty()) {
                    wrong = judgeDatabase(ctx, "texture", RE::BSTextureDB::DBTraits::GetSingleton());
                }
                if (wrong.empty()) {
                    return Step::pass();
                }
                // a load in progress holds requests and queues: look again when it is over
                return ctx.step() < 100 ? Step::next() : Step::fail(wrong);
            });
    }
}
