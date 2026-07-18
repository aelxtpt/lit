// Included by GuiApp.cpp; keep GuiState section methods grouped by UI area.
void GuiState::draw_service_list(std::vector<ServiceUnit const*>& visible_units, ImVec2 size)
{
    constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_BordersV |
                                      ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Reorderable;
    if (ImGui::BeginTable("services-table", 6, flags, size))
    {
        ImGui::TableSetupColumn("Unit", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Scope", ImGuiTableColumnFlags_WidthFixed, 80.0F);
        ImGui::TableSetupColumn("Kind", ImGuiTableColumnFlags_WidthFixed, 90.0F);
        ImGui::TableSetupColumn("Load", ImGuiTableColumnFlags_WidthFixed, 90.0F);
        ImGui::TableSetupColumn("State", ImGuiTableColumnFlags_WidthFixed, 150.0F);
        ImGui::TableSetupColumn("Description", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableHeadersRow();

        if (ImGuiTableSortSpecs* sort_specs = ImGui::TableGetSortSpecs())
        {
            if (sort_specs->SpecsCount > 0)
            {
                std::stable_sort(visible_units.begin(),
                                 visible_units.end(),
                                 [sort_specs](ServiceUnit const* lhs, ServiceUnit const* rhs) {
                                     return compare_service_rows(lhs, rhs, sort_specs) < 0;
                                 });
            }
        }

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(visible_units.size()));
        while (clipper.Step())
        {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
            {
                auto const& unit = *visible_units[static_cast<std::size_t>(i)];
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                bool const selected =
                        selected_service_ && *selected_service_ == unit.name && selected_service_scope_ == unit.scope;
                ImGui::PushID((unit.scope + "\n" + unit.name).c_str());
                if (ImGui::Selectable(unit.name.c_str(), selected, ImGuiSelectableFlags_SpanAllColumns))
                {
                    selected_service_ = unit.name;
                    selected_service_scope_ = unit.scope;
                    service_details_worker_.request(unit.name, unit.scope);
                }
                ImGui::PopID();
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(unit.scope.c_str());
                ImGui::TableSetColumnIndex(2);
                ImGui::TextUnformatted(unit.kind.c_str());
                ImGui::TableSetColumnIndex(3);
                ImGui::TextUnformatted(unit.load_state.c_str());
                ImGui::TableSetColumnIndex(4);
                ImGui::Text("%s/%s", unit.active_state.c_str(), unit.sub_state.c_str());
                ImGui::TableSetColumnIndex(5);
                ImGui::TextUnformatted(unit.description.c_str());
            }
        }
        ImGui::EndTable();
    }
}

void GuiState::draw_selected_service_panel(ImVec2 size)
{
    if (!ui::begin_panel("selected-service-panel", size))
    {
        ui::end_panel();
        return;
    }

    ImGui::SeparatorText("Selected unit");
    if (!selected_service_)
    {
        ImGui::TextDisabled("Select a unit to inspect status, dependencies and logs.");
        ui::end_panel();
        return;
    }

    auto const status = service_details_worker_.status();
    bool const details_match =
            service_details_.name == *selected_service_ && service_details_.scope == selected_service_scope_;
    ImGui::Text("%s", selected_service_->c_str());
    ImGui::SameLine();
    ImGui::TextDisabled("[%s]", selected_service_scope_.c_str());
    if (status.loading)
    {
        ImGui::SameLine();
        ImGui::TextDisabled("loading...");
    }
    if (ImGui::Button("Refresh Details"))
    {
        service_details_worker_.request(*selected_service_, selected_service_scope_);
    }
    ImGui::SameLine();
    auto const selected_unit = std::find_if(snapshot_.services.begin(), snapshot_.services.end(), [this](auto const& unit) {
        return unit.name == *selected_service_ && unit.scope == selected_service_scope_;
    });
    bool const supports_override = selected_unit != snapshot_.services.end() && selected_unit->kind != "launchd";
    ImGui::BeginDisabled(service_override_worker_.status().running || !supports_override);
    if (ImGui::Button("Create Override"))
    {
        open_service_override_modal();
    }
    ImGui::EndDisabled();
    if (!status.last_error.empty())
    {
        ImGui::TextColored(ui::status_color(false), "%s", status.last_error.c_str());
    }

    if (!details_match)
    {
        ImGui::TextDisabled("Waiting for unit details.");
        ui::end_panel();
        return;
    }

    auto const& details = service_details_;
    if (ImGui::BeginTabBar("service-details-tabs", ImGuiTabBarFlags_FittingPolicyScroll))
    {
        if (ImGui::BeginTabItem("Summary"))
        {
            if (ImGui::BeginTable("service-summary", 2, ImGuiTableFlags_SizingStretchProp))
            {
                ImGui::TableNextColumn();
                text_metric("Scope", details.scope);
                ImGui::TableNextColumn();
                text_metric("Description", details.description);
                ImGui::TableNextColumn();
                text_metric("State", details.active_state + "/" + details.sub_state);
                ImGui::TableNextColumn();
                text_metric("Load", details.load_state);
                ImGui::TableNextColumn();
                text_metric("Unit file", details.unit_file_state);
                ImGui::TableNextColumn();
                text_metric("Main PID", details.main_pid);
                ImGui::TableNextColumn();
                text_metric("Exit status", details.exec_main_status);
                ImGui::TableNextColumn();
                text_metric("Memory", details.memory_current);
                ImGui::TableNextColumn();
                text_metric("CPU ns", details.cpu_usage_nsec);
                ImGui::EndTable();
            }
            ImGui::TextWrapped("Fragment: %s", details.fragment_path.c_str());
            ImGui::TextWrapped("Invocation: %s", details.invocation_id.c_str());
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Files"))
        {
            ImGui::SeparatorText("Unit files");
            ImGui::TextWrapped("Fragment: %s", details.fragment_path.empty() ? "-" : details.fragment_path.c_str());
            if (!details.fragment_path.empty())
            {
                ImGui::SameLine();
                if (ImGui::Button("Copy Fragment Path"))
                {
                    ImGui::SetClipboardText(details.fragment_path.c_str());
                }
            }
            ImGui::TextWrapped("Source: %s", details.source_path.empty() ? "-" : details.source_path.c_str());
            if (!details.source_path.empty())
            {
                ImGui::SameLine();
                if (ImGui::Button("Copy Source Path"))
                {
                    ImGui::SetClipboardText(details.source_path.c_str());
                }
            }
            ImGui::SeparatorText("Drop-ins");
            if (details.drop_in_paths.empty())
            {
                ImGui::TextDisabled("-");
            }
            else
            {
                for (auto const& path : text::split_ws(details.drop_in_paths))
                {
                    ImGui::BulletText("%s", path.c_str());
                    if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
                    {
                        ImGui::SetClipboardText(path.c_str());
                    }
                }
                if (ImGui::Button("Copy Drop-ins"))
                {
                    ImGui::SetClipboardText(details.drop_in_paths.c_str());
                }
            }
            ImGui::EndTabItem();
        }

        auto draw_words = [](char const* label, std::vector<std::string> const& items) {
            ImGui::SeparatorText(label);
            if (items.empty())
            {
                ImGui::TextDisabled("-");
                return;
            }
            for (auto const& item : items)
            {
                ImGui::TextWrapped("%s", item.c_str());
            }
        };

        if (ImGui::BeginTabItem("Dependencies"))
        {
            draw_words("Wants", details.wants);
            draw_words("Requires", details.requires_units);
            draw_words("After", details.after);
            draw_words("Before", details.before);
            ImGui::EndTabItem();
        }

        auto draw_lines = [](char const* table_id, std::vector<std::string> const& lines) {
            if (ImGui::BeginTable(table_id,
                                  1,
                                  ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_ScrollY,
                                  ImVec2(0.0F, 0.0F)))
            {
                ImGui::TableSetupColumn("Line");
                ImGui::TableHeadersRow();
                ImGuiListClipper clipper;
                clipper.Begin(static_cast<int>(lines.size()));
                while (clipper.Step())
                {
                    for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
                    {
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::TextWrapped("%s", lines[static_cast<std::size_t>(i)].c_str());
                    }
                }
                ImGui::EndTable();
            }
        };

        if (ImGui::BeginTabItem("Status"))
        {
            draw_lines("service-status-lines", details.status_lines);
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Unit File"))
        {
            if (ImGui::Button("Copy Unit File"))
            {
                std::ostringstream out;
                for (auto const& line : details.unit_file_lines)
                {
                    out << line << "\n";
                }
                auto const text = out.str();
                ImGui::SetClipboardText(text.c_str());
            }
            ImGui::SameLine();
            ImGui::TextDisabled("%zu lines", details.unit_file_lines.size());
            if (ImGui::BeginChild("service-unit-file-scroll",
                                  ImVec2(0.0F, 0.0F),
                                  ImGuiChildFlags_Borders,
                                  ImGuiWindowFlags_HorizontalScrollbar))
            {
                ImGuiListClipper clipper;
                clipper.Begin(static_cast<int>(details.unit_file_lines.size()));
                while (clipper.Step())
                {
                    for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
                    {
                        ImGui::TextUnformatted(details.unit_file_lines[static_cast<std::size_t>(i)].c_str());
                    }
                }
            }
            ImGui::EndChild();
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Logs"))
        {
            draw_lines("service-journal-lines", details.journal_lines);
            ImGui::EndTabItem();
        }

        ImGui::EndTabBar();
    }
    ui::end_panel();
}

void GuiState::draw_services()
{
    if (selected_service_ &&
        std::none_of(snapshot_.services.begin(), snapshot_.services.end(), [this](ServiceUnit const& unit) {
            return unit.name == *selected_service_ && unit.scope == selected_service_scope_;
        }))
    {
        selected_service_.reset();
        selected_service_scope_ = "system";
    }

    ImGui::SetNextItemWidth(320.0F);
    ImGui::InputTextWithHint("##service-filter", "Filter systemd units", &service_filter_);
    ImGui::SameLine();
    if (ImGui::Button("Clear"))
    {
        service_filter_.clear();
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("All", service_scope_filter_ == ServiceScopeFilter::all))
    {
        service_scope_filter_ = ServiceScopeFilter::all;
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("System", service_scope_filter_ == ServiceScopeFilter::system))
    {
        service_scope_filter_ = ServiceScopeFilter::system;
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("User", service_scope_filter_ == ServiceScopeFilter::user))
    {
        service_scope_filter_ = ServiceScopeFilter::user;
    }

    std::vector<ServiceUnit const*> visible_units;
    visible_units.reserve(snapshot_.services.size());
    for (auto const& unit : snapshot_.services)
    {
        if ((service_scope_filter_ == ServiceScopeFilter::system && unit.scope != "system") ||
            (service_scope_filter_ == ServiceScopeFilter::user && unit.scope != "user"))
        {
            continue;
        }
        if (!service_filter_.empty() && !contains_case_insensitive(unit.name, service_filter_) &&
            !contains_case_insensitive(unit.scope, service_filter_) &&
            !contains_case_insensitive(unit.description, service_filter_) &&
            !contains_case_insensitive(unit.kind, service_filter_) &&
            !contains_case_insensitive(unit.active_state, service_filter_) &&
            !contains_case_insensitive(unit.sub_state, service_filter_))
        {
            continue;
        }
        visible_units.push_back(&unit);
    }

    auto const service_status = service_action_worker_.status();
    bool const can_act = selected_service_.has_value() && !service_status.running;
    ImGui::BeginDisabled(!can_act);
    if (ImGui::Button("Start"))
    {
        request_service_action(ServiceAction::start);
    }
    ImGui::SameLine();
    if (ImGui::Button("Stop"))
    {
        request_service_action(ServiceAction::stop);
    }
    ImGui::SameLine();
    if (ImGui::Button("Restart"))
    {
        request_service_action(ServiceAction::restart);
    }
    ImGui::SameLine();
    if (ImGui::Button("Reload"))
    {
        request_service_action(ServiceAction::reload);
    }
    ImGui::SameLine();
    if (ImGui::Button("Enable"))
    {
        request_service_action(ServiceAction::enable);
    }
    ImGui::SameLine();
    if (ImGui::Button("Disable"))
    {
        request_service_action(ServiceAction::disable);
    }
    ImGui::SameLine();
    if (ImGui::Button("Mask"))
    {
        request_service_action(ServiceAction::mask);
    }
    ImGui::SameLine();
    if (ImGui::Button("Unmask"))
    {
        request_service_action(ServiceAction::unmask);
    }
    ImGui::SameLine();
    if (ImGui::Button("Preset"))
    {
        request_service_action(ServiceAction::preset);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (selected_service_)
    {
        ImGui::TextDisabled("Selected: %s", service_unit_label(selected_service_scope_, *selected_service_).c_str());
    }
    else
    {
        ImGui::TextDisabled("Select a unit to control it");
    }
    ImGui::TextDisabled("Showing %zu of %zu units", visible_units.size(), snapshot_.services.size());

    float const width = ImGui::GetContentRegionAvail().x;
    float const height = ImGui::GetContentRegionAvail().y;
    bool const side_by_side = width >= 1180.0F && height >= 420.0F;
    if (side_by_side)
    {
        if (ImGui::BeginTable("services-workspace", 2, ImGuiTableFlags_SizingStretchProp, ImVec2(0.0F, 0.0F)))
        {
            ImGui::TableSetupColumn("Units", ImGuiTableColumnFlags_WidthStretch, 0.62F);
            ImGui::TableSetupColumn("Details", ImGuiTableColumnFlags_WidthStretch, 0.38F);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            draw_service_list(visible_units, ImVec2(0.0F, 0.0F));
            ImGui::TableSetColumnIndex(1);
            draw_selected_service_panel(ImVec2(0.0F, 0.0F));
            ImGui::EndTable();
        }
    }
    else
    {
        float const panel_height = std::clamp(height * 0.42F, 220.0F, 380.0F);
        float const list_height = std::max(220.0F, height - panel_height - ImGui::GetStyle().ItemSpacing.y);
        draw_service_list(visible_units, ImVec2(0.0F, list_height));
        draw_selected_service_panel(ImVec2(0.0F, panel_height));
    }
}

void GuiState::draw_startup_list(std::vector<StartupEntry const*>& visible_entries, ImVec2 size)
{
    constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_BordersV |
                                      ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Reorderable;
    if (ImGui::BeginTable("startup-table", 6, flags, size))
    {
        ImGui::TableSetupColumn("Enabled", ImGuiTableColumnFlags_WidthFixed, 90.0F);
        ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Kind", ImGuiTableColumnFlags_WidthFixed, 110.0F);
        ImGui::TableSetupColumn("Source", ImGuiTableColumnFlags_WidthFixed, 150.0F);
        ImGui::TableSetupColumn("Flags", ImGuiTableColumnFlags_WidthFixed, 140.0F);
        ImGui::TableSetupColumn("Command", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableHeadersRow();

        if (ImGuiTableSortSpecs* sort_specs = ImGui::TableGetSortSpecs())
        {
            if (sort_specs->SpecsCount > 0)
            {
                std::stable_sort(visible_entries.begin(),
                                 visible_entries.end(),
                                 [sort_specs](StartupEntry const* lhs, StartupEntry const* rhs) {
                                     return compare_startup_rows(lhs, rhs, sort_specs) < 0;
                                 });
            }
        }

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(visible_entries.size()));
        while (clipper.Step())
        {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
            {
                auto const& entry = *visible_entries[static_cast<std::size_t>(i)];
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                bool const selected = selected_startup_key_ == startup_entry_key(entry);
                ImGui::PushID(startup_entry_key(entry).c_str());
                if (ImGui::Selectable(entry.enabled ? "yes" : "no", selected, ImGuiSelectableFlags_SpanAllColumns))
                {
                    selected_startup_key_ = startup_entry_key(entry);
                }
                ImGui::PopID();
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(entry.name.c_str());
                ImGui::TableSetColumnIndex(2);
                ImGui::TextUnformatted(entry.kind.c_str());
                ImGui::TableSetColumnIndex(3);
                ImGui::TextUnformatted(entry.source.c_str());
                ImGui::TableSetColumnIndex(4);
                auto const flags_text = startup_flags_text(entry);
                ImGui::TextUnformatted(flags_text.c_str());
                ImGui::TableSetColumnIndex(5);
                ImGui::TextUnformatted(entry.command.c_str());
                if (ImGui::IsItemHovered() && !entry.command.empty())
                {
                    ImGui::SetTooltip("%s", entry.command.c_str());
                }
            }
        }
        ImGui::EndTable();
    }
}

void GuiState::draw_startup_groups(std::vector<StartupEntry const*> const& visible_entries, ImVec2 size)
{
    struct Group
    {
        std::string source;
        std::string kind;
        std::vector<StartupEntry const*> entries;
    };

    std::vector<Group> groups;
    for (auto const* entry : visible_entries)
    {
        auto it = std::find_if(groups.begin(), groups.end(), [&](Group const& group) {
            return group.source == entry->source && group.kind == entry->kind;
        });
        if (it == groups.end())
        {
            groups.push_back(Group{entry->source, entry->kind, {}});
            it = std::prev(groups.end());
        }
        it->entries.push_back(entry);
    }

    std::stable_sort(groups.begin(), groups.end(), [](Group const& lhs, Group const& rhs) {
        if (lhs.source != rhs.source)
        {
            return lhs.source < rhs.source;
        }
        return lhs.kind < rhs.kind;
    });
    for (auto& group : groups)
    {
        std::stable_sort(group.entries.begin(),
                         group.entries.end(),
                         [](StartupEntry const* lhs, StartupEntry const* rhs) { return lhs->name < rhs->name; });
    }

    constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_BordersV |
                                      ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY;
    if (!ImGui::BeginTable("startup-groups-table", 5, flags, size))
    {
        return;
    }
    ImGui::TableSetupColumn("Entry", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("Enabled", ImGuiTableColumnFlags_WidthFixed, 90.0F);
    ImGui::TableSetupColumn("Flags", ImGuiTableColumnFlags_WidthFixed, 140.0F);
    ImGui::TableSetupColumn("Path", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("Command", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableHeadersRow();

    for (auto const& group : groups)
    {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::PushID((group.source + group.kind).c_str());
        auto const label = group.source + " / " + group.kind + " (" + std::to_string(group.entries.size()) + ")";
        bool const open = ImGui::TreeNodeEx("##startup-group",
                                            ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAllColumns |
                                                    ImGuiTreeNodeFlags_OpenOnArrow,
                                            "%s",
                                            label.c_str());
        ImGui::PopID();
        if (!open)
        {
            continue;
        }

        for (auto const* entry : group.entries)
        {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::PushID(entry);
            bool const selected = selected_startup_key_ == startup_entry_key(*entry);
            if (ImGui::Selectable(entry->name.c_str(), selected, ImGuiSelectableFlags_SpanAllColumns))
            {
                selected_startup_key_ = startup_entry_key(*entry);
            }
            ImGui::PopID();
            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(entry->enabled ? "yes" : "no");
            ImGui::TableSetColumnIndex(2);
            auto const flags_text = startup_flags_text(*entry);
            ImGui::TextUnformatted(flags_text.c_str());
            ImGui::TableSetColumnIndex(3);
            ImGui::TextUnformatted(entry->path.c_str());
            ImGui::TableSetColumnIndex(4);
            ImGui::TextUnformatted(entry->command.c_str());
        }
        ImGui::TreePop();
    }
    ImGui::EndTable();
}

void GuiState::draw_selected_startup_panel(ImVec2 size)
{
    if (!ui::begin_panel("selected-startup-panel", size))
    {
        ui::end_panel();
        return;
    }

    ImGui::SeparatorText("Selected startup entry");
    auto const* entry = selected_startup_entry();
    if (entry == nullptr)
    {
        ImGui::TextDisabled("Select a startup entry to inspect its source and command.");
        ui::end_panel();
        return;
    }

    ImGui::Text("%s", entry->name.c_str());
    ImGui::SameLine();
    ImGui::TextDisabled("%s / %s", entry->source.c_str(), entry->kind.c_str());

    if (ImGui::Button("Copy Command"))
    {
        ImGui::SetClipboardText(entry->command.c_str());
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(entry->path.empty());
    if (ImGui::Button("Copy Path"))
    {
        ImGui::SetClipboardText(entry->path.c_str());
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    bool const can_toggle_startup = entry->kind == "desktop" || entry->kind == "launchd-plist";
    ImGui::BeginDisabled(!can_toggle_startup || startup_action_worker_.status().running);
    if (entry->enabled)
    {
        if (ImGui::Button("Disable"))
        {
            startup_action_worker_.request(StartupActionRequest{StartupAction::disable, entry->path, ""});
        }
    }
    else
    {
        if (ImGui::Button("Enable"))
        {
            startup_action_worker_.request(StartupActionRequest{StartupAction::enable, entry->path, ""});
        }
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(entry->kind != "desktop" || startup_action_worker_.status().running);
    if (ImGui::Button("Edit File"))
    {
        open_startup_edit_modal();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(entry->kind != "systemd-unit");
    if (ImGui::Button("Inspect Unit"))
    {
        selected_service_ = entry->name;
        selected_service_scope_ = startup_systemd_scope(*entry);
        service_details_worker_.request(entry->name, selected_service_scope_);
    }
    ImGui::EndDisabled();

    if (ImGui::BeginTable("startup-summary", 2, ImGuiTableFlags_SizingStretchProp))
    {
        ImGui::TableNextColumn();
        text_metric("Enabled", entry->enabled ? "yes" : "no");
        ImGui::TableNextColumn();
        text_metric("Kind", entry->kind);
        ImGui::TableNextColumn();
        text_metric("Hidden", entry->hidden ? "yes" : "no");
        ImGui::TableNextColumn();
        text_metric("Duplicate", entry->duplicate ? "yes" : "no");
        ImGui::TableNextColumn();
        text_metric("Source", entry->source);
        ImGui::TableNextColumn();
        text_metric("Path", entry->path.empty() ? "-" : entry->path);
        ImGui::EndTable();
    }

    ImGui::TextWrapped("Command: %s", entry->command.c_str());
    if (!entry->icon.empty())
    {
        ImGui::TextWrapped("Icon: %s", entry->icon.c_str());
    }
    if (entry->duplicate)
    {
        ImGui::SeparatorText("Duplicates");
        for (auto const& path : entry->duplicate_paths)
        {
            ImGui::BulletText("%s", path.c_str());
        }
    }

    if (entry->kind == "systemd-unit")
    {
        ImGui::SeparatorText("Systemd");
        ImGui::TextDisabled("Use Inspect Unit to load this unit in the Services detail panel.");
        ImGui::BeginDisabled(service_action_worker_.status().running);
        if (ImGui::Button("Disable Unit"))
        {
            selected_service_ = entry->name;
            selected_service_scope_ = startup_systemd_scope(*entry);
            request_service_action(ServiceAction::disable);
        }
        ImGui::EndDisabled();
    }
    else if (entry->kind == "desktop")
    {
        ImGui::SeparatorText("Desktop autostart");
        ImGui::TextDisabled("Enable/Disable toggles Hidden=true in the desktop file.");
    }
    else if (entry->kind == "launchd-plist")
    {
        ImGui::SeparatorText("launchd");
        ImGui::TextDisabled("Enable/Disable toggles launchd's disabled state for this plist label.");
    }
    else if (entry->kind == "cron")
    {
        ImGui::SeparatorText("Cron");
        ImGui::TextDisabled("Cron @reboot entries are currently inspect-only.");
    }

    ui::end_panel();
}

void GuiState::draw_startup()
{
    if (!selected_startup_key_.empty() && selected_startup_entry() == nullptr)
    {
        selected_startup_key_.clear();
    }

    ImGui::SetNextItemWidth(320.0F);
    ImGui::InputTextWithHint("##startup-filter", "Filter startup entries", &startup_filter_);
    ImGui::SameLine();
    if (ImGui::Button("Clear"))
    {
        startup_filter_.clear();
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("Table", startup_view_mode_ == StartupViewMode::table))
    {
        startup_view_mode_ = StartupViewMode::table;
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("By Source", startup_view_mode_ == StartupViewMode::source))
    {
        startup_view_mode_ = StartupViewMode::source;
    }

    std::vector<StartupEntry const*> visible_entries;
    visible_entries.reserve(snapshot_.startup_entries.size());
    for (auto const& entry : snapshot_.startup_entries)
    {
        auto const flags_text = startup_flags_text(entry);
        if (!startup_filter_.empty() && !contains_case_insensitive(entry.name, startup_filter_) &&
            !contains_case_insensitive(entry.command, startup_filter_) &&
            !contains_case_insensitive(entry.source, startup_filter_) &&
            !contains_case_insensitive(entry.kind, startup_filter_) &&
            !contains_case_insensitive(flags_text, startup_filter_) &&
            !contains_case_insensitive(entry.path, startup_filter_))
        {
            continue;
        }
        visible_entries.push_back(&entry);
    }

    std::size_t desktop_count = 0;
    std::size_t systemd_count = 0;
    std::size_t launchd_count = 0;
    std::size_t cron_count = 0;
    std::size_t hidden_count = 0;
    std::size_t duplicate_count = 0;
    for (auto const& entry : snapshot_.startup_entries)
    {
        if (entry.kind == "desktop")
        {
            ++desktop_count;
        }
        else if (entry.kind == "systemd-unit")
        {
            ++systemd_count;
        }
        else if (entry.kind == "launchd-plist")
        {
            ++launchd_count;
        }
        else if (entry.kind == "cron")
        {
            ++cron_count;
        }
        if (entry.hidden)
        {
            ++hidden_count;
        }
        if (entry.duplicate)
        {
            ++duplicate_count;
        }
    }
    ImGui::TextDisabled("Showing %zu of %zu startup entries | desktop %zu | "
                        "systemd %zu | launchd %zu | cron %zu | hidden %zu | duplicate %zu",
                        visible_entries.size(),
                        snapshot_.startup_entries.size(),
                        desktop_count,
                        systemd_count,
                        launchd_count,
                        cron_count,
                        hidden_count,
                        duplicate_count);

    float const width = ImGui::GetContentRegionAvail().x;
    float const height = ImGui::GetContentRegionAvail().y;
    bool const side_by_side = width >= 1180.0F && height >= 420.0F;
    if (side_by_side)
    {
        if (ImGui::BeginTable("startup-workspace", 2, ImGuiTableFlags_SizingStretchProp, ImVec2(0.0F, 0.0F)))
        {
            ImGui::TableSetupColumn("Entries", ImGuiTableColumnFlags_WidthStretch, 0.64F);
            ImGui::TableSetupColumn("Details", ImGuiTableColumnFlags_WidthStretch, 0.36F);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            if (startup_view_mode_ == StartupViewMode::table)
            {
                draw_startup_list(visible_entries, ImVec2(0.0F, 0.0F));
            }
            else
            {
                draw_startup_groups(visible_entries, ImVec2(0.0F, 0.0F));
            }
            ImGui::TableSetColumnIndex(1);
            draw_selected_startup_panel(ImVec2(0.0F, 0.0F));
            ImGui::EndTable();
        }
    }
    else
    {
        float const panel_height = std::clamp(height * 0.38F, 190.0F, 340.0F);
        float const list_height = std::max(220.0F, height - panel_height - ImGui::GetStyle().ItemSpacing.y);
        if (startup_view_mode_ == StartupViewMode::table)
        {
            draw_startup_list(visible_entries, ImVec2(0.0F, list_height));
        }
        else
        {
            draw_startup_groups(visible_entries, ImVec2(0.0F, list_height));
        }
        draw_selected_startup_panel(ImVec2(0.0F, panel_height));
    }
}
