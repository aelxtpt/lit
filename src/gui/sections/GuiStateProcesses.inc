// Included by GuiApp.cpp; keep GuiState section methods grouped by UI area.
void GuiState::draw_application_menu()
{
    if (!ImGui::BeginMenuBar())
    {
        return;
    }

    if (ImGui::BeginMenu("OIT"))
    {
        if (target_config_.ssh_target)
        {
            ImGui::MenuItem("Remote privileges are managed over SSH", nullptr, false, false);
        }
        else if (process::has_administrator_privileges())
        {
            ImGui::MenuItem("Administrator Session Active", nullptr, true, false);
        }
        else if (ImGui::MenuItem("Run as Administrator..."))
        {
            open_privilege_popup_ = true;
        }

        ImGui::EndMenu();
    }

    ImGui::EndMenuBar();
}

void GuiState::draw_top_bar()
{
    auto const worker_status = snapshot_worker_.status();
    auto const process_status = process_action_worker_.status();
    auto const service_status = service_action_worker_.status();
    auto const override_status = service_override_worker_.status();
    auto const disk_status = disk_action_worker_.status();
    auto const disk_usage_status = disk_usage_worker_.status();

    if (!have_snapshot_)
    {
        ImGui::TextDisabled("%s", worker_status.sampling ? "collecting first snapshot..." : "waiting");
        if (!worker_status.last_error.empty())
        {
            ImGui::TextColored(ui::status_color(false), "%s", worker_status.last_error.c_str());
        }
        return;
    }

    auto const& perf = snapshot_.performance;
    uint64_t const used = perf.memory.total_bytes > perf.memory.available_bytes
                                  ? perf.memory.total_bytes - perf.memory.available_bytes
                                  : 0;
    float const content_width = ImGui::GetContentRegionAvail().x;
    bool const compact_header = content_width < 900.0F;

    auto const privilege_label = target_config_.ssh_target
                                         ? "remote SSH identity"
                                         : (process::has_administrator_privileges() ? "administrator" : "standard user");
    ImGui::TextDisabled("%s | kernel %s | target %s | %s",
                        perf.distro.c_str(),
                        perf.kernel_release.c_str(),
                        target_label_.c_str(),
                        privilege_label);
    ImGui::Separator();

    if (ui::button("Refresh", ui::Tone::accent))
    {
        snapshot_worker_.request_refresh();
        add_event("refresh", "manual refresh requested", true);
    }
    if (!compact_header)
    {
        ImGui::SameLine();
    }
    ImGui::Checkbox("Auto", &auto_refresh_);
    if (!compact_header)
    {
        ImGui::SameLine();
    }
    ImGui::SetNextItemWidth(160.0F);
    ImGui::SliderInt("Refresh ms", &refresh_ms_, 250, 5000);
    if (!compact_header)
    {
        ImGui::SameLine();
    }
    ImGui::Text("Load %.2f %.2f %.2f", perf.load1, perf.load5, perf.load15);
    if (!compact_header)
    {
        ImGui::SameLine();
    }
    ImGui::TextDisabled(worker_status.sampling ? "sampling..." : "idle");
    if (process_status.running && process_status.pid && process_status.action)
    {
        if (!compact_header)
        {
            ImGui::SameLine();
        }
        ImGui::TextDisabled("process: %s PID %d", process_action_label(*process_status.action), *process_status.pid);
    }
    if (service_status.running && service_status.unit && service_status.scope && service_status.action)
    {
        if (!compact_header)
        {
            ImGui::SameLine();
        }
        ImGui::TextDisabled("systemd: %s %s",
                            service_action_label(*service_status.action),
                            service_unit_label(*service_status.scope, *service_status.unit).c_str());
    }
    if (override_status.running && override_status.unit && override_status.scope)
    {
        if (!compact_header)
        {
            ImGui::SameLine();
        }
        ImGui::TextDisabled("systemd: override %s",
                            service_unit_label(*override_status.scope, *override_status.unit).c_str());
    }
    if (disk_status.running && disk_status.action)
    {
        if (!compact_header)
        {
            ImGui::SameLine();
        }
        ImGui::TextDisabled("disk: %s", disk_action_label(*disk_status.action));
    }
    if (disk_usage_status.running && disk_usage_status.mount_point)
    {
        if (!compact_header)
        {
            ImGui::SameLine();
        }
        if (disk_usage_status.progress.phase == DiskUsageProgressPhase::analyzing &&
            disk_usage_status.progress.total_entries > 0)
        {
            double const ratio = static_cast<double>(disk_usage_status.progress.processed_entries) /
                                 static_cast<double>(disk_usage_status.progress.total_entries);
            int const percent = static_cast<int>(std::lround(std::clamp(ratio, 0.0, 1.0) * 100.0));
            ImGui::TextDisabled("analysis: %d%% %s", percent, disk_usage_status.mount_point->c_str());
        }
        else if (disk_usage_status.progress.phase == DiskUsageProgressPhase::finalizing)
        {
            ImGui::TextDisabled("analysis: finalizing %s", disk_usage_status.mount_point->c_str());
        }
        else
        {
            ImGui::TextDisabled("analysis: indexing %s", disk_usage_status.mount_point->c_str());
        }
    }

    int const metric_columns = content_width >= 1100.0F ? 5 : (content_width >= 720.0F ? 3 : 1);
    if (ImGui::BeginTable("metrics-grid", metric_columns, ImGuiTableFlags_SizingStretchSame))
    {
        ImGui::TableNextColumn();
        text_metric("CPU", std::to_string(static_cast<int>(std::round(total_cpu(perf)))) + "%");
        ImGui::TableNextColumn();
        text_metric("RAM", format_bytes(used) + " / " + format_bytes(perf.memory.total_bytes));
        ImGui::TableNextColumn();
        text_metric("Processes", std::to_string(snapshot_.processes.size()));
        ImGui::TableNextColumn();
        text_metric("Connections", std::to_string(snapshot_.connections.size()));
        ImGui::TableNextColumn();
        text_metric("GPUs/Sensors", std::to_string(perf.gpus.size()) + " / " + std::to_string(perf.sensors.size()));
        ImGui::EndTable();
    }

    if (!last_action_.message.empty())
    {
        ImGui::Separator();
        ImGui::TextColored(ui::status_color(last_action_.ok), "%s", last_action_.message.c_str());
    }
    if (!last_service_action_.message.empty())
    {
        ImGui::Separator();
        ImGui::TextColored(ui::status_color(last_service_action_.ok), "%s", last_service_action_.message.c_str());
    }
    if (!last_service_override_.message.empty())
    {
        ImGui::Separator();
        ImGui::TextColored(ui::status_color(last_service_override_.ok), "%s", last_service_override_.message.c_str());
    }
    if (!last_startup_action_.message.empty())
    {
        ImGui::Separator();
        ImGui::TextColored(ui::status_color(last_startup_action_.ok), "%s", last_startup_action_.message.c_str());
    }
    if (!last_disk_action_.message.empty())
    {
        ImGui::Separator();
        ImGui::TextColored(ui::status_color(last_disk_action_.ok), "%s", last_disk_action_.message.c_str());
    }
}

