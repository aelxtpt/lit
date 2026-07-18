// Included by GuiApp.cpp; keep GuiState section methods grouped by UI area.
void GuiState::draw_privilege_modal()
{
    if (open_privilege_popup_)
    {
        ImGui::OpenPopup("Run as Administrator");
        open_privilege_popup_ = false;
    }

    if (!ImGui::BeginPopupModal("Run as Administrator", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        return;
    }

    ImGui::TextWrapped("OIT will close the current local session and ask the operating system for administrator "
                       "authentication.");
    ImGui::TextWrapped("The relaunched GUI can inspect restricted process data and perform system-wide actions.");
    ImGui::Spacing();
    ImGui::TextColored(ui::palette().warning,
                       "Only use administrator mode while you need the additional access.");
    ImGui::Separator();

    if (ui::button("Relaunch as Administrator", ui::Tone::warning, ImVec2(230.0F, 0.0F)))
    {
        elevation_requested_ = true;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel", ImVec2(100.0F, 0.0F)))
    {
        ImGui::CloseCurrentPopup();
    }

    ImGui::EndPopup();
}

void GuiState::draw_action_modal()
{
    if (open_action_popup_)
    {
        ImGui::OpenPopup("Confirm process action");
        open_action_popup_ = false;
    }

    if (ImGui::BeginPopupModal("Confirm process action", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        char const* action_name = "action";
        if (pending_action_)
        {
            action_name = process_action_label(*pending_action_);
        }

        ImGui::Text("Confirm %s for PID %d?", action_name, pending_action_pid_);
        ImGui::Separator();
        if (ImGui::Button("Confirm", ImVec2(120.0F, 0.0F)) && pending_action_)
        {
            process_action_worker_.request(ProcessActionRequest{*pending_action_, pending_action_pid_, 0, {}});
            pending_action_.reset();
            pending_action_pid_ = 0;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120.0F, 0.0F)))
        {
            pending_action_.reset();
            pending_action_pid_ = 0;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void GuiState::draw_service_action_modal()
{
    if (open_service_action_popup_)
    {
        ImGui::OpenPopup("Confirm service action");
        open_service_action_popup_ = false;
    }

    if (ImGui::BeginPopupModal("Confirm service action", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        char const* action_name = pending_service_action_ ? service_action_label(*pending_service_action_) : "action";
        ImGui::Text("Confirm %s for %s?",
                    action_name,
                    service_unit_label(pending_service_scope_, pending_service_unit_).c_str());
        ImGui::Separator();
        if (ImGui::Button("Confirm", ImVec2(120.0F, 0.0F)) && pending_service_action_)
        {
            service_action_worker_.request(*pending_service_action_, pending_service_unit_, pending_service_scope_);
            pending_service_action_.reset();
            pending_service_unit_.clear();
            pending_service_scope_ = "system";
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120.0F, 0.0F)))
        {
            pending_service_action_.reset();
            pending_service_unit_.clear();
            pending_service_scope_ = "system";
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void GuiState::draw_startup_edit_modal()
{
    if (open_startup_edit_popup_)
    {
        ImGui::OpenPopup("Edit startup entry");
        open_startup_edit_popup_ = false;
    }

    if (ImGui::BeginPopupModal("Edit startup entry", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        if (requested_startup_edit_path_.empty())
        {
            ImGui::TextDisabled("Selected startup entry is no longer available.");
            if (ImGui::Button("Close", ImVec2(120.0F, 0.0F)))
            {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
            return;
        }

        ImGui::TextWrapped("%s", requested_startup_edit_path_.c_str());
        ImGui::Separator();
        ImGui::InputTextMultiline("##startup-entry-content",
                                  &requested_startup_edit_text_,
                                  ImVec2(780.0F, 420.0F),
                                  ImGuiInputTextFlags_AllowTabInput);
        ImGui::Separator();

        auto const status = startup_action_worker_.status();
        bool const busy = status.running;
        ImGui::BeginDisabled(busy || text::trim(requested_startup_edit_text_).empty());
        if (ImGui::Button("Save File", ImVec2(140.0F, 0.0F)))
        {
            startup_action_worker_.request(StartupActionRequest{
                    StartupAction::save, requested_startup_edit_path_, requested_startup_edit_text_});
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120.0F, 0.0F)))
        {
            ImGui::CloseCurrentPopup();
        }
        if (busy)
        {
            ImGui::SameLine();
            ImGui::TextDisabled("saving...");
        }
        ImGui::EndPopup();
    }
}

void GuiState::draw_service_override_modal()
{
    if (open_service_override_popup_)
    {
        ImGui::OpenPopup("Create systemd override");
        open_service_override_popup_ = false;
    }

    if (ImGui::BeginPopupModal("Create systemd override", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        if (!selected_service_)
        {
            ImGui::TextDisabled("Selected unit is no longer available.");
            if (ImGui::Button("Close", ImVec2(120.0F, 0.0F)))
            {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
            return;
        }

        ImGui::Text("Override for %s", service_unit_label(selected_service_scope_, *selected_service_).c_str());
        ImGui::TextDisabled("Saved with systemctl edit --stdin, then daemon-reload.");
        ImGui::Separator();
        ImGui::InputTextMultiline("##override-content",
                                  &requested_override_text_,
                                  ImVec2(720.0F, 360.0F),
                                  ImGuiInputTextFlags_AllowTabInput);
        ImGui::Separator();

        auto const override_status = service_override_worker_.status();
        bool const busy = override_status.running;
        ImGui::BeginDisabled(busy || text::trim(requested_override_text_).empty());
        if (ImGui::Button("Save Override", ImVec2(140.0F, 0.0F)))
        {
            service_override_worker_.request(
                    ServiceOverrideRequest{*selected_service_, selected_service_scope_, requested_override_text_});
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120.0F, 0.0F)))
        {
            ImGui::CloseCurrentPopup();
        }
        if (busy)
        {
            ImGui::SameLine();
            ImGui::TextDisabled("saving...");
        }
        ImGui::EndPopup();
    }
}

void GuiState::draw_priority_modal()
{
    if (open_priority_popup_)
    {
        ImGui::OpenPopup("Change process priority");
        open_priority_popup_ = false;
    }

    if (ImGui::BeginPopupModal("Change process priority", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        auto const* selected = selected_process();
        if (selected == nullptr)
        {
            ImGui::TextDisabled("Selected process is no longer available.");
            if (ImGui::Button("Close", ImVec2(120.0F, 0.0F)))
            {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
            return;
        }

        ImGui::Text("%s", selected->info.name.c_str());
        ImGui::SameLine();
        ImGui::TextDisabled("PID %d", selected->info.pid);
        ImGui::SetNextItemWidth(260.0F);
        ImGui::SliderInt("Nice", &requested_nice_, -20, 19);
        ImGui::Separator();
        if (ImGui::Button("Confirm", ImVec2(120.0F, 0.0F)))
        {
            process_action_worker_.request(
                    ProcessActionRequest{ProcessAction::set_priority, selected->info.pid, requested_nice_, {}});
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120.0F, 0.0F)))
        {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void GuiState::draw_affinity_modal()
{
    if (open_affinity_popup_)
    {
        ImGui::OpenPopup("Change CPU affinity");
        open_affinity_popup_ = false;
    }

    if (ImGui::BeginPopupModal("Change CPU affinity", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        auto const* selected = selected_process();
        auto const cpus = available_cpu_indexes(snapshot_.performance);
        if (selected == nullptr)
        {
            ImGui::TextDisabled("Selected process is no longer available.");
            if (ImGui::Button("Close", ImVec2(120.0F, 0.0F)))
            {
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
            return;
        }
        if (requested_affinity_.size() != cpus.size())
        {
            requested_affinity_.assign(cpus.size(), 1);
        }

        ImGui::Text("%s", selected->info.name.c_str());
        ImGui::SameLine();
        ImGui::TextDisabled("PID %d", selected->info.pid);

        if (cpus.empty())
        {
            ImGui::TextDisabled("No per-core CPU entries are available yet.");
        }
        else
        {
            if (ImGui::Button("All"))
            {
                std::fill(requested_affinity_.begin(), requested_affinity_.end(), 1);
            }
            ImGui::SameLine();
            if (ImGui::Button("None"))
            {
                std::fill(requested_affinity_.begin(), requested_affinity_.end(), 0);
            }

            float const width = ImGui::GetContentRegionAvail().x;
            int const columns = width >= 520.0F ? 4 : (width >= 360.0F ? 3 : 2);
            if (ImGui::BeginTable("affinity-cpu-grid", columns, ImGuiTableFlags_SizingStretchSame))
            {
                for (std::size_t i = 0; i < cpus.size(); ++i)
                {
                    ImGui::TableNextColumn();
                    bool checked = requested_affinity_[i] != 0;
                    auto const label = "CPU " + std::to_string(cpus[i]);
                    if (ImGui::Checkbox(label.c_str(), &checked))
                    {
                        requested_affinity_[i] = checked ? 1 : 0;
                    }
                }
                ImGui::EndTable();
            }
        }

        std::vector<int> selected_cpus;
        selected_cpus.reserve(cpus.size());
        for (std::size_t i = 0; i < cpus.size(); ++i)
        {
            if (requested_affinity_[i] != 0)
            {
                selected_cpus.push_back(cpus[i]);
            }
        }

        ImGui::Separator();
        ImGui::BeginDisabled(selected_cpus.empty());
        if (ImGui::Button("Confirm", ImVec2(120.0F, 0.0F)))
        {
            process_action_worker_.request(
                    ProcessActionRequest{ProcessAction::set_affinity, selected->info.pid, 0, selected_cpus});
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(120.0F, 0.0F)))
        {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void GuiState::draw_process_properties_modal()
{
    if (!show_process_properties_)
    {
        return;
    }

    ImGui::SetNextWindowSize(ImVec2(900.0F, 650.0F), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Process Properties", &show_process_properties_))
    {
        ImGui::End();
        return;
    }

    auto const status = process_details_worker_.status();
    bool const details_match = process_details_.info.pid == selected_pid_;

    if (status.loading)
    {
        if (status.loading_pid)
        {
            ImGui::TextDisabled("Loading PID %d...", *status.loading_pid);
        }
        else
        {
            ImGui::TextDisabled("Loading...");
        }
    }
    if (!status.last_error.empty())
    {
        ImGui::TextColored(ui::status_color(false), "%s", status.last_error.c_str());
    }

    if (!details_match)
    {
        ImGui::TextDisabled("Waiting for process details.");
        ImGui::End();
        return;
    }

    auto const& details = process_details_;
    ImGui::Text("%s", details.info.name.c_str());
    ImGui::SameLine();
    ImGui::TextDisabled("PID %d | PPID %d | user %s", details.info.pid, details.info.ppid, details.info.user.c_str());
    ImGui::Separator();

    if (ImGui::Button("Refresh"))
    {
        process_details_worker_.request(details.info.pid);
    }
    ImGui::SameLine();
    if (ImGui::Button("Copy Details"))
    {
        auto const text = process_details_text(details);
        ImGui::SetClipboardText(text.c_str());
    }
    ImGui::SameLine();
    if (ImGui::Button("Export"))
    {
        auto const path = process_details_export_path(config_store_, details.info.pid);
        try
        {
            if (!path.parent_path().empty())
            {
                std::filesystem::create_directories(path.parent_path());
            }
            std::ofstream file(path, std::ios::trunc);
            file << process_details_text(details);
            if (!file)
            {
                throw std::runtime_error("could not write " + path.string());
            }
            add_event("process", "exported " + path.string(), true);
        }
        catch (std::exception const& error)
        {
            add_event("process", std::string("export failed: ") + error.what(), false);
        }
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(260.0F);
    ImGui::InputTextWithHint("##process-details-filter", "Filter details", &process_details_filter_);

    if (ImGui::BeginTabBar("process-properties-tabs",
                           ImGuiTabBarFlags_Reorderable | ImGuiTabBarFlags_FittingPolicyScroll))
    {
        if (ImGui::BeginTabItem("Summary"))
        {
            ImGui::Text("State: %s", details.info.state.c_str());
            ImGui::Text("Threads: %d", details.info.thread_count);
            ImGui::Text("Priority/Nice: %d / %d", details.info.priority, details.info.nice);
            ImGui::Text("Last CPU: %d", details.info.last_cpu);
            ImGui::Text("RSS: %s", format_bytes(details.info.rss_bytes).c_str());
            ImGui::Text("VMS: %s", format_bytes(details.info.vms_bytes).c_str());
            ImGui::Text("Swap: %s", format_bytes(details.info.swap_bytes).c_str());
            ImGui::Text("Read bytes: %s", format_bytes(details.info.read_bytes).c_str());
            ImGui::Text("Write bytes: %s", format_bytes(details.info.write_bytes).c_str());
            ImGui::SeparatorText("Paths");
            ImGui::TextWrapped("Executable: %s", details.info.exe_path.c_str());
            ImGui::TextWrapped("CWD: %s", details.info.cwd.c_str());
            ImGui::TextWrapped("Command: %s", details.info.command.c_str());
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Relations"))
        {
            ImGui::SeparatorText("Parent");
            if (details.parent && process_info_matches_filter(*details.parent, process_details_filter_))
            {
                ImGui::TextWrapped("%s", process_info_line(*details.parent).c_str());
                if (ImGui::Button("Open Parent"))
                {
                    open_process_properties(details.parent->pid);
                }
            }
            else
            {
                ImGui::TextDisabled("-");
            }

            ImGui::SeparatorText("Children");
            std::vector<ProcessInfo const*> visible_children;
            visible_children.reserve(details.children.size());
            for (auto const& child : details.children)
            {
                if (process_info_matches_filter(child, process_details_filter_))
                {
                    visible_children.push_back(&child);
                }
            }
            if (ImGui::BeginTable("details-children",
                                  5,
                                  ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_ScrollY |
                                          ImGuiTableFlags_Resizable,
                                  ImVec2(0.0F, 0.0F)))
            {
                ImGui::TableSetupColumn("PID", ImGuiTableColumnFlags_WidthFixed, 80.0F);
                ImGui::TableSetupColumn("Name");
                ImGui::TableSetupColumn("State", ImGuiTableColumnFlags_WidthFixed, 80.0F);
                ImGui::TableSetupColumn("User", ImGuiTableColumnFlags_WidthFixed, 120.0F);
                ImGui::TableSetupColumn("Command");
                ImGui::TableHeadersRow();
                ImGuiListClipper clipper;
                clipper.Begin(static_cast<int>(visible_children.size()));
                while (clipper.Step())
                {
                    for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
                    {
                        auto const& child = *visible_children[static_cast<std::size_t>(i)];
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::PushID(child.pid);
                        if (ImGui::Selectable(
                                    std::to_string(child.pid).c_str(), false, ImGuiSelectableFlags_SpanAllColumns))
                        {
                            open_process_properties(child.pid);
                        }
                        ImGui::PopID();
                        ImGui::TableSetColumnIndex(1);
                        ImGui::TextUnformatted(child.name.c_str());
                        ImGui::TableSetColumnIndex(2);
                        ImGui::TextUnformatted(child.state.c_str());
                        ImGui::TableSetColumnIndex(3);
                        ImGui::TextUnformatted(child.user.c_str());
                        ImGui::TableSetColumnIndex(4);
                        ImGui::TextUnformatted(child.command.c_str());
                    }
                }
                ImGui::EndTable();
            }
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Threads"))
        {
            std::vector<ThreadInfo const*> visible_threads;
            visible_threads.reserve(details.threads.size());
            for (auto const& thread : details.threads)
            {
                if (thread_matches_filter(thread, process_details_filter_))
                {
                    visible_threads.push_back(&thread);
                }
            }
            if (ImGui::BeginTable("details-threads",
                                  5,
                                  ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_ScrollY |
                                          ImGuiTableFlags_Resizable,
                                  ImVec2(0.0F, 0.0F)))
            {
                ImGui::TableSetupColumn("TID");
                ImGui::TableSetupColumn("Name");
                ImGui::TableSetupColumn("State");
                ImGui::TableSetupColumn("Priority");
                ImGui::TableSetupColumn("Nice");
                ImGui::TableHeadersRow();
                ImGuiListClipper clipper;
                clipper.Begin(static_cast<int>(visible_threads.size()));
                while (clipper.Step())
                {
                    for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
                    {
                        auto const& thread = *visible_threads[static_cast<std::size_t>(i)];
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::Text("%lld", static_cast<long long>(thread.tid));
                        ImGui::TableSetColumnIndex(1);
                        ImGui::TextUnformatted(thread.name.c_str());
                        ImGui::TableSetColumnIndex(2);
                        ImGui::TextUnformatted(thread.state.c_str());
                        ImGui::TableSetColumnIndex(3);
                        ImGui::Text("%d", thread.priority);
                        ImGui::TableSetColumnIndex(4);
                        ImGui::Text("%d", thread.nice);
                    }
                }
                ImGui::EndTable();
            }
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Files"))
        {
            std::vector<FileDescriptorInfo const*> visible_fds;
            visible_fds.reserve(details.fds.size());
            for (auto const& fd : details.fds)
            {
                if (fd_matches_filter(fd, process_details_filter_))
                {
                    visible_fds.push_back(&fd);
                }
            }
            if (ImGui::BeginTable("details-fds",
                                  4,
                                  ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_ScrollY |
                                          ImGuiTableFlags_Resizable,
                                  ImVec2(0.0F, 0.0F)))
            {
                ImGui::TableSetupColumn("FD", ImGuiTableColumnFlags_WidthFixed, 70.0F);
                ImGui::TableSetupColumn("Kind", ImGuiTableColumnFlags_WidthFixed, 120.0F);
                ImGui::TableSetupColumn("Target");
                ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthFixed, 90.0F);
                ImGui::TableHeadersRow();
                ImGuiListClipper clipper;
                clipper.Begin(static_cast<int>(visible_fds.size()));
                while (clipper.Step())
                {
                    for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
                    {
                        auto const& fd = *visible_fds[static_cast<std::size_t>(i)];
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::Text("%d", fd.fd);
                        ImGui::TableSetColumnIndex(1);
                        ImGui::TextUnformatted(fd.kind.c_str());
                        ImGui::TableSetColumnIndex(2);
                        ImGui::TextUnformatted(fd.target.c_str());
                        ImGui::TableSetColumnIndex(3);
                        ImGui::PushID(fd.fd);
                        if (ImGui::Button("Copy"))
                        {
                            ImGui::SetClipboardText(fd.target.c_str());
                        }
                        ImGui::PopID();
                    }
                }
                ImGui::EndTable();
            }
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Sockets"))
        {
            std::vector<SocketInfo const*> visible_sockets;
            visible_sockets.reserve(details.sockets.size());
            for (auto const& socket : details.sockets)
            {
                if (detail_socket_matches_filter(socket, process_details_filter_))
                {
                    visible_sockets.push_back(&socket);
                }
            }
            if (ImGui::BeginTable("details-sockets",
                                  7,
                                  ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_ScrollY |
                                          ImGuiTableFlags_Resizable,
                                  ImVec2(0.0F, 0.0F)))
            {
                ImGui::TableSetupColumn("Proto");
                ImGui::TableSetupColumn("Local");
                ImGui::TableSetupColumn("Remote");
                ImGui::TableSetupColumn("State");
                ImGui::TableSetupColumn("UID");
                ImGui::TableSetupColumn("Inode");
                ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthFixed, 100.0F);
                ImGui::TableHeadersRow();
                for (auto const* socket_ptr : visible_sockets)
                {
                    auto const& socket = *socket_ptr;
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::TextUnformatted(socket.protocol.c_str());
                    ImGui::TableSetColumnIndex(1);
                    ImGui::TextUnformatted(format_endpoint(socket, true).c_str());
                    ImGui::TableSetColumnIndex(2);
                    ImGui::TextUnformatted(format_endpoint(socket, false).c_str());
                    ImGui::TableSetColumnIndex(3);
                    ImGui::TextUnformatted(socket.state.c_str());
                    ImGui::TableSetColumnIndex(4);
                    ImGui::Text("%u", socket.uid);
                    ImGui::TableSetColumnIndex(5);
                    ImGui::Text("%lu", static_cast<unsigned long>(socket.inode));
                    ImGui::TableSetColumnIndex(6);
                    auto const socket_id = std::to_string(socket.inode);
                    ImGui::PushID(socket_id.c_str());
                    if (ImGui::Button("Focus"))
                    {
                        selected_connection_inode_ = socket.inode;
                        active_tab_ = ActiveTab::connections;
                        show_process_properties_ = false;
                    }
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Maps"))
        {
            std::vector<MemoryMapInfo const*> visible_maps;
            visible_maps.reserve(details.maps.size());
            for (auto const& map : details.maps)
            {
                if (map_matches_filter(map, process_details_filter_))
                {
                    visible_maps.push_back(&map);
                }
            }
            if (ImGui::BeginTable("details-maps",
                                  7,
                                  ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_ScrollY |
                                          ImGuiTableFlags_Resizable,
                                  ImVec2(0.0F, 0.0F)))
            {
                ImGui::TableSetupColumn("Start");
                ImGui::TableSetupColumn("End");
                ImGui::TableSetupColumn("Perms");
                ImGui::TableSetupColumn("Offset");
                ImGui::TableSetupColumn("Inode");
                ImGui::TableSetupColumn("Path");
                ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthFixed, 90.0F);
                ImGui::TableHeadersRow();
                ImGuiListClipper clipper;
                clipper.Begin(static_cast<int>(visible_maps.size()));
                while (clipper.Step())
                {
                    for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
                    {
                        auto const& map = *visible_maps[static_cast<std::size_t>(i)];
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::Text("0x%lx", static_cast<unsigned long>(map.start));
                        ImGui::TableSetColumnIndex(1);
                        ImGui::Text("0x%lx", static_cast<unsigned long>(map.end));
                        ImGui::TableSetColumnIndex(2);
                        ImGui::TextUnformatted(map.permissions.c_str());
                        ImGui::TableSetColumnIndex(3);
                        ImGui::Text("0x%lx", static_cast<unsigned long>(map.offset));
                        ImGui::TableSetColumnIndex(4);
                        ImGui::Text("%lu", static_cast<unsigned long>(map.inode));
                        ImGui::TableSetColumnIndex(5);
                        ImGui::TextUnformatted(map.path.c_str());
                        ImGui::TableSetColumnIndex(6);
                        auto const map_id = std::to_string(map.start);
                        ImGui::PushID(map_id.c_str());
                        ImGui::BeginDisabled(map.path.empty());
                        if (ImGui::Button("Copy"))
                        {
                            ImGui::SetClipboardText(map.path.c_str());
                        }
                        ImGui::EndDisabled();
                        ImGui::PopID();
                    }
                }
                ImGui::EndTable();
            }
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Environment"))
        {
            std::vector<std::pair<std::string const*, std::string const*>> visible_environment;
            visible_environment.reserve(details.environment.size());
            for (auto const& [key, value] : details.environment)
            {
                if (environment_matches_filter(key, value, process_details_filter_))
                {
                    visible_environment.push_back({&key, &value});
                }
            }
            if (ImGui::BeginTable("details-env",
                                  3,
                                  ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_ScrollY |
                                          ImGuiTableFlags_Resizable,
                                  ImVec2(0.0F, 0.0F)))
            {
                ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthFixed, 240.0F);
                ImGui::TableSetupColumn("Value");
                ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthFixed, 90.0F);
                ImGui::TableHeadersRow();
                for (auto const& [key, value] : visible_environment)
                {
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::TextUnformatted(key->c_str());
                    ImGui::TableSetColumnIndex(1);
                    ImGui::TextWrapped("%s", value->c_str());
                    ImGui::TableSetColumnIndex(2);
                    ImGui::PushID(key->c_str());
                    if (ImGui::Button("Copy"))
                    {
                        auto const item = *key + "=" + *value;
                        ImGui::SetClipboardText(item.c_str());
                    }
                    ImGui::PopID();
                }
                ImGui::EndTable();
            }
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Security"))
        {
            auto const& credentials = details.credentials;
            ImGui::Text("UID: real %u effective %u saved %u fs %u",
                        credentials.real_uid,
                        credentials.effective_uid,
                        credentials.saved_uid,
                        credentials.fs_uid);
            ImGui::Text("GID: real %u effective %u saved %u fs %u",
                        credentials.real_gid,
                        credentials.effective_gid,
                        credentials.saved_gid,
                        credentials.fs_gid);
            ImGui::Text("CapEff: %s", credentials.capabilities_effective.c_str());
            ImGui::Text("CapPrm: %s", credentials.capabilities_permitted.c_str());
            ImGui::Text("Seccomp: %s", credentials.seccomp.c_str());
            ImGui::Text("NoNewPrivs: %s", credentials.no_new_privs.c_str());
            ImGui::SeparatorText("Namespaces");
            for (auto const& [name, link] : details.namespaces.links)
            {
                if (!process_details_filter_.empty() && !contains_case_insensitive(name, process_details_filter_) &&
                    !contains_case_insensitive(link, process_details_filter_))
                {
                    continue;
                }
                ImGui::Text("%s: %s", name.c_str(), link.c_str());
            }
            ImGui::SeparatorText("Cgroups");
            for (auto const& entry : details.cgroup.entries)
            {
                if (!contains_case_insensitive(entry, process_details_filter_))
                {
                    continue;
                }
                ImGui::TextWrapped("%s", entry.c_str());
            }
            ImGui::EndTabItem();
        }

        ImGui::EndTabBar();
    }

    ImGui::End();
}
