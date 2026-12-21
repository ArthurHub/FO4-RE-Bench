// Slice S18a: dialogue, quests and scenes. The quests' aliases, the topics' infos and the scenes are read from the loaded
// records; the dialogue item is built for a settler of the probe's own, which it deletes again. Starting a scene, a
// dialogue menu or a HUD animation is left as it is: the session is never saved.

#include <cmath>
#include <cstring>
#include <numbers>

#include "F4SE/RegistrationSetUnique.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe
{
    namespace
    {
        // WorkshopNPC, the game's settler: no faction of it fights the player
        constexpr std::uint32_t SETTLER = 0x20593;
        constexpr std::uint32_t PLACING_FRAMES = 900;
        constexpr std::uint32_t MENU_FRAMES = 300;
        constexpr std::size_t TOPIC_CAP = 4000;
        constexpr std::size_t ON_END_CALLS = 64;

        std::string className(const void* object)
        {
            const auto rtti = re::rttiName(object);
            return rtti ? rtti->name : object ? "no object" : "null";
        }

        /**
         * Each alias's class by its RTTI against its QType(), TYPE_ID and GetVMTypeID(); a location alias's externalQuest
         * against its QExternalQuest(); a filled reference alias's GetActorReference() against the reference's RTTI.
         */
        std::string checkAliases(Context& ctx)
        {
            std::size_t aliases = 0, filled = 0, actors = 0, active = 0;
            for (auto* quest : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESQuest>()) {
                if (!quest) {
                    continue;
                }
                if (quest->GetActive() != quest->HasFlag(RE::QuestFlag::kActive)) {
                    return std::format("quest {:08X}: GetActive {} against kActive", quest->GetFormID(), quest->GetActive());
                }
                active += quest->GetActive();
                for (auto* alias : quest->aliases) {
                    if (!alias) {
                        continue;
                    }
                    ++aliases;
                    const auto name = className(alias);
                    const std::string_view type{ alias->QType().c_str() };
                    RE::VMTypeID expected = RE::BGSBaseAlias::TYPE_ID;
                    if (name == "BGSRefAlias") {
                        expected = RE::BGSRefAlias::TYPE_ID;
                    } else if (name == "BGSLocAlias") {
                        expected = RE::BGSLocAlias::TYPE_ID;
                        const auto* loc = static_cast<RE::BGSLocAlias*>(alias);
                        if (loc->QExternalQuest() != loc->externalQuest) {
                            return std::format("loc alias {} of {:08X}: externalQuest isn't QExternalQuest()", alias->aliasID, quest->GetFormID());
                        }
                    } else if (name == "BGSRefCollectionAlias") {
                        expected = RE::BGSRefCollectionAlias::TYPE_ID;
                    } else {
                        return std::format("alias {} of {:08X} is a {}", alias->aliasID, quest->GetFormID(), name);
                    }
                    if (alias->GetVMTypeID() != expected) {
                        return std::format("alias {} of {:08X} ({}, QType {}): GetVMTypeID {}", alias->aliasID, quest->GetFormID(), name, type, alias->GetVMTypeID());
                    }
                    if (name != "BGSLocAlias") {
                        const auto* ref = static_cast<RE::BGSRefAlias*>(alias);
                        if (auto* held = ref->GetReference()) {
                            ++filled;
                            const auto heldClass = className(held);
                            const bool isActor = heldClass == "Actor" || heldClass == "PlayerCharacter";
                            actors += isActor;
                            if ((ref->GetActorReference() != nullptr) != isActor) {
                                return std::format("alias {} of {:08X} holds a {} but GetActorReference says {}",
                                    alias->aliasID,
                                    quest->GetFormID(),
                                    heldClass,
                                    ref->GetActorReference() != nullptr);
                            }
                        }
                    }
                }
            }
            ctx.note("aliases", std::to_string(aliases));
            ctx.note("filled ref aliases", std::to_string(filled));
            ctx.note("of them actors", std::to_string(actors));
            ctx.note("active quests", std::to_string(active));
            return filled ? "" : "no reference alias is filled";
        }

        /**
         * A topic's info tree against GetParentInfoGroup: each info hangs under its group's node, or the root without one.
         */
        std::string checkInfoTree(RE::TESTopic& topic)
        {
            auto* tree = topic.infoTree;
            if (!tree || !topic.topicInfos) {
                return "";
            }
            auto* nodes = tree->GetNodes();
            for (std::uint32_t i = 0; i < topic.numTopicInfos; ++i) {
                auto* info = topic.topicInfos[i];
                if (!info) {
                    continue;
                }
                auto* group = info->GetParentInfoGroup();
                const auto& parent = group ? nodes[group->infoIndex] : tree->root;
                bool found = false;
                std::uint32_t walked = 0;
                for (auto child = parent.firstChild; child != 0xFFFF && walked <= topic.numTopicInfos; child = nodes[child].nextSibling, ++walked) {
                    if (child == i) {
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    return std::format("topic {:08X}: info {} isn't under its group's node", topic.GetFormID(), i);
                }
            }
            return "";
        }

        /**
         * The topics' info trees, the infos' scenes and speakers and the responses' idles by RTTI, and StartSceneOnEnd: null
         * for an info without kStartSceneOnEnd, the info's scene for one with it and a scene.
         */
        std::string checkTopics(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto handle = player->GetHandle();
            std::size_t topics = 0, scenes = 0, speakers = 0, idles = 0, onEnd = 0;
            RE::TESTopicInfo* started = nullptr;
            for (auto* topic : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESTopic>()) {
                if (!topic || topics >= TOPIC_CAP) {
                    continue;
                }
                ++topics;
                if (const auto error = checkInfoTree(*topic); !error.empty()) {
                    return error;
                }
                for (std::uint32_t i = 0; topic->topicInfos && i < topic->numTopicInfos; ++i) {
                    auto* info = topic->topicInfos[i];
                    if (!info) {
                        continue;
                    }
                    auto* scene = info->GetScene();
                    if (scene && className(scene) != "BGSScene") {
                        return std::format("info {:08X}: GetScene gave a {}", info->GetFormID(), className(scene));
                    }
                    scenes += scene != nullptr;
                    if (auto* speaker = info->GetSpeaker(); speaker) {
                        if (className(speaker) != "TESNPC") {
                            return std::format("info {:08X}: GetSpeaker gave a {}", info->GetFormID(), className(speaker));
                        }
                        ++speakers;
                    }
                    for (auto* response = info->responses.head; response; response = response->pNext) {
                        if (auto* idle = response->GetSpeakerIdle(); idle) {
                            if (className(idle) != "TESIdleForm") {
                                return std::format("info {:08X}: GetSpeakerIdle gave a {}", info->GetFormID(), className(idle));
                            }
                            ++idles;
                        }
                    }
                    if (!info->IsStartSceneOnEnd() && onEnd < ON_END_CALLS) {
                        ++onEnd;
                        if (auto* result = info->StartSceneOnEnd(handle)) {
                            return std::format("info {:08X} without kStartSceneOnEnd started {:08X}", info->GetFormID(), result->GetFormID());
                        }
                    } else if (info->IsStartSceneOnEnd() && scene && !started) {
                        started = info;
                        if (auto* result = info->StartSceneOnEnd(handle); result != scene) {
                            return std::format("info {:08X} with kStartSceneOnEnd: StartSceneOnEnd gave {} for its scene {:08X}",
                                info->GetFormID(),
                                className(result),
                                scene->GetFormID());
                        }
                        info->StartScene(player);
                    }
                }
            }
            ctx.note("topics", std::to_string(topics));
            ctx.note("infos with a scene", std::to_string(scenes));
            ctx.note("infos with a speaker", std::to_string(speakers));
            ctx.note("responses with an idle", std::to_string(idles));
            ctx.note("scene started on end", started ? std::format("{:08X}", started->GetFormID()) : "none");
            if (!scenes || !speakers || !idles || !started) {
                return "a kind of answer never came: see the notes";
            }
            return "";
        }

        /**
         * The scenes' actions: each NPC response action has its class's vtable, each player dialogue action's
         * GetCurrentTopicInfo is null or an info of that action's topics. SetSceneActive(false) on an idle scene clears
         * kQueueActive and leaves kActive off; ResetAllSceneActions runs on it.
         */
        std::string checkScenes(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto responseVtable = RE::VTABLE::BGSSceneActionNPCResponseDialogue[0].address();
            std::size_t responses = 0, playerActions = 0, answered = 0;
            RE::BGSScene* idle = nullptr;
            for (auto* scene : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSScene>()) {
                if (!scene) {
                    continue;
                }
                if (!idle && !(scene->niFlags.flags & std::to_underlying(RE::BGSScene::BOOL_BITS::kActive))) {
                    idle = scene;
                }
                for (auto* action : scene->actions) {
                    const auto name = className(action);
                    if (name == "BGSSceneActionNPCResponseDialogue") {
                        ++responses;
                        if (*reinterpret_cast<const std::uintptr_t*>(action) != responseVtable) {
                            return std::format("scene {:08X}: an NPC response action's vtable isn't VTABLE::BGSSceneActionNPCResponseDialogue", scene->GetFormID());
                        }
                    } else if (name == "BGSSceneActionPlayerDialogue") {
                        ++playerActions;
                        auto* dialogue = static_cast<RE::BGSSceneActionPlayerDialogue*>(action);
                        auto* info = dialogue->GetCurrentTopicInfo(scene, player, RE::BGSSceneAction::kPositive);
                        if (info) {
                            ++answered;
                            if (className(info) != "TESTopicInfo") {
                                return std::format("scene {:08X}: GetCurrentTopicInfo gave a {}", scene->GetFormID(), className(info));
                            }
                        }
                    }
                }
            }
            if (!idle) {
                return "no idle scene";
            }
            constexpr auto QUEUED = std::to_underlying(RE::BGSScene::BOOL_BITS::kQueueActive);
            idle->niFlags.flags |= QUEUED;
            idle->SetSceneActive(false);
            if (idle->niFlags.flags & (QUEUED | std::to_underlying(RE::BGSScene::BOOL_BITS::kActive))) {
                return std::format("scene {:08X}: SetSceneActive(false) left niFlags {:X}", idle->GetFormID(), idle->niFlags.flags);
            }
            idle->ResetAllSceneActions();
            RE::DialogueMenuUtils::ShowSpeechChallengeAnim();
            ctx.note("NPC response actions", std::to_string(responses));
            ctx.note("player dialogue actions", std::to_string(playerActions));
            ctx.note("of them with an info for the player", std::to_string(answered));
            ctx.note("idle scene", std::format("{:08X}", idle->GetFormID()));
            return responses && answered ? "" : "no NPC response action or no player dialogue info: see the notes";
        }

        struct ItemState
        {
            RE::ObjectRefHandle handle;
            std::uint32_t waited = 0;
        };

        /**
         * Counts an info's TESResponse lines.
         */
        std::uint32_t countResponses(const RE::TESTopicInfo& info)
        {
            std::uint32_t count = 0;
            for (auto* response = info.responses.head; response; response = response->pNext) {
                ++count;
            }
            return count;
        }

        /**
         * Builds a DialogueItem for the settler with an info of its own voice-neutral topics and compares it with the info's
         * records: who, what topic and quest, each line's text, percent and speaker idle. The item's destructor frees them.
         */
        std::string checkDialogueItem(Context& ctx, RE::TESObjectREFR& settler)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            std::size_t tried = 0;
            for (auto* topic : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESTopic>()) {
                if (!topic || !topic->ownerQuest || !topic->topicInfos) {
                    continue;
                }
                for (std::uint32_t i = 0; i < topic->numTopicInfos && tried < 200; ++i) {
                    auto* info = topic->topicInfos[i];
                    if (!info || info->GetSpeaker() || !info->responses.head) {
                        continue;
                    }
                    ++tried;
                    RE::DialogueItem item;
                    if (!topic->InitDialogueItem(item, &settler, player, info, nullptr)) {
                        continue;
                    }
                    if (item.info != info || item.topic != topic || item.quest != topic->ownerQuest || item.speaker != &settler) {
                        return std::format("info {:08X}: the item holds info {}, topic {}, quest {}, speaker {}",
                            info->GetFormID(),
                            item.info == info,
                            item.topic == topic,
                            item.quest == topic->ownerQuest,
                            item.speaker == &settler);
                    }
                    if (item.responses.size() != countResponses(*info)) {
                        return std::format("info {:08X}: {} lines in the item, {} in the info", info->GetFormID(), item.responses.size(), countResponses(*info));
                    }
                    auto* line = info->responses.head;
                    for (auto* response : item.responses) {
                        const char* text = line->GetResponseText();
                        if (!response || std::strcmp(response->text.c_str(), text ? text : "") != 0 || response->percent != line->data.percent ||
                            response->speakerIdle != line->GetSpeakerIdle() || response->useEmotion != line->data.useEmotion) {
                            return std::format("info {:08X}: a line of the item isn't the info's", info->GetFormID());
                        }
                        line = line->pNext;
                    }
                    ctx.note("info",
                        std::format("{:08X}, {} lines, voice {}", info->GetFormID(), item.responses.size(), item.responses.empty() ? "" : item.responses[0]->voice.c_str()));
                    ctx.note("infos tried", std::to_string(tried));
                    return "";
                }
            }
            return std::format("InitDialogueItem built no item from {} infos", tried);
        }

        /**
         * Places the settler, waits for its 3D, then builds the item and checks the dialogue state of a scene with no
         * dialogue: IsPlayerInDialogue false and the settler not the current speaker. Deletes the settler at the end.
         */
        Step runDialogueItem(Context& ctx)
        {
            auto& state = ctx.state<ItemState>();
            if (ctx.step() == 0) {
                auto* base = RE::TESForm::GetFormByID<RE::TESNPC>(SETTLER);
                if (!base) {
                    return Step::fail("there is no settler");
                }
                const auto& player = *RE::PlayerCharacter::GetSingleton();
                auto position = player.data.location;
                position.x += std::sin(player.data.angle.z) * 250.0f;
                position.y += std::cos(player.data.angle.z) * 250.0f;
                state.handle = f4cf::game::placeInWorld(*base, position, player.data.angle.z + std::numbers::pi_v<float>);
                const auto reference = state.handle ? state.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return Step::fail("the settler wasn't placed");
                }
                ctx.ownRef(reference->GetFormID());
                return Step::next();
            }
            const auto reference = state.handle ? state.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (reference && !reference->Get3D() && ++state.waited < PLACING_FRAMES) {
                return Step::next();
            }
            std::string error = reference && reference->Get3D() ? checkDialogueItem(ctx, *reference) : "the settler has no 3D";
            if (error.empty()) {
                const auto* topics = RE::MenuTopicManager::GetSingleton();
                if (RE::IsPlayerInDialogue() || (topics && topics->IsCurrentSpeaker(state.handle))) {
                    error = "the player is in dialogue with no menu open";
                }
            }
            if (reference) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    f4cf::game::deleteReference(*reference);
                });
            }
            return error.empty() ? Step::pass() : Step::fail(error);
        }

        /**
         * Opens the dialogue menu with OpenMenu, waits for the UI to list it, notes what the dialogue state says then, and
         * closes it with CloseMenu.
         */
        Step runDialogueMenu(Context& ctx)
        {
            auto& opened = ctx.state<std::int32_t>(); // 0 waiting to open, 1 open and closing
            const auto* ui = RE::UI::GetSingleton();
            const bool open = ui && ui->GetMenuOpen<RE::DialogueMenu>();
            if (ctx.step() == 0) {
                if (open) {
                    return Step::fail("the dialogue menu is open already");
                }
                RE::DialogueMenuUtils::OpenMenu();
                return Step::next();
            }
            if (opened == 0) {
                if (!open) {
                    return ctx.frame() < MENU_FRAMES ? Step::next() : Step::fail("OpenMenu didn't open the dialogue menu");
                }
                const auto* topics = RE::MenuTopicManager::GetSingleton();
                ctx.note("menuOpen", topics && topics->menuOpen ? "true" : "false");
                ctx.note("IsPlayerInDialogue", RE::IsPlayerInDialogue() ? "true" : "false");
                opened = 1;
                RE::DialogueMenuUtils::CloseMenu();
                return Step::next();
            }
            if (open) {
                return ctx.frame() < 2 * MENU_FRAMES ? Step::next() : Step::fail("CloseMenu didn't close the dialogue menu");
            }
            return Step::pass();
        }
    }

    REBENCH_PROBE("S18a", "quests", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "each quest's GetActive is its kActive; each alias's RTTI fits its QType, VM type and location fields; filled reference aliases give their actor",
        },
        [](Context& ctx) -> Step {
            const auto error = checkAliases(ctx);
            return error.empty() ? Step::pass() : Step::fail(error);
        });

    namespace
    {
        /**
         * A reference alias that holds an actor, registered in a RegistrationSetUnique: grouped under the actor's form ID
         * (Unregister by that ID finds it), a twin refused, and Unregister by the alias takes it out once.
         */
        std::string checkAliasRegistry(Context& ctx)
        {
            RE::BGSRefAlias* alias = nullptr;
            for (auto* quest : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESQuest>()) {
                for (auto* candidate : quest ? quest->aliases : decltype(quest->aliases){}) {
                    if (candidate && className(candidate) == "BGSRefAlias" && static_cast<RE::BGSRefAlias*>(candidate)->GetActorReference()) {
                        alias = static_cast<RE::BGSRefAlias*>(candidate);
                        break;
                    }
                }
                if (alias) {
                    break;
                }
            }
            if (!alias) {
                return "no reference alias holds an actor";
            }
            const auto actorID = alias->GetActorReference()->GetFormID();
            ctx.note("alias", std::format("{} of {:08X}, actor {:08X}", alias->aliasID, alias->owningQuest->GetFormID(), actorID));
            F4SE::RegistrationSetUnique<> unique{ "OnS18aAlias" };
            if (!unique.Register(alias)) {
                return "Register(alias) refused";
            }
            if (unique.Register(alias)) {
                return "Register(alias) took a twin";
            }
            if (!unique.Unregister(actorID)) {
                return "the registration isn't under the actor's form ID";
            }
            if (!unique.Register(alias) || !unique.Unregister(alias) || unique.Unregister(alias)) {
                return "Unregister(alias) didn't take it out exactly once";
            }
            return "";
        }
    }

    REBENCH_PROBE("S18a", "alias-registry", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "a RegistrationSetUnique takes a reference alias under the form ID of the actor it holds, once",
        },
        [](Context& ctx) -> Step {
            const auto error = checkAliasRegistry(ctx);
            return error.empty() ? Step::pass() : Step::fail(error);
        });

    REBENCH_PROBE("S18a", "topics", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "info trees follow the info groups; infos' scenes, speakers and lines' idles are those classes; StartSceneOnEnd heeds kStartSceneOnEnd",
        },
        [](Context& ctx) -> Step {
            const auto error = checkTopics(ctx);
            return error.empty() ? Step::pass() : Step::fail(error);
        });

    REBENCH_PROBE("S18a", "scenes", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "NPC response actions have their vtable, player dialogue actions give infos, SetSceneActive clears kQueueActive",
        },
        [](Context& ctx) -> Step {
            const auto error = checkScenes(ctx);
            return error.empty() ? Step::pass() : Step::fail(error);
        });

    REBENCH_PROBE("S18a", "dialogue-item", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = PLACING_FRAMES + 10,
            .description = "InitDialogueItem fills a DialogueItem for a settler with the info's lines, text, idles and quest; no dialogue without the menu",
        },
        runDialogueItem);

    REBENCH_PROBE("S18a", "dialogue-menu", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 2 * MENU_FRAMES + 10,
            .description = "DialogueMenuUtils opens and closes the dialogue menu",
        },
        runDialogueMenu);
}
