// Round 32 (R32), third batch, functions of forms, the world and the menus: each is asked about every form or reference there is, and
// its answer is worked out again from the members.

#include <cfloat>
#include <set>

#include "RE/Bethesda/BSExtraData.h"
#include "RE/Bethesda/MagicItems.h"
#include "RE/Bethesda/TES.h"
#include "RE/Bethesda/TESFaction.h"
#include "RE/Bethesda/TESWorldSpace.h"
#include "RE/Bethesda/UI.h"

#include "core/probes/R32_common.h"

namespace re_bench::probe::r32c_forms
{
    namespace
    {
        using namespace r32_common;

        constexpr std::uint16_t GET_IS_SEX = 0x46;
        constexpr std::uint16_t GET_BASE_VALUE = 0x115;
        constexpr std::uint16_t GET_PERMANENT_VALUE = 0x1EE;

        RE::PlayerCharacter& player()
        {
            return *RE::PlayerCharacter::GetSingleton();
        }

        bool isNear(const float a_left, const float a_right, const float a_within = 0.01F)
        {
            return std::abs(a_left - a_right) <= a_within;
        }

        std::string named(const RE::TESForm& a_form)
        {
            return std::format("{:08X}", a_form.GetFormID());
        }

        /**
         * The area and the costliest effect of a spell, a chem or an enchantment.
         */
        void effects(Tally& a_tally, RE::MagicItem& a_item)
        {
            std::int32_t largest = 0;
            bool any = false;
            for (const auto* effect : a_item.listOfEffects) {
                if (effect && effect->effectSetting && !effect->effectSetting->data.flags.all(RE::EffectSetting::EffectSettingData::Flag::kNoArea)) {
                    largest = (std::max)(largest, effect->data.area);
                    any = any || effect->data.area > 0;
                }
            }
            a_tally.that(a_item.GetLargestArea() == largest, "MagicItem::GetLargestArea", [&] {
                return std::format("{}, not {} for {}", a_item.GetLargestArea(), largest, named(a_item));
            });
            a_tally.that(a_item.HasAreaEffect() == any, "MagicItem::HasAreaEffect", [&] {
                return std::format("{} for {}", !any, named(a_item));
            });
            // one past the last delivery is any; the search leaves out the effects whose setting has this flag
            constexpr auto ANY = static_cast<RE::MagicSystem::Delivery>(5);
            constexpr std::uint32_t LEFT_OUT = 1U << 24;
            const auto* costliest = a_item.GetCostliestEffect(ANY, false);
            std::int32_t cost = -1;
            for (const auto* effect : a_item.listOfEffects) {
                if (effect && effect->effectSetting && (effect->effectSetting->data.flags.underlying() & LEFT_OUT) == 0) {
                    cost = (std::max)(cost, static_cast<std::int32_t>(effect->GetCost(nullptr)));
                }
            }
            const bool isIts = costliest && std::ranges::find(a_item.listOfEffects, costliest) != a_item.listOfEffects.end();
            a_tally.that(cost < 0 ? !costliest : isIts && static_cast<std::int32_t>(costliest->GetCost(nullptr)) == cost, "MagicItem::GetCostliestEffect", [&] {
                return std::format("{} for {}, whose costliest is {}", isIts ? std::to_string(costliest->GetCost(nullptr)) : "not one of its own", named(a_item), cost);
            });
        }

        RE::COMBAT_WEAPON_TYPE kindOf(const RE::WEAPON_TYPE a_type)
        {
            switch (a_type) {
            case RE::WEAPON_TYPE::kBow:
                return RE::COMBAT_WEAPON_TYPE::kBow;
            case RE::WEAPON_TYPE::kStaff:
                return RE::COMBAT_WEAPON_TYPE::kStaff;
            case RE::WEAPON_TYPE::kGun:
                return RE::COMBAT_WEAPON_TYPE::kGun;
            case RE::WEAPON_TYPE::kMine:
                return RE::COMBAT_WEAPON_TYPE::kMine;
            default:
                return RE::COMBAT_WEAPON_TYPE::kMelee;
            }
        }