void GuiState::draw_process_metric_cells(ProcessRow const& row, uint64_t rss_override)
{
    ImGui::TableSetColumnIndex(2);
    ImGui::TextUnformatted(row.info.user.c_str());
    ImGui::TableSetColumnIndex(3);
    ImGui::TextUnformatted(row.info.state.c_str());
    ImGui::TableSetColumnIndex(4);
    ImGui::Text("%.1f", row.metrics.cpu_percent);
    ImGui::TableSetColumnIndex(5);
    uint64_t const rss = (rss_override > 0) ? rss_override : row.metrics.rss_bytes;
    ImGui::TextUnformatted(format_bytes(rss).c_str());
    ImGui::TableSetColumnIndex(6);
    ImGui::TextUnformatted(format_bytes(row.metrics.read_bytes_per_sec).c_str());
    ImGui::TableSetColumnIndex(7);
    ImGui::TextUnformatted(format_bytes(row.metrics.write_bytes_per_sec).c_str());
    ImGui::TableSetColumnIndex(8);
    ImGui::TextUnformatted(format_bytes(row.metrics.rx_bytes_per_sec).c_str());
    ImGui::TableSetColumnIndex(9);
    ImGui::TextUnformatted(format_bytes(row.metrics.tx_bytes_per_sec).c_str());
    ImGui::TableSetColumnIndex(10);
    ImGui::Text("%lu", static_cast<unsigned long>(row.info.fd_count));
}

void GuiState::draw_process_tree_node(ProcessRow const* row,
                                      std::unordered_map<Pid, std::vector<ProcessRow const*>> const& children,
                                      std::unordered_set<Pid> const& visible_pids,
                                      std::unordered_set<Pid>& recursion_guard,
                                      std::unordered_map<Pid, uint64_t> const& tree_rss)
{
    if (row == nullptr || !visible_pids.contains(row->info.pid) || recursion_guard.contains(row->info.pid))
    {
        return;
    }

    auto const child_it = children.find(row->info.pid);
    bool const has_visible_children =
            child_it != children.end() &&
            std::any_of(child_it->second.begin(), child_it->second.end(), [&](ProcessRow const* child) {
                return child->info.pid != row->info.pid && visible_pids.contains(child->info.pid);
            });
    bool const selected = selected_pid_ == row->info.pid;
    ImGuiTreeNodeFlags flags =
            ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAllColumns | ImGuiTreeNodeFlags_DefaultOpen;
    if (!has_visible_children)
    {
        flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
    }
    if (selected)
    {
        flags |= ImGuiTreeNodeFlags_Selected;
    }

    recursion_guard.insert(row->info.pid);
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::Text("%d", row->info.pid);
    ImGui::TableSetColumnIndex(1);
    ImGui::PushID(row->info.pid);
    bool const open = ImGui::TreeNodeEx("##process-tree-node", flags, "%s", row->info.name.c_str());
    if (ImGui::IsItemClicked())
    {
        selected_pid_ = row->info.pid;
    }
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
    {
        open_process_properties(row->info.pid);
    }
    auto const rss_it = tree_rss.find(row->info.pid);
    uint64_t const display_rss = (rss_it != tree_rss.end()) ? rss_it->second : row->metrics.rss_bytes;
    draw_process_metric_cells(*row, display_rss);

    if (open && has_visible_children && child_it != children.end())
    {
        for (auto const* child : child_it->second)
        {
            if (child->info.pid != row->info.pid)
            {
                draw_process_tree_node(child, children, visible_pids, recursion_guard, tree_rss);
            }
        }
        ImGui::TreePop();
    }
    ImGui::PopID();
    recursion_guard.erase(row->info.pid);
}

