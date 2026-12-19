// Generated from ../../src/app.cpp (the Windows menu) lines 596-609 and 626-1229 by pengvin/gen_pages.py: the page code
// of the trainer's menu, unchanged but for three edits (first-person toggle out, pad snapshot, controls block).
// Included inside class Menu (menu.cpp).
    bool favorite(const std::string& id) const { return settings::is_favorite(id); }

    void handle_favorite(const List& list) {
        const auto& id = list.favorite_request();
        if (id.empty()) return;
        const bool was = settings::is_favorite(id);
        settings::toggle_favorite(id);
        toast(was ? Text::FavoriteRemoved : Text::FavoriteAdded);
    }

    void toast(Text message) {
        toast_ = message;
        toast_until_ = GetTickCount64() + 2500;
    }

    void toggle_row(List& list, const char* id, const char* name, extra_features::Toggle feature) {
        const bool on = extra_features::enabled(feature);
        if (list.toggle(id, name, on, extra_features::available(feature))) extra_features::set_enabled(feature, !on);
    }
    void toggle_row(List& list, const char* id, const char* name, trainer_features::Toggle feature) {
        const bool on = trainer_features::enabled(feature);
        if (list.toggle(id, name, on, trainer_features::available(feature))) trainer_features::set_enabled(feature, !on);
    }

    // Draws the row for a feature id; false for an unknown id.
    bool feature(List& list, std::string_view id) {
        using extra_features::Toggle;
        using TT = trainer_features::Toggle;
        const std::string key(id);
        const char* k = key.c_str();
        if (id == "player.invincible") toggle_row(list, k, label(Text::RowInvincible), Toggle::Invincible);
        else if (id == "player.autoheal") toggle_row(list, k, label(Text::RowAutoHeal), Toggle::AutoHeal);
        else if (id == "player.no_ragdoll") toggle_row(list, k, label(Text::NoRagdoll), TT::NoRagdoll);
        else if (id == "player.invisible") toggle_row(list, k, label(Text::Invisible), TT::Invisible);
        else if (id == "player.long_breath") toggle_row(list, k, label(Text::LongBreath), TT::LongBreath);
        else if (id == "player.heal") {
            if (list.action(k, label(Text::RestoreHealth), nullptr, game_features::health_available()))
                game_features::restore_health();
        } else if (id == "player.armour") {
            if (list.action(k, label(Text::RefillArmour), nullptr, trainer_features::armour_available()))
                trainer_features::refill_armour();
        } else if (id == "player.infinite_stamina") toggle_row(list, k, label(Text::RowInfiniteStamina), Toggle::InfiniteStamina);
        else if (id == "player.stamina") {
            if (list.action(k, label(Text::RestoreStamina), nullptr, game_features::stamina_available()))
                game_features::restore_stamina();
        } else if (id == "player.never_wanted") toggle_row(list, k, label(Text::RowNeverWanted), Toggle::NeverWanted);
        else if (id == "player.clear_wanted") {
            if (list.action(k, label(Text::ClearWantedLevel), nullptr, game_features::wanted_level_available()))
                game_features::clear_wanted_level();
        } else if (id == "player.noclip") toggle_row(list, k, label(Text::Noclip), TT::Noclip);
        else if (id == "vehicle.repair") {
            if (list.action(k, label(Text::RepairVehicle), nullptr, game_features::vehicle_repair_available()))
                game_features::repair_current_vehicle();
        } else if (id == "vehicle.god") toggle_row(list, k, label(Text::RowVehicleGod), Toggle::VehicleGodMode);
        else if (id == "vehicle.autorepair") toggle_row(list, k, label(Text::RowAutoRepair), Toggle::VehicleAutoRepair);
        else if (id == "vehicle.tyres") toggle_row(list, k, label(Text::BulletproofTyres), TT::BulletproofTyres);
        else if (id == "vehicle.nitro") toggle_row(list, k, label(Text::Nitro), TT::Nitro);
        else if (id == "vehicle.fuel") {
            if (list.action(k, label(Text::RefillFuel), nullptr, trainer_features::fuel_available()))
                trainer_features::refill_fuel();
        } else if (id == "vehicle.clean") {
            if (list.action(k, label(Text::CleanVehicle), nullptr, game_features::vehicle_controls_available()))
                game_features::clean_current_vehicle();
        } else if (id == "vehicle.upright") {
            if (list.action(k, label(Text::UprightVehicle), nullptr, game_features::vehicle_controls_available()))
                game_features::upright_current_vehicle();
        } else if (id == "vehicle.engine_on") {
            if (list.action(k, label(Text::EngineOn), nullptr, game_features::vehicle_controls_available()))
                game_features::set_vehicle_engine(true);
        } else if (id == "vehicle.engine_off") {
            if (list.action(k, label(Text::EngineOff), nullptr, game_features::vehicle_controls_available()))
                game_features::set_vehicle_engine(false);
        } else if (id == "vehicle.boost") {
            if (list.action(k, label(Text::RowBoost), fmt("+%.0f m/s", settings::get().boost_speed),
                    extra_features::vehicle_motion_available()))
                extra_features::boost_vehicle(settings::get().boost_speed);
        } else if (id == "vehicle.stop") {
            if (list.action(k, label(Text::RowStopVehicle), nullptr, extra_features::vehicle_motion_available()))
                extra_features::stop_vehicle();
        } else if (id == "vehicle.copy") {
            if (list.action(k, label(Text::SpawnCurrentModel), nullptr, vehicle_spawn::available() && !vehicle_spawn::busy()))
                vehicle_spawn::spawn(0, settings::get().spawn_distance);
        } else if (id == "weapon.refill") {
            if (list.action(k, label(Text::RefillCurrentWeapon), nullptr, game_features::ammo_refill_available()))
                game_features::refill_current_weapon();
        } else if (id == "weapon.infinite") {
            const bool on = game_features::infinite_ammo_enabled();
            if (list.toggle(k, label(Text::InfiniteAmmoClip), on, game_features::infinite_ammo_available()))
                game_features::set_infinite_ammo(!on);
        } else if (id == "map.waypoint") {
            if (list.action(k, label(Text::TeleportToWaypoint), nullptr, game_features::waypoint_teleport_available()))
                game_features::teleport_to_waypoint();
        } else if (id == "map.back") {
            if (list.action(k, label(Text::RowTeleportBack), nullptr, trainer_features::return_available()))
                trainer_features::teleport_back();
        } else if (id == "map.forward") {
            if (list.action(k, label(Text::RowTeleportForward), fmt("%.0f m", forward_distance_),
                    extra_features::teleport_forward_available()))
                extra_features::teleport_forward(forward_distance_);
        } else if (id == "player.police_ignore") toggle_row(list, k, label(Text::RowPoliceIgnore), Toggle::PoliceIgnore);
        else if (id == "player.everyone_ignore") toggle_row(list, k, label(Text::RowEveryoneIgnore), Toggle::EveryoneIgnore);
        else if (id == "player.fast_run") toggle_row(list, k, label(Text::RowFastRun), Toggle::FastRun);
        else if (id == "player.super_jump") toggle_row(list, k, label(Text::RowSuperJump), Toggle::SuperJump);
        else if (id == "player.launch") {
            if (list.action(k, label(Text::RowLaunchUp), nullptr, extra_features::world_extras_available()))
                extra_features::launch_up();
        } else if (id == "weapon.explosive") toggle_row(list, k, label(Text::RowExplosiveAmmo), Toggle::ExplosiveAmmo);
        else if (id == "weapon.oneshot") toggle_row(list, k, label(Text::RowOneShot), Toggle::OneShot);
        else if (id == "vehicle.seatbelt") toggle_row(list, k, label(Text::RowSeatbelt), Toggle::Seatbelt);
        else if (id == "vehicle.invisible") toggle_row(list, k, label(Text::RowVehicleInvisible), Toggle::VehicleInvisible);
        else if (id == "vehicle.fix_tyres") {
            if (list.action(k, label(Text::RowFixTyres))) extra_features::fix_tyres();
        } else if (id == "vehicle.jump") {
            if (list.action(k, label(Text::RowVehicleJump))) extra_features::vehicle_jump();
        } else if (id == "vehicle.doors_open") {
            if (list.action(k, label(Text::RowDoorsOpen))) extra_features::vehicle_doors(true);
        } else if (id == "vehicle.doors_close") {
            if (list.action(k, label(Text::RowDoorsClose))) extra_features::vehicle_doors(false);
        } else if (id == "vehicle.lock") {
            if (list.action(k, label(Text::RowLock))) extra_features::vehicle_lock(true);
        } else if (id == "vehicle.unlock") {
            if (list.action(k, label(Text::RowUnlock))) extra_features::vehicle_lock(false);
        } else if (id == "vehicle.lights_on") {
            if (list.action(k, label(Text::RowLightsOn))) extra_features::vehicle_lights(true);
        } else if (id == "vehicle.lights_normal") {
            if (list.action(k, label(Text::RowLightsNormal))) extra_features::vehicle_lights(false);
        } else if (id == "vehicle.explode") {
            if (list.action(k, label(Text::RowExplode))) extra_features::explode_vehicle();
        } else if (id == "map.nearest_vehicle") {
            if (list.action(k, label(Text::RowNearestVehicle))) extra_features::enter_nearest_vehicle();
        } else if (id == "map.go_other") {
            if (list.action(k, label(Text::RowGoOther))) extra_features::go_to_other_character();
        } else if (id == "map.bring_other") {
            if (list.action(k, label(Text::RowBringOther))) extra_features::bring_other_character();
        } else if (id == "map.up") {
            if (list.action(k, label(Text::RowStepUp), "+5 m")) extra_features::step(5.0f);
        } else if (id == "map.down") {
            if (list.action(k, label(Text::RowStepDown), "-5 m")) extra_features::step(-5.0f);
        } else if (id == "world.no_cops") toggle_row(list, k, label(Text::RowNoCops), Toggle::NoCops);
        else if (id == "world.no_trains") toggle_row(list, k, label(Text::RowNoTrains), Toggle::NoTrains);
        else if (id == "world.no_boats") toggle_row(list, k, label(Text::RowNoBoats), Toggle::NoBoats);
        else if (id == "world.peds_flee") toggle_row(list, k, label(Text::RowPedsFlee), Toggle::PedsFlee);
        else if (id == "world.clear_area") {
            if (list.action(k, label(Text::RowClearArea), "50 m")) extra_features::clear_area();
        } else if (id == "world.normal_weather") {
            if (list.action(k, label(Text::RowWeatherNormal))) extra_features::weather_back_to_normal();
        } else if (id == "world.clear_effects") {
            if (list.action(k, label(Text::RowClearEffects))) extra_features::clear_screen_effects();
        } else if (id == "world.stop_shake") {
            if (list.action(k, label(Text::RowStopShake))) extra_features::stop_camera_shake();
        } else if (id == "world.next_radio") {
            if (list.action(k, label(Text::RowNextRadio))) extra_features::next_radio_track();
        } else if (id == "world.freeze") toggle_row(list, k, label(Text::RowFreezeClock), Toggle::FreezeClock);
        else if (id == "world.dawn" || id == "world.noon" || id == "world.sunset" || id == "world.midnight") {
            const int hour = id == "world.dawn" ? 6 : id == "world.noon" ? 12 : id == "world.sunset" ? 19 : 0;
            const Text name = id == "world.dawn" ? Text::RowDawn : id == "world.noon" ? Text::RowNoon
                : id == "world.sunset" ? Text::RowSunset : Text::RowMidnight;
            if (list.action(k, label(name), fmt("%02d:00", hour), world_features::clock_available()))
                world_features::set_clock(hour, 0);
        } else if (id == "world.restore_weather") {
            if (list.action(k, label(Text::RestoreWeather), nullptr, world_features::weather_available()))
                world_features::restore_weather();
        } else if (id.starts_with("veh:")) {
            const auto found = vehicle_index_.find(key.substr(4));
            if (found == vehicle_index_.end()) return false;
            vehicle_row(list, found->second);
        } else if (id.starts_with("wpn:")) {
            const auto value = std::strtoul(key.c_str() + 4, nullptr, 16);
            for (const auto& weapon : weapon_presets)
                if (weapon.key == value) { weapon_row(list, weapon); return true; }
            return false;
        } else if (id.starts_with("loc:")) {
            const auto found = std::find_if(locations_.begin(), locations_.end(),
                [&](const auto& location) { return location.name == key.substr(4); });
            if (found == locations_.end()) return false;
            location_row(list, *found);
        } else {
            return false;
        }
        return true;
    }

    void vehicle_row(List& list, std::size_t index) {
        const std::string id = std::string("veh:") + vehicle_spawn::preset_internal_name(index);
        const char* category = label(vehicle_spawn::category_name(vehicle_spawn::preset_category(index)));
        if (list.action(id.c_str(), vehicle_spawn::preset_name(index, language_), category,
                vehicle_spawn::available() && !vehicle_spawn::busy())) {
            vehicle_spawn::spawn(index, settings::get().spawn_distance);
            settings::remember_vehicle(vehicle_spawn::preset_internal_name(index));
        }
    }

    const char* weapon_category_name(int category) const {
        const int column = language_ == i18n::Language::SimplifiedChinese ? 1 : language_ == i18n::Language::Spanish ? 2 : 0;
        return category >= 0 && category < static_cast<int>(std::size(weapon_categories))
            ? weapon_categories[category][column] : "";
    }

    void weapon_row(List& list, const WeaponPreset& weapon) {
        char id[16];
        std::snprintf(id, sizeof(id), "wpn:%08X", weapon.key);
        if (list.action(id, weapon.name, weapon_category_name(weapon.category),
                game_features::weapon_acquisition_available() && !game_features::weapon_acquisition_pending() &&
                weapon_queue_.empty()))
            game_features::acquire_weapon(weapon.key);
    }

    void location_row(List& list, const saved_locations::Location& location) {
        const std::string id = "loc:" + location.name;
        if (delete_mode_) {
            if (list.action(id.c_str(), location.name.c_str(), label(Text::RowDeleteThis)))
                game_features::remove_saved_location(location.name);
        } else if (list.action(id.c_str(), location.name.c_str(), fmt("%.0f, %.0f", location.x, location.y),
                       game_features::location_controls_available())) {
            game_features::teleport_to_location(location);
        }
    }

    // ---- Sections ----------------------------------------------------------------------------------------------

    void draw_favorites(List& list) {
        auto& favorites = settings::get().favorites;
        if (favorites.empty()) {
            list.spacer();
            list.note(text(Text::FavoritesEmpty));
            return;
        }
        for (const auto favorite : std::vector<std::string>(favorites)) {
            if (!feature(list, favorite)) {
                // A place that was deleted or a vehicle not in this catalog: show it so it can be unpinned.
                list.action(favorite.c_str(), favorite.c_str(), label(Text::FavoriteMissing), false);
            }
        }
    }

    void draw_player(List& list) {
        const auto& t = menu_ui::theme();
        if (const auto health = game_features::player_health()) {
            list.info(label(Text::InfoHealth), fmt("%d / %d", health->current, health->maximum),
                health->current >= health->maximum ? t.good : t.text);
            if (health->stamina && health->maximum_stamina)
                list.info(label(Text::InfoStamina), fmt("%.0f / %.0f", *health->stamina, *health->maximum_stamina));
        }
        if (const auto status = extra_features::status(); status && status->wanted_level) {
            list.info(label(Text::InfoWanted), *status->wanted_level ? fmt("%d", *status->wanted_level) : "0",
                *status->wanted_level ? t.warn : t.good);
        }
        list.header(label(Text::HdrProtection));
        for (const char* id : {"player.invincible", "player.autoheal", "player.heal", "player.armour",
                "player.no_ragdoll", "player.invisible", "player.long_breath"}) feature(list, id);

        list.header(label(Text::HdrPolice));
        feature(list, "player.never_wanted");
        feature(list, "player.clear_wanted");
        feature(list, "player.police_ignore");
        feature(list, "player.everyone_ignore");
        list.slider_int("player.raise_wanted_level", label(Text::WantedLevel), wanted_level_, 1, 6, 1, "%d");
        if (list.action("player.raise_wanted", label(Text::RowRaiseWanted), fmt("%d", wanted_level_),
                game_features::wanted_level_available()))
            game_features::set_wanted_level(wanted_level_);
        list.slider_int("player.max_wanted_level", label(Text::MaxWantedLevel), max_wanted_level_, 0, 6, 1, "%d");
        if (list.action("player.apply_max_wanted", label(Text::ApplyWantedLevel), nullptr,
                game_features::wanted_level_available()))
            game_features::set_max_wanted_level(max_wanted_level_);
        list.note(text(Text::WantedNote));

        list.header(label(Text::HdrStamina));
        feature(list, "player.infinite_stamina");
        feature(list, "player.stamina");
        list.slider_float("player.depletion", label(Text::StaminaDepletion), stamina_depletion_, 0.0f, 5.0f, 0.1f, "x%.1f");
        list.slider_float("player.recharge", label(Text::StaminaRecharge), stamina_recharge_, 0.0f, 5.0f, 0.1f, "x%.1f");
        const bool modifiers = game_features::stamina_modifiers_available();
        if (list.action("player.apply_stamina", label(Text::ApplyStaminaModifiers), nullptr, modifiers))
            game_features::set_stamina_modifiers(stamina_depletion_, stamina_recharge_);
        if (list.action("player.restore_stamina", label(Text::RestoreStaminaModifiers), nullptr, modifiers))
            game_features::reset_stamina_modifiers();

        list.header(label(Text::HdrMovement));
        feature(list, "player.fast_run");
        if (list.choice("player.run_rate", label(Text::RowRunRate), run_rate_index_, static_cast<int>(std::size(run_rates)),
                [this](int i) { return fmt("x%.2f", run_rates[i]); }))
            extra_features::set_run_rate(run_rates[run_rate_index_]);
        feature(list, "player.super_jump");
        feature(list, "player.launch");
        feature(list, "player.noclip");
        float speed = settings::get().noclip_speed;
        if (list.slider_float("player.noclip_speed", label(Text::NoclipSpeed), speed, 1.0f, 100.0f, 1.0f, "%.0f m/s")) {
            settings::get().noclip_speed = speed;
            trainer_features::set_noclip_speed(speed);
            dirty_ = true;
        }
        list.note(text(Text::NoclipHelpBoth));

        list.header(label(Text::HdrMoney));
        int cash_index = 0;
        for (int i = 0; i < static_cast<int>(std::size(cash_presets)); ++i) if (cash_presets[i] <= cash_amount_) cash_index = i;
        if (list.choice("player.cash_amount", label(Text::CashAmount), cash_index, static_cast<int>(std::size(cash_presets)),
                [this](int i) { return money(cash_presets[i]); }))
            cash_amount_ = cash_presets[cash_index];
        bool submitted{};
        if (list.text_input("player.cash_typed", label(Text::RowTypeAmount), cash_text_, sizeof(cash_text_), "999999", &submitted) ||
            submitted) {
            const auto value = std::strtoll(cash_text_, nullptr, 10);
            if (value >= 0 && value <= 999999999999LL) cash_amount_ = value;
        }
        if (list.action("player.set_cash", label(Text::SetCash), money(std::min<std::int64_t>(cash_amount_, player_progress::wallet_cap)), game_features::cash_available()))
            game_features::set_cash(cash_amount_);
        if (list.action("player.add_cash", label(Text::AddCash), money(std::min<std::int64_t>(cash_amount_, player_progress::wallet_cap)),
                player_progress::cash_transactions_available() && !player_progress::cash_busy() && cash_amount_ > 0))
            player_progress::add_cash(std::min<std::int64_t>(cash_amount_, player_progress::wallet_cap));
        if (list.action("player.add_buckme", label(Text::AddBuckMe), money(std::min<std::int64_t>(cash_amount_, 999999999)),
                player_progress::bank_available() && !player_progress::cash_busy() && cash_amount_ > 0))
            player_progress::add_bank(std::min<std::int64_t>(cash_amount_, 999999999));
    }

    const char* money(std::int64_t value) {
        char digits[32];
        std::snprintf(digits, sizeof(digits), "%lld", static_cast<long long>(value));
        std::string grouped;
        const int length = static_cast<int>(std::strlen(digits));
        for (int i = 0; i < length; ++i) {
            if (i && (length - i) % 3 == 0) grouped += language_ == i18n::Language::English ? ',' : '.';
            grouped += digits[i];
        }
        return fmt("$%s", grouped.c_str());
    }

    void draw_vehicle(List& list) {
        list.header(label(Text::HdrSpawn));
        if (list.submenu("vehicle.catalog", label(Text::RowCatalog),
                fmt("%u", static_cast<unsigned>(vehicle_spawn::preset_count() - 1))))
            push(Page::VehicleCatalog);
        for (const auto& name : settings::get().recent_vehicles) {
            if (&name - settings::get().recent_vehicles.data() >= 3) break;
            if (const auto found = vehicle_index_.find(name); found != vehicle_index_.end()) vehicle_row(list, found->second);
        }
        feature(list, "vehicle.copy");
        float distance = settings::get().spawn_distance;
        if (list.slider_float("vehicle.distance", label(Text::SpawnDistance), distance, 5.0f, 30.0f, 1.0f, "%.0f m")) {
            settings::get().spawn_distance = distance;
            dirty_ = true;
        }
        bool seat = settings::get().seat_in_spawned;
        if (list.toggle("vehicle.seat", label(Text::RowSeatInSpawned), seat)) {
            settings::get().seat_in_spawned = !seat;
            extra_features::set_seat_in_spawned(!seat);
            dirty_ = true;
        }
        if (vehicle_spawn::busy() && list.action("vehicle.stop_spawn", label(Text::StopVehicleSpawn)))
            vehicle_spawn::cancel();

        list.header(label(Text::HdrCurrentVehicle));
        for (const char* id : {"vehicle.repair", "vehicle.god", "vehicle.autorepair", "vehicle.tyres", "vehicle.fix_tyres",
                "vehicle.fuel", "vehicle.clean", "vehicle.upright", "vehicle.seatbelt", "vehicle.invisible",
                "vehicle.engine_on", "vehicle.engine_off", "vehicle.doors_open", "vehicle.doors_close", "vehicle.lock",
                "vehicle.unlock", "vehicle.lights_on", "vehicle.lights_normal", "vehicle.explode"}) feature(list, id);
        feature(list, "vehicle.nitro");
        list.note(text(Text::NitroHelp));

        list.header(label(Text::HdrVehicleMotion));
        if (list.choice("vehicle.power", label(Text::RowEnginePower), power_index_, static_cast<int>(std::size(engine_powers)),
                [this](int i) { return fmt("x%g", engine_powers[i]); }))
            extra_features::set_engine_power(engine_powers[power_index_]);
        feature(list, "vehicle.jump");
        feature(list, "vehicle.boost");
        float boost = settings::get().boost_speed;
        if (list.slider_float("vehicle.boost_speed", label(Text::RowBoostSpeed), boost, 5.0f, 80.0f, 5.0f, "%.0f m/s")) {
            settings::get().boost_speed = boost;
            dirty_ = true;
        }
        feature(list, "vehicle.stop");
        list.note(text(Text::SpawnSpecialHelp));
    }

    bool vehicle_matches(std::size_t index) const {
        return (spawn_category_ < 0 || vehicle_spawn::preset_category(index) == static_cast<std::size_t>(spawn_category_)) &&
            vehicle_spawn::preset_matches(index, spawn_search_);
    }

    void draw_vehicle_catalog(List& list) {
        list.text_input("catalog.search", label(Text::RowSearch), spawn_search_, sizeof(spawn_search_), text(Text::SearchHint));
        int category = spawn_category_ + 1;
        if (list.choice("catalog.category", label(Text::SpawnCategory), category,
                static_cast<int>(vehicle_spawn::category_count()) + 1, [this](int i) {
                    return i == 0 ? label(Text::SpawnAllCategories) : label(vehicle_spawn::category_name(i - 1));
                }))
            spawn_category_ = category - 1;
        unsigned matching{};
        for (std::size_t i = 1; i < vehicle_spawn::preset_count(); ++i) if (vehicle_matches(i)) ++matching;
        list.header(fmt(text(Text::CatalogCount), matching));
        if (!matching) list.note(text(Text::SpawnNoMatches));
        for (std::size_t i = 1; i < vehicle_spawn::preset_count(); ++i) if (vehicle_matches(i)) vehicle_row(list, i);
    }

    void draw_weapons(List& list) {
        if (list.submenu("weapon.catalog", label(Text::RowWeaponCatalog), fmt("%u", static_cast<unsigned>(std::size(weapon_presets)))))
            push(Page::WeaponCatalog);
        list.header(label(Text::HdrWeaponSets));
        list.choice("weapon.set", label(Text::RowWeaponSet), weapon_set_, 4, [this](int i) {
            const Text names[]{Text::WeaponSetBasic, Text::WeaponSetGunslinger, Text::WeaponSetHeavy, Text::WeaponSetStealth};
            return label(names[i]);
        });
        if (list.action("weapon.give_set", label(Text::RowGiveWeaponSet), nullptr, extra_features::world_extras_available()))
            extra_features::give_weapon_set(weapon_set_);
        list.header(label(Text::HdrAmmo));
        feature(list, "weapon.refill");
        feature(list, "weapon.infinite");
        feature(list, "weapon.explosive");
        feature(list, "weapon.oneshot");
        if (!weapon_queue_.empty()) list.info(label(Text::RowGetAll), fmt("%d / %d", weapon_done_, weapon_total_));
    }

    bool weapon_matches(const WeaponPreset& weapon) const {
        if (weapon_category_ >= 0 && weapon.category != weapon_category_) return false;
        if (!weapon_search_[0]) return true;
        std::string name(weapon.name), search(weapon_search_);
        for (auto* s : {&name, &search}) for (auto& c : *s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return name.find(search) != std::string::npos;
    }

    void draw_weapon_catalog(List& list) {
        list.text_input("weapons.search", label(Text::RowSearch), weapon_search_, sizeof(weapon_search_), text(Text::SearchHint));
        int category = weapon_category_ + 1;
        if (list.choice("weapons.category", label(Text::WeaponCategory), category,
                static_cast<int>(std::size(weapon_categories)) + 1,
                [this](int i) { return i == 0 ? label(Text::SpawnAllCategories) : weapon_category_name(i - 1); }))
            weapon_category_ = category - 1;
        int matching{};
        for (const auto& weapon : weapon_presets) matching += weapon_matches(weapon);
        const bool can_get = game_features::weapon_acquisition_available() && weapon_queue_.empty() && matching > 0;
        if (list.action("weapons.get_all", fmt(text(Text::RowGetAllCount), matching),
                weapon_queue_.empty() ? nullptr : fmt("%d / %d", weapon_done_, weapon_total_), can_get)) {
            for (const auto& weapon : weapon_presets) if (weapon_matches(weapon)) weapon_queue_.push_back(weapon.key);
            weapon_total_ = static_cast<int>(weapon_queue_.size());
            weapon_done_ = 0;
        }
        if (!weapon_queue_.empty() && list.action("weapons.stop_all", label(Text::RowStopGetAll))) weapon_queue_.clear();
        list.header(fmt(text(Text::WeaponCount), matching));
        if (!matching) list.note(text(Text::WeaponNoMatches));
        for (const auto& weapon : weapon_presets) if (weapon_matches(weapon)) weapon_row(list, weapon);
    }

    // Gets the queued weapons one after another: each waits for the game to confirm the last.
    void pump_weapon_queue() {
        if (weapon_queue_.empty() || game_features::weapon_acquisition_pending()) return;
        const auto now = GetTickCount64();
        if (now < next_weapon_) return;
        next_weapon_ = now + 150;
        if (game_features::acquire_weapon(weapon_queue_.front()) || ++weapon_retries_ > 20) {
            weapon_queue_.pop_front();
            ++weapon_done_;
            weapon_retries_ = 0;
        }
    }

    void draw_map(List& list) {
        feature(list, "map.waypoint");
        feature(list, "map.back");
        feature(list, "map.forward");
        feature(list, "map.up");
        feature(list, "map.down");
        feature(list, "map.nearest_vehicle");
        feature(list, "map.go_other");
        feature(list, "map.bring_other");
        list.slider_float("map.forward_distance", label(Text::RowForwardDistance), forward_distance_, 2.0f, 50.0f, 1.0f, "%.0f m");
        if (trainer_features::teleport_busy() && list.action("map.cancel", label(Text::CancelTeleport)))
            trainer_features::cancel_teleport();

        list.header(label(Text::SavedLocations));
        bool submitted{};
        list.text_input("map.name", label(Text::LocationName), location_name_, sizeof(location_name_),
            text(Text::LocationNameHint), &submitted);
        if (list.action("map.save", label(Text::SaveCurrentLocation), nullptr, game_features::location_controls_available()) ||
            submitted) {
            std::string name = location_name_;
            if (name.find_first_not_of(' ') == std::string::npos) {
                // With a pad there is no keyboard: number the place.
                int number = static_cast<int>(locations_.size()) + 1;
                const auto taken = [&](const std::string& value) {
                    return std::any_of(locations_.begin(), locations_.end(), [&](auto& l) { return l.name == value; });
                };
                do name = fmt(text(Text::AutoLocationName), number++); while (taken(name));
            }
            game_features::save_current_location(name);
            location_name_[0] = 0;
            next_location_load_ = 0;
        }
        if (location_file_error_) list.note(text(Text::LocationFileFailed));
        if (list.toggle("map.delete_mode", label(Text::RowDeleteMode), delete_mode_)) delete_mode_ = !delete_mode_;
        if (locations_.empty()) list.note(text(Text::NoLocations));
        for (const auto& location : locations_) location_row(list, location);
    }

    void draw_world(List& list) {
        const auto& t = menu_ui::theme();
        const auto state = world_features::state();
        if (state && state->hour >= 0 && state->hour < 24 && state->minute >= 0 && state->minute < 60)
            list.info(label(Text::InfoClock), fmt("%02d:%02d", state->hour, state->minute), t.text);
        list.header(label(Text::HdrTime));
        for (const char* id : {"world.dawn", "world.noon", "world.sunset", "world.midnight"}) feature(list, id);
        list.slider_int("world.hour", label(Text::ClockHour), clock_hour_, 0, 23, 1, "%02d");
        list.slider_int("world.minute", label(Text::ClockMinute), clock_minute_, 0, 59, 5, "%02d");
        if (list.action("world.apply_clock", label(Text::ApplyClock), fmt("%02d:%02d", clock_hour_, clock_minute_),
                world_features::clock_available()))
            world_features::set_clock(clock_hour_, clock_minute_);
        feature(list, "world.freeze");
        list.choice("world.clock_speed", label(Text::RowClockSpeed), clock_speed_index_,
            static_cast<int>(std::size(clock_speeds)), [this](int i) { return fmt("x%g", clock_speeds[i]); },
            extra_features::clock_speed_available());
        if (list.action("world.apply_clock_speed", label(Text::ApplyClockSpeed), nullptr, extra_features::clock_speed_available()))
            extra_features::set_clock_speed(clock_speeds[clock_speed_index_]);
        if (list.action("world.restore_clock_speed", label(Text::RestoreClockSpeed),
                fmt("x%g", extra_features::clock_speed()), extra_features::clock_speed_available()))
            extra_features::restore_clock_speed();

        list.header(label(Text::HdrCity));
        if (list.choice("world.traffic", label(Text::RowTraffic), traffic_index_, static_cast<int>(std::size(densities)),
                [this](int i) { return fmt("x%.2f", densities[i]); }))
            extra_features::set_traffic_density(densities[traffic_index_]);
        if (list.choice("world.peds", label(Text::RowPedestrians), peds_index_, static_cast<int>(std::size(densities)),
                [this](int i) { return fmt("x%.2f", densities[i]); }))
            extra_features::set_ped_density(densities[peds_index_]);
        for (const char* id : {"world.no_cops", "world.no_trains", "world.no_boats", "world.peds_flee"}) feature(list, id);
        if (list.choice("world.gravity", label(Text::RowGravity), gravity_index_, 4, [this](int i) {
                const Text names[]{Text::GravityNormal, Text::GravityLow, Text::GravityVeryLow, Text::GravityNone};
                return label(names[i]);
            }))
            extra_features::set_gravity(gravity_index_);
        feature(list, "world.clear_area");

        list.header(label(Text::HdrSlowMotion));
        list.slider_float("world.time_scale", label(Text::TimeScale), time_scale_, 0.1f, 1.0f, 0.05f, "x%.2f");
        if (list.action("world.apply_time_scale", label(Text::ApplyTimeScale), nullptr, world_features::time_scale_available()))
            world_features::set_time_scale(time_scale_);
        if (list.action("world.restore_time_scale", label(Text::RestoreTimeScale), nullptr, world_features::time_scale_available()))
            world_features::restore_time_scale();

        list.header(label(Text::HdrWeather));
        if (state && !state->weather_types.empty()) {
            const auto& types = state->weather_types;
            weather_index_ = std::clamp(weather_index_, 0, static_cast<int>(types.size()) - 1);
            list.choice("world.weather", label(Text::WeatherType), weather_index_, static_cast<int>(types.size()),
                [&](int i) { return label(world_features::weather_name(types[i])); });
            if (list.action("world.apply_weather", label(Text::ApplyWeather), nullptr, world_features::weather_available()))
                world_features::set_weather(types[weather_index_]);
        } else {
            list.note(text(Text::WeatherUnavailable));
        }
        feature(list, "world.restore_weather");
        feature(list, "world.normal_weather");
        if (list.choice("world.rain", label(Text::RowRain), rain_index_, static_cast<int>(std::size(rain_levels)),
                [this](int i) { return fmt("%.0f %%", rain_levels[i] * 100); }))
            extra_features::set_rain(rain_levels[rain_index_]);
        if (list.choice("world.wind", label(Text::RowWind), wind_index_, static_cast<int>(std::size(wind_speeds)),
                [this](int i) { return fmt("%.0f m/s", wind_speeds[i]); }))
            extra_features::set_wind(wind_speeds[wind_index_]);

        list.header(label(Text::HdrOther));
        for (const char* id : {"world.clear_effects", "world.stop_shake", "world.next_radio"}) feature(list, id);
    }

    void draw_progress(List& list) {
        list.note(text(Text::ProgressHelp));
        list.choice("progress.character", label(Text::RowCharacter), progress_character_, 2,
            [this](int i) { return label(i ? Text::CharacterJason : Text::CharacterLucia); });
        const Text names[]{Text::AttributeHealth, Text::AttributeStamina, Text::AttributeMelee, Text::AttributeFocus};
        list.header(label(Text::HdrAttributes));
        for (int i = 0; i < 4; ++i)
            list.slider_int(fmt("progress.attribute%d", i), label(names[i]), attribute_ranks_[progress_character_][i], 0, 100, 5);
        if (list.action("progress.apply_attributes", label(Text::ApplyAttributes), nullptr, player_progress::attributes_available()))
            player_progress::set_attributes(progress_character_, attribute_ranks_[progress_character_]);
        list.header(label(Text::HdrRecord));
        list.slider_int("progress.record", label(Text::CriminalRecord), criminal_record_[progress_character_], 0, 3, 1);
        if (list.action("progress.apply_record", label(Text::ApplyCriminalRecord), nullptr, player_progress::criminal_record_available()))
            player_progress::set_criminal_record(progress_character_, criminal_record_[progress_character_]);
        list.slider_int("progress.relationship", label(Text::RelationshipPoints), relationship_points_, 0, 100, 5);
        if (list.action("progress.apply_relationship", label(Text::ApplyRelationship), nullptr, player_progress::relationship_available()))
            player_progress::set_relationship(relationship_points_);
    }

    void draw_settings(List& list) {
        auto& s = settings::get();
        const auto& t = menu_ui::theme();
        list.header(label(Text::HdrInterface));
        int language = language_index();
        if (list.choice("settings.language", label(Text::RowLanguage), language, static_cast<int>(std::size(languages)),
                [](int i) { return i == 0 ? "English" : i == 1 ? "Español" : "简体中文"; })) {
            s.language = language_tags[language];
            dirty_ = true;
            apply_language();
            if (languages[language] == i18n::Language::SimplifiedChinese && !cjk_font_) toast(Text::RestartForChinese);
        }
        int size = static_cast<int>(std::lround(s.ui_scale * 100));
        if (list.slider_int("settings.scale", label(Text::RowScale), size, 60, 200, 5, "%d %%")) {
            s.ui_scale = size / 100.0f;
            dirty_ = true;
            rescale_ = true;
        }
        if (list.toggle("settings.left", label(Text::RowAtLeft), s.open_at_left)) {
            s.open_at_left = !s.open_at_left;
            dirty_ = true;
            rescale_ = true;
        }
        list.header(label(Text::HdrControls));
        draw_open_controls(list);
        if (list.toggle("settings.hold", label(Text::RowHoldInput), s.hold_game_input)) {
            s.hold_game_input = !s.hold_game_input;
            dirty_ = true;
            hold_input(true);
        }
        const auto pad = current_pad();
        list.info(label(Text::InfoPad), label(pad.connected ? Text::PadConnected : Text::PadNone), pad.connected ? t.good : t.warn);
        list.info(label(Text::InfoHold), label(hold_supported_ ? (holding_ ? Text::HoldActive : Text::HoldReady) : Text::HoldMissing),
            hold_supported_ ? t.good : t.warn);
        list.note(text(Text::ControlsNote));
    }