        void weapons(Tally& a_tally)
        {
            for (const auto* weapon : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectWEAP>()) {
                if (!weapon) {
                    continue;
                }
                const auto type = weapon->weaponData.type.get();
                const auto got = weapon->GetCombatWeaponType(nullptr);
                const bool thrown = got == RE::COMBAT_WEAPON_TYPE::kGrenade || got == RE::COMBAT_WEAPON_TYPE::kThrown;
                a_tally.that(type == RE::WEAPON_TYPE::kGrenade ? thrown : got == kindOf(type), "TESObjectWEAP::GetCombatWeaponType", [&] {
                    return std::format("{} for type {} of {}", std::to_underlying(got), std::to_underlying(type), named(*weapon));
                });
            }
        }

        /**
         * Which sex a perk asks for and which SPECIAL, from its conditions.
         */
        void perks(Tally& a_tally)
        {
            const auto* own = player().GetNPC();
            const auto sex = own ? static_cast<std::intptr_t>(const_cast<RE::TESNPC*>(own)->GetSex()) : 0;
            for (const auto* perk : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSPerk>()) {
                if (!perk) {
                    continue;
                }
                bool attainable = true;
                RE::ActorValueInfo* special = nullptr;
                bool asks = false;
                for (const auto* item = perk->perkConditions.head; item; item = item->next) {
                    const auto function = static_cast<std::uint16_t>(item->data.functionData.function.get());
                    if (function == GET_IS_SEX) {
                        attainable = reinterpret_cast<std::intptr_t>(item->data.functionData.param[0]) == sex;
                    }
                    if (!asks && (function == GET_BASE_VALUE || function == GET_PERMANENT_VALUE)) {
                        special = static_cast<RE::ActorValueInfo*>(item->data.functionData.param[0]);
                        asks = special != nullptr;
                    }
                }
                a_tally.that(perk->IsPerkAttainable(&player()) == attainable, "BGSPerk::IsPerkAttainable", [&] {
                    return std::format("{} for {}", !attainable, named(*perk));
                });
                auto* got = reinterpret_cast<RE::ActorValueInfo*>(const_cast<RE::BGSPerk*>(perk));
                std::uint32_t value = 99;
                perk->GetSPECIALForPerk(got, value);
                a_tally.that(got == special && value <= 100, "BGSPerk::GetSPECIALForPerk", [&] {
                    return std::format("{}, {} for {}", got ? named(*got) : "none", value, named(*perk));
                });
            }
        }

        /**
         * An NPC's height, relationships and its one actor.
         */
        void npcs(Tally& a_tally)
        {
            for (const auto& actor : highActors()) {
                auto* npc = actor->GetNPC();
                if (!npc) {
                    continue;
                }
                const float low = (std::min)(npc->height, npc->heightMax);
                const float high = (std::max)(npc->height, npc->heightMax);
                const auto* race = npc->GetFormRace();
                const float factor = race && npc->GetFormID() != 7 ? race->data.height[std::to_underlying(npc->GetSex())] : 1.0F;
                const float got = npc->GetNPCHeight(actor.get(), nullptr);
                a_tally.that(got >= low * factor - 0.01F && got <= high * factor + 0.01F, "TESNPC::GetNPCHeight", [&] {
                    return std::format("{}, not in {} to {} times {}", got, low, high, factor);
                });
                if (npc->IsUnique() && actor.get() != &player()) {
                    a_tally.that(RE::TESNPC::GetUniqueActor(npc) == actor.get(), "TESNPC::GetUniqueActor", [&] {
                        return "another for " + named(*npc);
                    });
                }
            }
            // Dogmeat is there from the start of the game, wherever the player is
            const auto* dogmeat = RE::TESForm::GetFormByID<RE::Actor>(0x1D162);
            if (auto* npc = dogmeat ? const_cast<RE::Actor*>(dogmeat)->GetNPC() : nullptr; npc && npc->IsUnique()) {
                const auto* got = RE::TESNPC::GetUniqueActor(npc);
                a_tally.that(got == dogmeat, "TESNPC::GetUniqueActor", [&] {
                    return got ? named(*got) + " for Dogmeat" : std::string("none for Dogmeat");
                });
            }
            const auto& types = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSAssociationType>();
            for (const auto* npc : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESNPC>()) {
                if (!npc || !npc->relationships) {
                    continue;
                }
                for (auto* type : types) {
                    bool has = false;
                    for (const auto* relationship : *npc->relationships) {
                        has = has || (relationship && relationship->assocType == type);
                    }
                    a_tally.that(npc->HasAssociationType(type) == has, "TESNPC::HasAssociationType", [&] {
                        return std::format("{} for {}", !has, named(*npc));
                    });
                }
            }
        }