void GuiState::draw_process_list(std::vector<ProcessRow const*> const& matching_rows, ImVec2 size)
{
    constexpr ImGuiTableFlags flags = ImGuiTableFlags_Resizable | ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter |
                                      ImGuiTableFlags_BordersV | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX |
                                      ImGuiTableFlags_Sortable | ImGuiTableFlags_Reorderable |
                                      ImGuiTableFlags_SizingFixedFit;
    if (!ImGui::BeginTable("process-table-v2", 11, flags, size))
    {
        return;
    }

    ImGui::TableSetupColumn("PID", ImGuiTableColumnFlags_WidthFixed, 72.0F);
    ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthFixed, process_name_column_width(matching_rows));
    ImGui::TableSetupColumn("User", ImGuiTableColumnFlags_WidthFixed, 100.0F);
    ImGui::TableSetupColumn("State", ImGuiTableColumnFlags_WidthFixed, 54.0F);
    ImGui::TableSetupColumn("CPU", ImGuiTableColumnFlags_WidthFixed, 64.0F);
    ImGui::TableSetupColumn("Memory", ImGuiTableColumnFlags_WidthFixed, 100.0F);
    ImGui::TableSetupColumn("Read/s", ImGuiTableColumnFlags_WidthFixed, 92.0F);
    ImGui::TableSetupColumn("Write/s", ImGuiTableColumnFlags_WidthFixed, 92.0F);
    ImGui::TableSetupColumn("Net RX/s", ImGuiTableColumnFlags_WidthFixed, 92.0F);
    ImGui::TableSetupColumn("Net TX/s", ImGuiTableColumnFlags_WidthFixed, 92.0F);
    ImGui::TableSetupColumn("FDs", ImGuiTableColumnFlags_WidthFixed, 60.0F);
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableHeadersRow();
    ImGui::TableSetColumnIndex(6);
    table_header_tooltip("Per-process disk read rate. With disk_io eBPF loaded, "
                         "this is block-device I/O; tmpfs and cache-only activity "
                         "may stay at 0 B.");
    ImGui::TableSetColumnIndex(7);
    table_header_tooltip("Per-process disk write rate. With disk_io eBPF loaded, "
                         "write to a real filesystem and keep the process alive "
                         "until the next refresh to see movement.");
    ImGui::TableSetColumnIndex(8);
    table_header_tooltip("Per-process network receive rate from the net_io eBPF "
                         "collector when loaded.");
    ImGui::TableSetColumnIndex(9);
    table_header_tooltip("Per-process network transmit rate from the net_io eBPF "
                         "collector when loaded.");

    ImGuiTableSortSpecs* sort_specs = ImGui::TableGetSortSpecs();
    auto sort_process_rows = [sort_specs](std::vector<ProcessRow const*>& rows) {
        if (sort_specs != nullptr && sort_specs->SpecsCount > 0)
        {
            std::stable_sort(rows.begin(), rows.end(), [sort_specs](ProcessRow const* lhs, ProcessRow const* rhs) {
                return compare_process_rows(lhs, rhs, sort_specs) < 0;
            });
        }
        else
        {
            std::stable_sort(rows.begin(), rows.end(), [](ProcessRow const* lhs, ProcessRow const* rhs) {
                return lhs->info.pid < rhs->info.pid;
            });
        }
    };

    if (process_view_mode_ == ProcessViewMode::table)
    {
        auto visible_rows = matching_rows;
        sort_process_rows(visible_rows);

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(visible_rows.size()));
        while (clipper.Step())
        {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
            {
                auto const& row = *visible_rows[static_cast<std::size_t>(i)];
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                bool const selected = selected_pid_ == row.info.pid;
                if (ImGui::Selectable(
                            std::to_string(row.info.pid).c_str(), selected, ImGuiSelectableFlags_SpanAllColumns))
                {
                    selected_pid_ = row.info.pid;
                }
                if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                {
                    open_process_properties(row.info.pid);
                }
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(row.info.name.c_str());
                draw_process_metric_cells(row);
            }
        }
        ImGui::EndTable();
        return;
    }

    std::unordered_map<Pid, ProcessRow const*> by_pid;
    std::unordered_map<Pid, std::vector<ProcessRow const*>> children;
    by_pid.reserve(snapshot_.processes.size());
    children.reserve(snapshot_.processes.size());
    for (auto const& row : snapshot_.processes)
    {
        by_pid[row.info.pid] = &row;
        children[row.info.ppid].push_back(&row);
    }

    std::unordered_set<Pid> visible_pids;
    visible_pids.reserve(snapshot_.processes.size());
    if (process_filter_.empty())
    {
        for (auto const& row : snapshot_.processes)
        {
            visible_pids.insert(row.info.pid);
        }
    }
    else
    {
        for (auto const* row : matching_rows)
        {
            ProcessRow const* cursor = row;
            std::unordered_set<Pid> guard;
            while (cursor != nullptr && !guard.contains(cursor->info.pid))
            {
                visible_pids.insert(cursor->info.pid);
                guard.insert(cursor->info.pid);
                auto const parent = by_pid.find(cursor->info.ppid);
                cursor = parent == by_pid.end() ? nullptr : parent->second;
            }
        }
    }

    for (auto& [_, rows] : children)
    {
        sort_process_rows(rows);
    }

    std::vector<ProcessRow const*> roots;
    roots.reserve(visible_pids.size());
    for (auto const& row : snapshot_.processes)
    {
        if (!visible_pids.contains(row.info.pid))
        {
            continue;
        }
        bool const parent_visible = visible_pids.contains(row.info.ppid);
        if (row.info.ppid == row.info.pid || !parent_visible)
        {
            roots.push_back(&row);
        }
    }
    sort_process_rows(roots);
    std::unordered_map<Pid, uint64_t> tree_rss;
    tree_rss.reserve(snapshot_.processes.size());
    std::unordered_set<Pid> computing;
    std::function<uint64_t(Pid)> compute_subtree;
    compute_subtree = [&](Pid pid) -> uint64_t {
        if (!computing.insert(pid).second) return 0;
        auto it = by_pid.find(pid);
        if (it == by_pid.end()) { computing.erase(pid); return 0; }
        uint64_t total = it->second->metrics.rss_bytes;
        auto const child_it = children.find(pid);
        if (child_it != children.end()) {
            for (auto const* child : child_it->second) {
                if (child->info.pid != pid) {
                    total += compute_subtree(child->info.pid);
                }
            }
        }
        tree_rss[pid] = total;
        computing.erase(pid);
        return total;
    };
    for (auto const* root : roots) {
        compute_subtree(root->info.pid);
    }

    std::unordered_set<Pid> recursion_guard;
    for (auto const* root : roots)
    {
        draw_process_tree_node(root, children, visible_pids, recursion_guard, tree_rss);
    }
    ImGui::EndTable();
}

