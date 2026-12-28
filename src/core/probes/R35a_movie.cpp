// Round 35 (R35a), both games: the members of the movie that the main menu plays in the background.

#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <string>

#include "RE/Bethesda/BSGraphics.h"
#include "RE/Bethesda/MoviePlayer.h"
#include "REL/Guarded.h"

#include "core/probe/Probe.h"

namespace re_bench::probe::r35a_movie
{
    namespace
    {
        struct Start
        {
            RE::Movie* movie = nullptr;
            std::uint32_t frame = 0;
        };

        bool isNear(const float a_one, const float a_other, const float a_most = 0.01F)
        {
            return std::abs(a_one - a_other) <= a_most;
        }

        /**
         * Whether the picture's place fits the screen: FO4VR leaves it alone, flat scales it to the screen's height or width and puts
         * half of what is free on each side.
         */
        std::string whyNotPlaced(Context& ctx, const RE::Movie& a_movie)
        {
            if (REL::Module::IsVR()) {
                return isNear(a_movie.scale, 1.0F) && isNear(a_movie.offsetX, 0.0F) && isNear(a_movie.offsetY, 0.0F) ? "" : "FO4VR's movie is scaled or moved";
            }
            // the Bink handle starts with the picture's width and height
            const auto size = REL::guarded_read<std::array<std::uint32_t, 2>>(a_movie.bink);
            const auto* state = RE::BSGraphics::State::GetSingleton();
            if (!size || !state || (*size)[0] == 0 || (*size)[1] == 0) {
                return "the Bink handle has no size";
            }
            const auto width = static_cast<float>((*size)[0]);
            const auto height = static_cast<float>((*size)[1]);
            const auto screenWidth = static_cast<float>(state->backBufferWidth);
            const auto screenHeight = static_cast<float>(state->backBufferHeight);
            ctx.note("sizes", std::format("the movie {:.0f} x {:.0f}, the screen {:.0f} x {:.0f}", width, height, screenWidth, screenHeight));
            const bool isScaled = isNear(a_movie.scale, screenHeight / height) || isNear(a_movie.scale, screenWidth / width);
            const bool isCentered =
                isNear(a_movie.offsetX, (screenWidth - width * a_movie.scale) / 2.0F, 1.5F) && isNear(a_movie.offsetY, (screenHeight - height * a_movie.scale) / 2.0F, 1.5F);
            return !isScaled ? "the scale isn't the screen's size by the movie's" : isCentered ? "" : "the offsets aren't half of what is free";
        }

        /**
         * The menu's movie goes on by itself: frame and skippedFrames grow, the rest stays what a playing movie has.
         */
        Step backgroundMovie(Context& ctx)
        {
            const auto* player = RE::MoviePlayer::GetSingleton();
            auto* movie = player ? player->GetCurrentMovie() : nullptr;
            auto& start = ctx.state<Start>();
            if (!movie || movie->state != RE::Movie::State::kPlayingInBackground) {
                return Step::skip("no movie plays in the background");
            }
            if (ctx.step() == 0) {
                start = { .movie = movie, .frame = movie->frame };
            }
            if (movie != start.movie) {
                return Step::skip("another movie has started");
            }
            // a second, in which a movie of 30 frames a second moves on
            if (ctx.frame() < 90) {
                return Step::next();
            }
            ctx.note("Movie",
                std::format("frame {} after {}, {} skipped, sound track {}, scale {:.3f}, offsets {:.1f} {:.1f}, opening {}, unk35 {}",
                    movie->frame,
                    start.frame,
                    movie->skippedFrames,
                    movie->soundTrack,
                    movie->scale,
                    movie->offsetX,
                    movie->offsetY,
                    movie->opening,
                    movie->unk35));
            if (!movie->bink || !movie->textures || !REL::guarded_read<std::uint64_t>(movie->textures)) {
                return Step::fail("a movie that plays has no handle or no textures");
            }
            // a loop starts over: what must not happen is a frame that stands still
            if (movie->frame == start.frame) {
                return Step::fail("the frame stands still");
            }
            if (movie->skippedFrames > movie->frame || movie->soundTrack > 31 || movie->opening) {
                return Step::fail("more frames skipped than played, no sound track, or still opening");
            }
            const auto wrong = whyNotPlaced(ctx, *movie);
            return wrong.empty() ? Step::pass("the movie's members say what plays") : Step::fail(wrong);
        }

        REBENCH_PROBE("R35a", "menu-movie", Safety::Safe,
            { .kind = Kind::Layout,
                .needs = { "menu:MainMenu" },
                .frameBudget = 150,
                .description =
                    "the main menu's background movie: its frame moves on, its handle and textures are there, and its scale and offsets fit the screen (1 and 0 on VR)" },
            backgroundMovie);
    }
}