        /**
         * A bounty of a faction's own on an NPC, put on and taken off.
         */
        void bounty(Tally& a_tally)
        {
            auto* npc = player().GetNPC();
            for (auto* faction : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESFaction>()) {
                if (!faction || faction->crimeGoldMap || !npc) {
                    continue;
                }
                faction->SetCrimeGoldValue(npc, 25);
                const auto* map = faction->crimeGoldMap;
                const bool set = map && map->find(npc) != map->end() && map->find(npc)->second == 25;
                faction->SetCrimeGoldValue(npc, 0);
                a_tally.that(set && !faction->crimeGoldMap, "TESFaction::SetCrimeGoldValue", [&] {
                    return std::format("set {}, map {} afterwards", set, faction->crimeGoldMap ? "left" : "gone");
                });
                break;
            }
        }

        void ammunition(Tally& a_tally)
        {
            for (auto* ammo : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESAmmo>()) {
                if (!ammo || ammo->data.health > 0) {
                    continue;
                }
                const auto want = player().GetInventoryObjectCount(ammo);
                a_tally.that(RE::TESAmmo::GetInventoryAmmoTotal(player(), ammo) == want, "TESAmmo::GetInventoryAmmoTotal", [&] {
                    return std::format("{}, not {} of {}", RE::TESAmmo::GetInventoryAmmoTotal(player(), ammo), want, named(*ammo));
                });
            }
        }

        /**
         * The locks, names and first references of the player's cell.
         */
        void cell(Tally& a_tally)
        {
            auto* own = player().parentCell;
            std::set<RE::TESObject*> asked;
            for (const auto& reference : own->references) {
                if (!reference || !reference->extraList) {
                    continue;
                }
                const auto* lock = reference->extraList->GetByType<RE::ExtraLock>();
                const auto* teleport = reference->extraList->GetByType<RE::ExtraTeleport>();
                if (lock || !teleport) {
                    a_tally.that(reference->GetExtraLock() == lock, "TESObjectREFR::GetExtraLock", [&] {
                        return "another lock for " + named(*reference);
                    });
                }
                auto* base = reference->GetObjectReference();
                if (base && asked.size() < 200 && asked.insert(base).second) {
                    const auto* got = own->GetFirstRefr(base, true);
                    const RE::TESObjectREFR* want = nullptr;
                    for (const auto& other : own->references) {
                        if (other && other->GetObjectReference() == base && !other->IsDeleted()) {
                            want = other.get();
                        }
                    }
                    a_tally.that(got == want, "TESObjectCELL::GetFirstRefr", [&] {
                        return std::format("{}, not {}", got ? named(*got) : "none", want ? named(*want) : "none");
                    });
                }
            }
            const auto& name = player().GetMapNameForLocation();
            if (own->IsInterior()) {
                a_tally.that(name.c_str() == std::string_view(own->GetFullName()), "TESObjectREFR::GetMapNameForLocation", [&] {
                    return std::format("'{}', not '{}'", name.c_str(), own->GetFullName());
                });
            } else if (own->worldSpace) {
                a_tally.that(std::string_view(name.c_str()) == own->worldSpace->GetMapNameForLocation(player().data.location).c_str(), "TESObjectREFR::GetMapNameForLocation");
            }
            RE::NiPoint3 position(FLT_MAX, 0.0F, 0.0F);
            RE::NiPoint3 angle;
            own->DetermineCOCPlacement(position, angle);
            float nearest = FLT_MAX;
            for (const auto& reference : own->references) {
                nearest = reference ? (std::min)(nearest, (reference->data.location - position).Length()) : nearest;
            }
            a_tally.that(nearest < 500.0F, "TESObjectCELL::DetermineCOCPlacement", [&] {
                return std::format("({:.0f}, {:.0f}, {:.0f}) is {:.0f} units from the next reference", position.x, position.y, position.z, nearest);
            });
        }