void GuiState::draw_selected_process_panel(ImVec2 size)
{
    if (!ui::begin_panel("selected-process-panel", size))
    {
        ui::end_panel();
        return;
    }

    ImGui::SeparatorText("Selected process");
    auto const* selected = selected_process();
    if (selected == nullptr)
    {
        ImGui::TextDisabled("Select a process to inspect and control it.");
        ui::end_panel();
        return;
    }

    ImGui::Text("%s", selected->info.name.c_str());
    ImGui::SameLine();
    ImGui::TextDisabled("PID %d", selected->info.pid);

    if (ImGui::Button("Properties"))
    {
        open_process_properties(selected->info.pid);
    }
    ImGui::SameLine();
    if (ImGui::Button("Priority"))
    {
        open_priority_modal();
    }
    ImGui::SameLine();
    if (ImGui::Button("Affinity"))
    {
        open_affinity_modal();
    }
    ImGui::SameLine();
    auto const pid_text = std::to_string(selected->info.pid);
    if (ImGui::Button("Copy PID"))
    {
        ImGui::SetClipboardText(pid_text.c_str());
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(selected->info.command.empty());
    if (ImGui::Button("Copy Command"))
    {
        ImGui::SetClipboardText(selected->info.command.c_str());
    }
    ImGui::EndDisabled();

    ImGui::SeparatorText("Actions");
    if (ImGui::BeginTable("selected-process-actions", 4, ImGuiTableFlags_SizingStretchSame))
    {
        ImGui::TableNextColumn();
        if (ui::button("Terminate", ui::Tone::warning, ImVec2(-1.0F, 0.0F)))
        {
            request_action(ProcessAction::terminate);
        }
        ImGui::TableNextColumn();
        if (ui::button("Kill", ui::Tone::danger, ImVec2(-1.0F, 0.0F)))
        {
            request_action(ProcessAction::kill);
        }
        ImGui::TableNextColumn();
        if (ImGui::Button("Suspend", ImVec2(-1.0F, 0.0F)))
        {
            request_action(ProcessAction::stop);
        }
        ImGui::TableNextColumn();
        if (ui::button("Resume", ui::Tone::success, ImVec2(-1.0F, 0.0F)))
        {
            request_action(ProcessAction::resume);
        }
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        if (ui::button("Term Tree", ui::Tone::warning, ImVec2(-1.0F, 0.0F)))
        {
            request_action(ProcessAction::terminate_tree);
        }
        ImGui::TableNextColumn();
        if (ui::button("Kill Tree", ui::Tone::danger, ImVec2(-1.0F, 0.0F)))
        {
            request_action(ProcessAction::kill_tree);
        }
        ImGui::TableNextColumn();
        if (ui::button("Term Group", ui::Tone::warning, ImVec2(-1.0F, 0.0F)))
        {
            request_action(ProcessAction::terminate_group);
        }
        ImGui::TableNextColumn();
        if (ui::button("Kill Group", ui::Tone::danger, ImVec2(-1.0F, 0.0F)))
        {
            request_action(ProcessAction::kill_group);
        }
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        if (ImGui::Button("Freeze", ImVec2(-1.0F, 0.0F)))
        {
            request_action(ProcessAction::freeze_cgroup);
        }
        ImGui::TableNextColumn();
        if (ImGui::Button("Thaw", ImVec2(-1.0F, 0.0F)))
        {
            request_action(ProcessAction::thaw_cgroup);
        }
        ImGui::EndTable();
    }

    if (ImGui::BeginTable("selected-process-summary", 2, ImGuiTableFlags_SizingStretchProp))
    {
        ImGui::TableNextColumn();
        text_metric("PPID", std::to_string(selected->info.ppid));
        ImGui::TableNextColumn();
        text_metric("User", selected->info.user);
        ImGui::TableNextColumn();
        text_metric("State", selected->info.state);
        ImGui::TableNextColumn();
        text_metric("Threads", std::to_string(selected->info.thread_count));
        ImGui::TableNextColumn();
        text_metric("Nice", std::to_string(selected->info.nice));
        ImGui::TableNextColumn();
        text_metric("Last CPU", std::to_string(selected->info.last_cpu));
        ImGui::TableNextColumn();
        text_metric("RSS", format_bytes(selected->metrics.rss_bytes));
        ImGui::TableNextColumn();
        text_metric("VMS", format_bytes(selected->metrics.vms_bytes));
        ImGui::TableNextColumn();
        text_metric("Read/s", format_rate(static_cast<double>(selected->metrics.read_bytes_per_sec)));
        ImGui::TableNextColumn();
        text_metric("Write/s", format_rate(static_cast<double>(selected->metrics.write_bytes_per_sec)));
        ImGui::TableNextColumn();
        text_metric("Net RX/s", format_rate(static_cast<double>(selected->metrics.rx_bytes_per_sec)));
        ImGui::TableNextColumn();
        text_metric("Net TX/s", format_rate(static_cast<double>(selected->metrics.tx_bytes_per_sec)));
        ImGui::EndTable();
    }

    ImGui::TextColored(
            severity_color(selected->metrics.severity_score), "Severity %.2f", selected->metrics.severity_score);
    bool const disk_bpf = bpf_collector_loaded(snapshot_.bpf, "disk_io");
    bool const net_bpf = bpf_collector_loaded(snapshot_.bpf, "net_io");
    ImGui::TextDisabled("I/O source: disk %s, network %s",
                        disk_bpf ? "eBPF block layer" : "/proc fallback",
                        net_bpf ? "eBPF socket probes" : "unavailable");
    if (disk_bpf)
    {
        ImGui::SameLine();
        help_marker("Read/s and Write/s are block-device I/O observed by eBPF. "
                    "tmpfs, page-cache-only writes, and very short commands may "
                    "show 0 B; write to a real filesystem and keep the process "
                    "alive long enough for a refresh.");
    }
    ImGui::TextWrapped("Executable: %s", selected->info.exe_path.c_str());
    ImGui::TextWrapped("CWD: %s", selected->info.cwd.c_str());
    ImGui::TextWrapped("Command: %s", selected->info.command.c_str());
    ui::end_panel();
}

void GuiState::draw_processes()
{
    ImGui::SetNextItemWidth(320.0F);
    ImGui::InputTextWithHint("##process-filter", "Filter processes", &process_filter_);
    ImGui::SameLine();
    if (ImGui::Button("Clear"))
    {
        process_filter_.clear();
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("Table", process_view_mode_ == ProcessViewMode::table))
    {
        process_view_mode_ = ProcessViewMode::table;
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("Tree", process_view_mode_ == ProcessViewMode::tree))
    {
        process_view_mode_ = ProcessViewMode::tree;
    }

    auto const show_kernel = config_store_.load().show_kernel_processes;
    std::vector<ProcessRow const*> matching_rows;
    matching_rows.reserve(snapshot_.processes.size());
    for (auto const& row : snapshot_.processes)
    {
        if (!show_kernel && row.info.is_kernel_thread)
        {
            continue;
        }
        if (process_matches_filter(row, process_filter_))
        {
            matching_rows.push_back(&row);
        }
    }

    bool const has_selection = selected_process() != nullptr;
    ImGui::BeginDisabled(!has_selection);
    if (ImGui::Button("Properties"))
    {
        open_process_properties(selected_pid_);
    }
    ImGui::SameLine();
    if (ImGui::Button("Priority"))
    {
        open_priority_modal();
    }
    ImGui::SameLine();
    if (ImGui::Button("Affinity"))
    {
        open_affinity_modal();
    }
    ImGui::SameLine();
    if (ui::button("Terminate", ui::Tone::warning))
    {
        request_action(ProcessAction::terminate);
    }
    ImGui::SameLine();
    if (ui::button("Kill", ui::Tone::danger))
    {
        request_action(ProcessAction::kill);
    }
    ImGui::SameLine();
    if (ImGui::Button("Suspend"))
    {
        request_action(ProcessAction::stop);
    }
    ImGui::SameLine();
    if (ui::button("Resume", ui::Tone::success))
    {
        request_action(ProcessAction::resume);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::TextDisabled("Showing %zu of %zu processes", matching_rows.size(), snapshot_.processes.size());
    if (snapshot_.pid_info_failures > 0)
    {
        ImGui::SameLine();
        ImGui::TextColored(ui::status_color(false), "%llu PID read failures",
                           static_cast<unsigned long long>(snapshot_.pid_info_failures));
        if (ImGui::IsItemHovered())
        {
            ImGui::BeginTooltip();
            ImGui::Text("Some processes may be missing because proc_pidinfo() "
                        "returned incomplete data. Refresh to retry.");
            ImGui::EndTooltip();
        }
    }
    ImGui::SameLine();
    ImGui::TextDisabled("eBPF: disk %s, net %s",
                        bpf_collector_loaded(snapshot_.bpf, "disk_io") ? "on" : "off",
                        bpf_collector_loaded(snapshot_.bpf, "net_io") ? "on" : "off");
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
    {
        ImGui::BeginTooltip();
        for (auto const& collector : snapshot_.bpf.collectors)
        {
            ImGui::TextUnformatted(collector.c_str());
        }
        ImGui::Separator();
        ImGui::TextWrapped("%s", snapshot_.bpf.status.c_str());
        ImGui::EndTooltip();
    }

    float const width = ImGui::GetContentRegionAvail().x;
    float const height = ImGui::GetContentRegionAvail().y;
    bool const side_by_side = width >= 1180.0F && height >= 420.0F;
    if (side_by_side)
    {
        if (ImGui::BeginTable("process-workspace", 2, ImGuiTableFlags_SizingStretchProp, ImVec2(0.0F, 0.0F)))
        {
            ImGui::TableSetupColumn("List", ImGuiTableColumnFlags_WidthStretch, 0.68F);
            ImGui::TableSetupColumn("Details", ImGuiTableColumnFlags_WidthStretch, 0.32F);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            draw_process_list(matching_rows, ImVec2(0.0F, 0.0F));
            ImGui::TableSetColumnIndex(1);
            draw_selected_process_panel(ImVec2(0.0F, 0.0F));
            ImGui::EndTable();
        }
    }
    else
    {
        float const panel_height = std::clamp(height * 0.34F, 160.0F, 280.0F);
        float const list_height = std::max(220.0F, height - panel_height - ImGui::GetStyle().ItemSpacing.y);
        draw_process_list(matching_rows, ImVec2(0.0F, list_height));
        draw_selected_process_panel(ImVec2(0.0F, panel_height));
    }
}

void GuiState::draw_performance()
{
    auto const& performance = snapshot_.performance;
    auto const& memory = performance.memory;
    uint64_t const memory_used =
            memory.total_bytes > memory.available_bytes ? memory.total_bytes - memory.available_bytes : 0;
    uint64_t const swap_used =
            memory.swap_total_bytes > memory.swap_free_bytes ? memory.swap_total_bytes - memory.swap_free_bytes : 0;
    float const width = ImGui::GetContentRegionAvail().x;
    int const summary_columns = width >= 1200.0F ? 6 : (width >= 760.0F ? 3 : 1);

    if (ImGui::BeginTable("perf-summary", summary_columns, ImGuiTableFlags_SizingStretchSame))
    {
        ImGui::TableNextColumn();
        text_metric("CPU", std::to_string(static_cast<int>(std::round(total_cpu(performance)))) + "%");
        ImGui::TableNextColumn();
        text_metric("RAM", format_bytes(memory_used) + " / " + format_bytes(memory.total_bytes));
        ImGui::TableNextColumn();
        text_metric("Load", std::to_string(performance.load1));
        ImGui::TableNextColumn();
        text_metric("Disk R/W", format_rate(current_disk_read_bps_) + " / " + format_rate(current_disk_write_bps_));
        ImGui::TableNextColumn();
        text_metric("Net R/T", format_rate(current_net_rx_bps_) + " / " + format_rate(current_net_tx_bps_));
        ImGui::TableNextColumn();
        text_metric("GPU/Sensors",
                    std::to_string(performance.gpus.size()) + " / " + std::to_string(performance.sensors.size()));
        ImGui::EndTable();
    }

    ImGui::Separator();
    if (!ImGui::BeginTabBar("performance-tabs", ImGuiTabBarFlags_Reorderable | ImGuiTabBarFlags_FittingPolicyScroll))
    {
        return;
    }

    if (ImGui::BeginTabItem("Overview"))
    {
        auto const relative_x = relative_time_axis(history_time_seconds_);
        float const plot_height = std::max(180.0F, ImGui::GetContentRegionAvail().y * 0.42F);
        if (ImPlot::BeginPlot(
                    "CPU and memory", ImVec2(-1.0F, plot_height), ImPlotFlags_NoMouseText | ImPlotFlags_NoTitle))
        {
            ImPlot::SetupAxes("last 4 minutes", "percent", 0, ImPlotAxisFlags_AutoFit);
            ImPlot::SetupAxisLimits(ImAxis_X1, -kPerformanceHistoryWindowSeconds, 0.0, ImGuiCond_Always);
            ImPlot::SetupAxisLimits(ImAxis_Y1, 0.0, 100.0, ImGuiCond_Always);
            ImPlot::SetupAxisFormat(ImAxis_X1, format_relative_time_axis);
            if (!relative_x.empty())
            {
                ImPlot::PlotLine("CPU %", relative_x.data(), cpu_history_.data(), static_cast<int>(relative_x.size()));
                ImPlot::PlotLine("RAM %", relative_x.data(), mem_history_.data(), static_cast<int>(relative_x.size()));
                draw_percent_plot_tooltip(relative_x, cpu_history_, mem_history_);
            }
            ImPlot::EndPlot();
        }

        if (ImPlot::BeginPlot("I/O rates", ImVec2(-1.0F, plot_height), ImPlotFlags_NoMouseText | ImPlotFlags_NoTitle))
        {
            ImPlot::SetupAxes("last 4 minutes", "MiB/s", 0, ImPlotAxisFlags_AutoFit);
            ImPlot::SetupAxisLimits(ImAxis_X1, -kPerformanceHistoryWindowSeconds, 0.0, ImGuiCond_Always);
            ImPlot::SetupAxisFormat(ImAxis_X1, format_relative_time_axis);
            constexpr double mib = 1024.0 * 1024.0;
            plot_scaled_line("Disk read", relative_x, disk_read_history_, mib);
            plot_scaled_line("Disk write", relative_x, disk_write_history_, mib);
            plot_scaled_line("Net RX", relative_x, net_rx_history_, mib);
            plot_scaled_line("Net TX", relative_x, net_tx_history_, mib);
            draw_io_plot_tooltip(relative_x, disk_read_history_, disk_write_history_, net_rx_history_, net_tx_history_);
            ImPlot::EndPlot();
        }
        ImGui::EndTabItem();
    }

    if (ImGui::BeginTabItem("CPU"))
    {
        if (ImGui::BeginTable("cpu-table",
                              3,
                              ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_Resizable |
                                      ImGuiTableFlags_ScrollY,
                              ImVec2(0.0F, 0.0F)))
        {
            ImGui::TableSetupColumn("CPU", ImGuiTableColumnFlags_WidthFixed, 100.0F);
            ImGui::TableSetupColumn("Usage", ImGuiTableColumnFlags_WidthFixed, 110.0F);
            ImGui::TableSetupColumn("Bar");
            ImGui::TableHeadersRow();
            for (auto const& cpu : performance.cpus)
            {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(cpu.id.c_str());
                ImGui::TableSetColumnIndex(1);
                ImGui::Text("%.1f%%", cpu.usage_percent);
                ImGui::TableSetColumnIndex(2);
                ImGui::ProgressBar(static_cast<float>(std::clamp(cpu.usage_percent / 100.0, 0.0, 1.0)),
                                   ImVec2(-1.0F, 0.0F));
            }
            ImGui::EndTable();
        }
        ImGui::EndTabItem();
    }

    if (ImGui::BeginTabItem("Memory"))
    {
        float const memory_ratio = memory.total_bytes == 0
                                           ? 0.0F
                                           : static_cast<float>(static_cast<double>(memory_used) /
                                                                static_cast<double>(memory.total_bytes));
        float const swap_ratio = memory.swap_total_bytes == 0
                                         ? 0.0F
                                         : static_cast<float>(static_cast<double>(swap_used) /
                                                              static_cast<double>(memory.swap_total_bytes));
        ImGui::Text("Memory");
        ImGui::ProgressBar(memory_ratio,
                           ImVec2(-1.0F, 0.0F),
                           (format_bytes(memory_used) + " / " + format_bytes(memory.total_bytes)).c_str());
        ImGui::Text("Swap");
        ImGui::ProgressBar(swap_ratio,
                           ImVec2(-1.0F, 0.0F),
                           (format_bytes(swap_used) + " / " + format_bytes(memory.swap_total_bytes)).c_str());
        ImGui::SeparatorText("Breakdown");
        ImGui::Text("Available: %s", format_bytes(memory.available_bytes).c_str());
        ImGui::Text("Free: %s", format_bytes(memory.free_bytes).c_str());
        ImGui::Text("Buffers: %s", format_bytes(memory.buffers_bytes).c_str());
        ImGui::Text("Cached: %s", format_bytes(memory.cached_bytes).c_str());
        ImGui::SeparatorText("Pressure");
        ImGui::Text("PSI some avg10: %.2f", memory.pressure_some_avg10);
        ImGui::Text("PSI full avg10: %.2f", memory.pressure_full_avg10);
        ImGui::EndTabItem();
    }

    if (ImGui::BeginTabItem("Disks"))
    {
        text_metric("Aggregate read", format_rate(current_disk_read_bps_));
        ImGui::SameLine();
        text_metric("Aggregate write", format_rate(current_disk_write_bps_));
        if (ImGui::BeginTable("disk-table",
                              6,
                              ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_Resizable |
                                      ImGuiTableFlags_ScrollY,
                              ImVec2(0.0F, 0.0F)))
        {
            ImGui::TableSetupColumn("Device");
            ImGui::TableSetupColumn("Reads");
            ImGui::TableSetupColumn("Writes");
            ImGui::TableSetupColumn("Read bytes");
            ImGui::TableSetupColumn("Written bytes");
            ImGui::TableSetupColumn("I/O ms");
            ImGui::TableHeadersRow();
            for (auto const& disk : performance.disks)
            {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(disk.name.c_str());
                ImGui::TableSetColumnIndex(1);
                ImGui::Text("%lu", static_cast<unsigned long>(disk.reads_completed));
                ImGui::TableSetColumnIndex(2);
                ImGui::Text("%lu", static_cast<unsigned long>(disk.writes_completed));
                ImGui::TableSetColumnIndex(3);
                ImGui::TextUnformatted(format_bytes(disk.sectors_read * 512ULL).c_str());
                ImGui::TableSetColumnIndex(4);
                ImGui::TextUnformatted(format_bytes(disk.sectors_written * 512ULL).c_str());
                ImGui::TableSetColumnIndex(5);
                ImGui::Text("%lu", static_cast<unsigned long>(disk.io_ms));
            }
            ImGui::EndTable();
        }
        ImGui::EndTabItem();
    }

    if (ImGui::BeginTabItem("Network"))
    {
        text_metric("Aggregate RX", format_rate(current_net_rx_bps_));
        ImGui::SameLine();
        text_metric("Aggregate TX", format_rate(current_net_tx_bps_));
        if (ImGui::BeginTable("network-table",
                              6,
                              ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_Resizable |
                                      ImGuiTableFlags_ScrollY,
                              ImVec2(0.0F, 0.0F)))
        {
            ImGui::TableSetupColumn("Interface");
            ImGui::TableSetupColumn("State");
            ImGui::TableSetupColumn("RX bytes");
            ImGui::TableSetupColumn("TX bytes");
            ImGui::TableSetupColumn("RX packets");
            ImGui::TableSetupColumn("TX packets");
            ImGui::TableHeadersRow();
            for (auto const& network : performance.networks)
            {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(network.name.c_str());
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(network.up ? "up" : "down");
                ImGui::TableSetColumnIndex(2);
                ImGui::TextUnformatted(format_bytes(network.rx_bytes).c_str());
                ImGui::TableSetColumnIndex(3);
                ImGui::TextUnformatted(format_bytes(network.tx_bytes).c_str());
                ImGui::TableSetColumnIndex(4);
                ImGui::Text("%lu", static_cast<unsigned long>(network.rx_packets));
                ImGui::TableSetColumnIndex(5);
                ImGui::Text("%lu", static_cast<unsigned long>(network.tx_packets));
            }
            ImGui::EndTable();
        }
        ImGui::EndTabItem();
    }

    if (ImGui::BeginTabItem("GPUs"))
    {
        if (ImGui::BeginTable("gpu-table",
                              6,
                              ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_Resizable |
                                      ImGuiTableFlags_ScrollY,
                              ImVec2(0.0F, 0.0F)))
        {
            ImGui::TableSetupColumn("Card");
            ImGui::TableSetupColumn("Vendor");
            ImGui::TableSetupColumn("Device");
            ImGui::TableSetupColumn("Driver");
            ImGui::TableSetupColumn("VRAM");
            ImGui::TableSetupColumn("Bar");
            ImGui::TableHeadersRow();
            for (auto const& gpu : performance.gpus)
            {
                float const vram_ratio = gpu.vram_total_bytes == 0
                                                 ? 0.0F
                                                 : static_cast<float>(static_cast<double>(gpu.vram_used_bytes) /
                                                                      static_cast<double>(gpu.vram_total_bytes));
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(gpu.card.c_str());
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(gpu.vendor.c_str());
                ImGui::TableSetColumnIndex(2);
                ImGui::TextUnformatted(gpu.device.c_str());
                ImGui::TableSetColumnIndex(3);
                ImGui::TextUnformatted(gpu.driver.c_str());
                ImGui::TableSetColumnIndex(4);
                ImGui::Text("%s / %s",
                            format_bytes(gpu.vram_used_bytes).c_str(),
                            format_bytes(gpu.vram_total_bytes).c_str());
                ImGui::TableSetColumnIndex(5);
                ImGui::ProgressBar(vram_ratio, ImVec2(-1.0F, 0.0F));
            }
            ImGui::EndTable();
        }
        ImGui::EndTabItem();
    }

    if (ImGui::BeginTabItem("Sensors"))
    {
        if (ImGui::BeginTable("sensor-table",
                              4,
                              ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_Resizable |
                                      ImGuiTableFlags_ScrollY,
                              ImVec2(0.0F, 0.0F)))
        {
            ImGui::TableSetupColumn("Chip");
            ImGui::TableSetupColumn("Label");
            ImGui::TableSetupColumn("Value");
            ImGui::TableSetupColumn("Unit");
            ImGui::TableHeadersRow();
            for (auto const& sensor : performance.sensors)
            {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(sensor.chip.c_str());
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(sensor.label.c_str());
                ImGui::TableSetColumnIndex(2);
                if (sensor.unit == "C" && sensor.value >= 80.0)
                {
                    ImGui::TextColored(ui::status_color(false), "%.1f", sensor.value);
                }
                else
                {
                    ImGui::Text("%.1f", sensor.value);
                }
                ImGui::TableSetColumnIndex(3);
                ImGui::TextUnformatted(sensor.unit.c_str());
            }
            ImGui::EndTable();
        }
        ImGui::EndTabItem();
    }

    ImGui::EndTabBar();
}