        /**
         * What is loaded, how high the water is and which references are near.
         */
        void world(Tally& a_tally)
        {
            auto* tes = RE::TES::GetSingleton();
            auto* own = player().parentCell;
            const auto& here = player().data.location;
            const RE::NiPoint3 distant(here.x + 4096.0F * 100.0F, here.y, here.z);
            const bool interior = tes->interiorCell != nullptr;
            a_tally.that(tes->IsCoordInLoadedArea(here) && tes->IsCoordInLoadedArea(distant) == interior, "TES::IsCoordInLoadedArea", [&] {
                return std::format("here {}, a hundred cells away {}", tes->IsCoordInLoadedArea(here), tes->IsCoordInLoadedArea(distant));
            });
            std::uint32_t others = 0;
            a_tally.that(tes->IsCellInLoadedArea(own, false), "TES::IsCellInLoadedArea", [] {
                return std::string("not the player's cell");
            });
            forEachForm<RE::TESObjectCELL>([&](RE::TESObjectCELL& a_cell) {
                if (&a_cell != own && a_cell.IsInterior() && ++others < 50) {
                    a_tally.that(!tes->IsCellInLoadedArea(&a_cell, false), "TES::IsCellInLoadedArea", [&] {
                        return "says so of " + named(a_cell);
                    });
                }
            });
            for (const auto& reference : own->references) {
                if (reference && reference->GetFormType() != RE::ENUM_FORM_ID::kACHR) {
                    a_tally.that(tes->CanAttach3D(reference.get()) == (!reference->IsDeleted() && !reference->IsDisabled()), "TES::CanAttach3D", [&] {
                        return "wrong for " + named(*reference);
                    });
                }
            }
            float height = -FLT_MAX;
            if (own->GetWaterHeight(here, height, nullptr)) {
                a_tally.that(isNear(tes->GetWaterHeight(here), height, 1.0F), "TES::GetWaterHeight", [&] {
                    return std::format("{}, the cell has {}", tes->GetWaterHeight(here), height);
                });
            }
        }

        /**
         * Every open menu is visible when it is on the stack and its movie is.
         */
        void menus(Tally& a_tally)
        {
            auto* ui = RE::UI::GetSingleton();
            for (const auto& [name, entry] : ui->menuMap) {
                const auto* menu = entry.menu.get();
                const bool visible = ui->IsMenuVisible(name);
                a_tally.that(menu ? !visible || menu->OnStack() : !visible, "UI::IsMenuVisible", [&] {
                    return std::format("'{}' is {}", name.c_str(), menu ? "not on the stack" : "closed");
                });
            }
            a_tally.that(ui->IsMenuVisible("HUDMenu") == ui->GetMenuOpen("HUDMenu"), "UI::IsMenuVisible", [] {
                return std::string("the HUD is open and not visible");
            });
        }

        Step forms(Context& ctx)
        {
            Tally tally;
            auto* data = RE::TESDataHandler::GetSingleton();
            for (auto* spell : data->GetFormArray<RE::SpellItem>()) {
                if (spell) {
                    effects(tally, *spell);
                }
            }
            for (auto* chem : data->GetFormArray<RE::AlchemyItem>()) {
                if (chem) {
                    effects(tally, *chem);
                }
            }
            weapons(tally);
            perks(tally);
            npcs(tally);
            bounty(tally);
            ammunition(tally);
            return tally.result(ctx);
        }

        Step places(Context& ctx)
        {
            Tally tally;
            cell(tally);
            world(tally);
            menus(tally);
            for (const auto& actor : highActors()) {
                auto* package = actor->currentProcess ? actor->currentProcess->currentPackage.package : nullptr;
                if (package && !package->packLoc) {
                    tally.that(package->GetLocationReference(actor.get()) == actor.get(), "TESPackage::GetLocationReference", [&] {
                        return "not the actor for a package without a location, " + named(*package);
                    });
                } else if (package) {
                    const auto* got = package->GetLocationReference(actor.get());
                    tally.that(!got || got == actor.get() || got->GetFormType() == RE::ENUM_FORM_ID::kREFR || got->GetFormType() == RE::ENUM_FORM_ID::kACHR,
                        "TESPackage::GetLocationReference");
                }
            }
            return tally.result(ctx);
        }

        struct Found
        {
            std::set<const RE::TESObjectREFR*> references;
        };

        bool collect(RE::TESObjectREFR* a_reference, const std::int64_t a_data)
        {
            reinterpret_cast<Found*>(a_data)->references.insert(a_reference);
            return false;
        }

        bool stopAtOnce(RE::TESObjectREFR* a_reference, const std::int64_t a_data)
        {
            reinterpret_cast<Found*>(a_data)->references.insert(a_reference);
            return true;
        }

        /**
         * The references near the player outside, against those of the loaded cells.
         */
        Step nearby(Context& ctx)
        {
            constexpr float RADIUS = 1500.0F;
            auto* own = player().parentCell;
            auto* worldspace = own ? own->worldSpace : nullptr;
            if (!worldspace) {
                return Step::skip("the player is in no worldspace");
            }
            const auto& here = player().data.location;
            Found found;
            worldspace->EnumReferencesCloseToPoint(here, RADIUS, here, RADIUS, collect, reinterpret_cast<std::int64_t>(&found));
            Found first;
            worldspace->EnumReferencesCloseToPoint(here, RADIUS, here, RADIUS, stopAtOnce, reinterpret_cast<std::int64_t>(&first));
            std::uint32_t missing = 0;
            std::uint32_t inCell = 0;
            for (const auto& reference : own->references) {
                if (reference && !reference->IsDeleted() && !reference->IsDisabled() && (reference->data.location - here).Length() < RADIUS * 0.8F) {
                    ++inCell;
                    missing += !found.references.contains(reference.get());
                }
            }
            ctx.note("references",
                std::format("{} found, {} of the {} near ones of the player's cell missing, {} after a stop", found.references.size(), missing, inCell, first.references.size()));
            for (const auto* reference : found.references) {
                if (const float away = (reference->data.location - here).Length(); away > RADIUS * 1.5F) {
                    return Step::fail(std::format("{} is {:.0f} units away", named(*reference), away));
                }
            }
            if (found.references.empty() || first.references.size() != 1 || missing > 0) {
                return Step::fail("the callback didn't get the references near the player");
            }
            return Step::pass(std::format("{} references", found.references.size()));
        }
    }

    REBENCH_PROBE("R32", "form-functions", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "every spell, chem, weapon, perk, NPC and ammunition by the functions R32 adds, against their members; a bounty of a faction put on and taken off",
        },
        forms);

    REBENCH_PROBE("R32", "place-functions", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "the player's cell, the loaded area, the water, the menus and the packages near by the functions R32 adds, against their members",
        },
        places);

    REBENCH_PROBE("R32", "enum-references", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "exterior" },
            .description = "TESWorldSpace::EnumReferencesCloseToPoint: the callback gets the references near the player and can stop it",
        },
        nearby);
}
