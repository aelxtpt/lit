// Included by GuiApp.cpp; keep GuiState section methods grouped by UI area.
void GuiState::draw_disk_list(std::vector<DiskSample const*>& visible_disks, ImVec2 size)
{
    constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_BordersV |
                                      ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Sortable |
                                      ImGuiTableFlags_Reorderable;
    if (!ImGui::BeginTable("disk-devices-table", 11, flags, size))
    {
        return;
    }
    ImGui::TableSetupColumn("Device", ImGuiTableColumnFlags_WidthFixed, 110.0F);
    ImGui::TableSetupColumn("Kind", ImGuiTableColumnFlags_WidthFixed, 90.0F);
    ImGui::TableSetupColumn("Size", ImGuiTableColumnFlags_WidthFixed, 95.0F);
    ImGui::TableSetupColumn("Read/s", ImGuiTableColumnFlags_WidthFixed, 105.0F);
    ImGui::TableSetupColumn("Write/s", ImGuiTableColumnFlags_WidthFixed, 105.0F);
    ImGui::TableSetupColumn("IOPS", ImGuiTableColumnFlags_WidthFixed, 80.0F);
    ImGui::TableSetupColumn("Busy", ImGuiTableColumnFlags_WidthFixed, 80.0F);
    ImGui::TableSetupColumn("Await", ImGuiTableColumnFlags_WidthFixed, 80.0F);
    ImGui::TableSetupColumn("Queue", ImGuiTableColumnFlags_WidthFixed, 75.0F);
    ImGui::TableSetupColumn("In flight", ImGuiTableColumnFlags_WidthFixed, 75.0F);
    ImGui::TableSetupColumn("Scheduler", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableHeadersRow();

    if (ImGuiTableSortSpecs* sort_specs = ImGui::TableGetSortSpecs())
    {
        if (sort_specs->SpecsCount > 0)
        {
            std::stable_sort(visible_disks.begin(),
                             visible_disks.end(),
                             [sort_specs](DiskSample const* lhs, DiskSample const* rhs) {
                                 return compare_disk_rows(lhs, rhs, sort_specs) < 0;
                             });
        }
    }

    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(visible_disks.size()));
    while (clipper.Step())
    {
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
        {
            auto const& disk = *visible_disks[static_cast<std::size_t>(i)];
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::PushID(disk.name.c_str());
            bool const selected = selected_disk_ == disk.name;
            if (ImGui::Selectable(disk.name.c_str(), selected, ImGuiSelectableFlags_SpanAllColumns))
            {
                selected_disk_ = disk.name;
            }
            ImGui::PopID();
            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(disk_kind_text(disk).c_str());
            ImGui::TableSetColumnIndex(2);
            ImGui::TextUnformatted(format_bytes(disk.size_bytes).c_str());
            ImGui::TableSetColumnIndex(3);
            ImGui::TextUnformatted(format_rate_bytes(disk.read_bytes_per_sec).c_str());
            ImGui::TableSetColumnIndex(4);
            ImGui::TextUnformatted(format_rate_bytes(disk.write_bytes_per_sec).c_str());
            ImGui::TableSetColumnIndex(5);
            ImGui::Text("%.1f", disk_total_iops(disk));
            ImGui::TableSetColumnIndex(6);
            auto const busy_color = disk.utilization_percent >= 80.0
                                            ? ui::status_color(false)
                                            : ui::severity_color(disk.utilization_percent / 100.0);
            ImGui::TextColored(busy_color, "%.1f%%", disk.utilization_percent);
            ImGui::TableSetColumnIndex(7);
            ImGui::Text("%.1f ms", disk_await_ms(disk));
            ImGui::TableSetColumnIndex(8);
            ImGui::Text("%.2f", disk.avg_queue_depth);
            ImGui::TableSetColumnIndex(9);
            ImGui::Text("%lu", static_cast<unsigned long>(disk.in_flight));
            ImGui::TableSetColumnIndex(10);
            ImGui::TextUnformatted(disk.scheduler.empty() ? "-" : disk.scheduler.c_str());
            if (ImGui::IsItemHovered() && !disk.scheduler.empty())
            {
                ImGui::SetTooltip("%s", disk.scheduler.c_str());
            }
        }
    }
    ImGui::EndTable();
}

void GuiState::draw_mount_list(std::vector<MountSample const*>& visible_mounts, ImVec2 size)
{
    constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_BordersV |
                                      ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Sortable |
                                      ImGuiTableFlags_Reorderable;
    if (!ImGui::BeginTable("disk-mounts-table", 7, flags, size))
    {
        return;
    }
    ImGui::TableSetupColumn("Mount", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("Source", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("FS", ImGuiTableColumnFlags_WidthFixed, 100.0F);
    ImGui::TableSetupColumn("Used", ImGuiTableColumnFlags_WidthFixed, 150.0F);
    ImGui::TableSetupColumn("Used bytes", ImGuiTableColumnFlags_WidthFixed, 100.0F);
    ImGui::TableSetupColumn("Available", ImGuiTableColumnFlags_WidthFixed, 100.0F);
    ImGui::TableSetupColumn("Total", ImGuiTableColumnFlags_WidthFixed, 100.0F);
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableHeadersRow();

    if (ImGuiTableSortSpecs* sort_specs = ImGui::TableGetSortSpecs())
    {
        if (sort_specs->SpecsCount > 0)
        {
            std::stable_sort(visible_mounts.begin(),
                             visible_mounts.end(),
                             [sort_specs](MountSample const* lhs, MountSample const* rhs) {
                                 return compare_mount_rows(lhs, rhs, sort_specs) < 0;
                             });
        }
    }

    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(visible_mounts.size()));
    while (clipper.Step())
    {
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
        {
            auto const& mount = *visible_mounts[static_cast<std::size_t>(i)];
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::PushID(mount.mount_point.c_str());
            bool const selected = selected_mount_path_ == mount.mount_point;
            if (ImGui::Selectable(mount.mount_point.c_str(), selected, ImGuiSelectableFlags_SpanAllColumns))
            {
                selected_mount_path_ = mount.mount_point;
            }
            ImGui::PopID();
            if (ImGui::IsItemHovered())
            {
                ImGui::SetTooltip("%s", mount.options.c_str());
            }
            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(mount.source.c_str());
            ImGui::TableSetColumnIndex(2);
            ImGui::TextUnformatted(mount.filesystem.c_str());
            ImGui::TableSetColumnIndex(3);
            float const ratio = static_cast<float>(std::clamp(mount.used_percent / 100.0, 0.0, 1.0));
            ImGui::PushStyleColor(ImGuiCol_PlotHistogram,
                                  mount.used_percent >= 90.0 ? ui::palette().danger
                                                             : (mount.used_percent >= 80.0 ? ui::palette().warning
                                                                                           : ui::palette().accent));
            char overlay[32]{};
            std::snprintf(overlay, sizeof(overlay), "%.1f%%", mount.used_percent);
            ImGui::ProgressBar(ratio, ImVec2(-1.0F, 0.0F), overlay);
            ImGui::PopStyleColor();
            ImGui::TableSetColumnIndex(4);
            ImGui::TextUnformatted(format_bytes(mount.used_bytes).c_str());
            ImGui::TableSetColumnIndex(5);
            ImGui::TextUnformatted(format_bytes(mount.available_bytes).c_str());
            ImGui::TableSetColumnIndex(6);
            ImGui::TextUnformatted(format_bytes(mount.total_bytes).c_str());
        }
    }
    ImGui::EndTable();
}

void GuiState::draw_disk_processes(std::vector<ProcessRow const*>& visible_processes, ImVec2 size)
{
    std::stable_sort(
            visible_processes.begin(), visible_processes.end(), [](ProcessRow const* lhs, ProcessRow const* rhs) {
                auto const lhs_total = lhs->metrics.read_bytes_per_sec + lhs->metrics.write_bytes_per_sec;
                auto const rhs_total = rhs->metrics.read_bytes_per_sec + rhs->metrics.write_bytes_per_sec;
                if (lhs_total != rhs_total)
                {
                    return lhs_total > rhs_total;
                }
                return lhs->info.pid < rhs->info.pid;
            });

    constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_BordersV |
                                      ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Reorderable;
    if (!ImGui::BeginTable("disk-processes-table", 7, flags, size))
    {
        return;
    }
    ImGui::TableSetupColumn("PID", ImGuiTableColumnFlags_WidthFixed, 80.0F);
    ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("User", ImGuiTableColumnFlags_WidthFixed, 110.0F);
    ImGui::TableSetupColumn("Read/s", ImGuiTableColumnFlags_WidthFixed, 110.0F);
    ImGui::TableSetupColumn("Write/s", ImGuiTableColumnFlags_WidthFixed, 110.0F);
    ImGui::TableSetupColumn("FDs", ImGuiTableColumnFlags_WidthFixed, 70.0F);
    ImGui::TableSetupColumn("Command", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableHeadersRow();

    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(visible_processes.size()));
    while (clipper.Step())
    {
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
        {
            auto const& row = *visible_processes[static_cast<std::size_t>(i)];
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::PushID(row.info.pid);
            bool const selected = selected_pid_ == row.info.pid;
            if (ImGui::Selectable(std::to_string(row.info.pid).c_str(), selected, ImGuiSelectableFlags_SpanAllColumns))
            {
                selected_pid_ = row.info.pid;
            }
            ImGui::PopID();
            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(row.info.name.c_str());
            ImGui::TableSetColumnIndex(2);
            ImGui::TextUnformatted(row.info.user.c_str());
            ImGui::TableSetColumnIndex(3);
            ImGui::TextUnformatted(format_rate_bytes(row.metrics.read_bytes_per_sec).c_str());
            ImGui::TableSetColumnIndex(4);
            ImGui::TextUnformatted(format_rate_bytes(row.metrics.write_bytes_per_sec).c_str());
            ImGui::TableSetColumnIndex(5);
            ImGui::Text("%zu", row.info.fd_count);
            ImGui::TableSetColumnIndex(6);
            ImGui::TextUnformatted(row.info.command.c_str());
            if (ImGui::IsItemHovered() && !row.info.command.empty())
            {
                ImGui::SetTooltip("%s", row.info.command.c_str());
            }
        }
    }
    ImGui::EndTable();
}

void GuiState::draw_disk_usage_tree_node(DiskUsageNode const& node, uint64_t root_bytes)
{
    double const percent =
            root_bytes == 0 ? 0.0 : (static_cast<double>(node.bytes) / static_cast<double>(root_bytes)) * 100.0;
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_OpenOnArrow;
    if (node.children.empty())
    {
        flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
    }
    if (node.path == disk_usage_result_.root.path)
    {
        flags |= ImGuiTreeNodeFlags_DefaultOpen;
    }

    ImGui::PushID(node.path.c_str());
    bool const open = ImGui::TreeNodeEx(
            "##usage-node", flags, "%s  %s  %.1f%%", node.name.c_str(), format_bytes(node.bytes).c_str(), percent);
    if (ImGui::BeginPopupContextItem("usage-node-menu"))
    {
        if (ImGui::MenuItem("Copy Path"))
        {
            ImGui::SetClipboardText(node.path.c_str());
        }
        if (ImGui::MenuItem("Copy Size"))
        {
            auto const size = format_bytes(node.bytes);
            ImGui::SetClipboardText(size.c_str());
        }
        ImGui::EndPopup();
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
    {
        ImGui::BeginTooltip();
        ImGui::TextUnformatted(node.path.c_str());
        ImGui::Text("Size: %s", format_bytes(node.bytes).c_str());
        ImGui::Text("Files: %lu", static_cast<unsigned long>(node.file_count));
        ImGui::Text("Dirs: %lu", static_cast<unsigned long>(node.dir_count));
        if (node.unreadable)
        {
            ImGui::TextColored(ui::palette().warning, "unreadable entries");
        }
        if (node.truncated)
        {
            ImGui::TextColored(ui::palette().warning, "children list truncated");
        }
        ImGui::EndTooltip();
    }

    if (open && !node.children.empty())
    {
        for (auto const& child : node.children)
        {
            draw_disk_usage_tree_node(child, root_bytes);
        }
        if (node.hidden_children > 0)
        {
            ImGui::TextDisabled("... %zu smaller items hidden", node.hidden_children);
        }
        ImGui::TreePop();
    }
    ImGui::PopID();
}

void GuiState::draw_disk_usage_analysis(ImVec2 size)
{
    if (!ui::begin_panel("disk-usage-analysis-panel", size))
    {
        ui::end_panel();
        return;
    }

    auto const* mount = selected_mount();
    auto const status = disk_usage_worker_.status();
    bool const running = status.running;
    ImGui::SeparatorText("Usage analysis");
    if (mount != nullptr)
    {
        ImGui::Text("Selected: %s", mount->mount_point.c_str());
        ImGui::SameLine();
        ImGui::TextDisabled("%s | %s used", mount->filesystem.c_str(), format_bytes(mount->used_bytes).c_str());
        if (mount->filesystem == "btrfs")
        {
            ImGui::TextDisabled("Scope: selected subvolume only; Btrfs usage is reported for the "
                                "whole filesystem.");
        }
    }
    else
    {
        ImGui::TextDisabled("Select a mount to analyze.");
    }

    ImGui::BeginDisabled(mount == nullptr || running);
    if (ui::button("Analyze", ui::Tone::accent))
    {
        request_disk_usage_analysis();
    }
    item_tooltip("Read-only analysis of the selected mount. OIT first indexes entries to estimate the work, then "
                 "totals allocated space and ranks the largest files and directories. Symlinks are not followed "
                 "and nested filesystems are excluded.");
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(mount == nullptr);
    if (ImGui::Button("Copy Mount"))
    {
        ImGui::SetClipboardText(mount->mount_point.c_str());
    }
    item_tooltip("Copies the selected mount path to the clipboard.");
    ImGui::EndDisabled();

    if (running)
    {
        ImGui::SameLine();
        ImGui::BeginDisabled(status.cancel_requested);
        if (ui::button("Cancel", ui::Tone::danger))
        {
            disk_usage_worker_.cancel();
        }
        item_tooltip("Stops after the current filesystem operation. Partial results are discarded.");
        ImGui::EndDisabled();

        char const* phase_label = "Preparing analysis";
        float progress_fraction = 0.0F;
        char progress_overlay[160]{};
        if (status.cancel_requested)
        {
            phase_label = "Cancelling analysis";
            std::snprintf(progress_overlay, sizeof(progress_overlay), "Cancelling...");
        }
        else if (status.progress.phase == DiskUsageProgressPhase::indexing)
        {
            phase_label = "Indexing entries to estimate the work";
            std::snprintf(progress_overlay,
                          sizeof(progress_overlay),
                          "Indexing | %llu entries found",
                          static_cast<unsigned long long>(status.progress.processed_entries));
        }
        else if (status.progress.phase == DiskUsageProgressPhase::analyzing)
        {
            double const ratio = status.progress.total_entries == 0
                                         ? 0.0
                                         : static_cast<double>(status.progress.processed_entries) /
                                                   static_cast<double>(status.progress.total_entries);
            progress_fraction = static_cast<float>(std::clamp(ratio, 0.0, 1.0));
            int const percent = static_cast<int>(std::lround(progress_fraction * 100.0F));
            phase_label = "Calculating allocated usage";
            std::snprintf(progress_overlay,
                          sizeof(progress_overlay),
                          "%d%% | %llu / %llu entries",
                          percent,
                          static_cast<unsigned long long>(status.progress.processed_entries),
                          static_cast<unsigned long long>(status.progress.total_entries));
        }
        else if (status.progress.phase == DiskUsageProgressPhase::finalizing)
        {
            progress_fraction = 1.0F;
            phase_label = "Finalizing largest-item ranking";
            std::snprintf(progress_overlay, sizeof(progress_overlay), "100%% | finalizing results");
        }

        ImGui::Spacing();
        ImGui::TextUnformatted(phase_label);
        ImGui::ProgressBar(progress_fraction, ImVec2(-1.0F, 0.0F), progress_overlay);
        if (!status.progress.current_path.empty())
        {
            ImGui::TextWrapped("Current: %s", status.progress.current_path.c_str());
            item_tooltip(status.progress.current_path.c_str());
        }
    }

    bool const has_result = !disk_usage_result_.mount_point.empty();
    if (!has_result)
    {
        if (!running)
        {
            ImGui::Separator();
            ImGui::TextDisabled("No analysis result yet.");
        }
        ui::end_panel();
        return;
    }

    if (!disk_usage_result_.ok)
    {
        ImGui::Separator();
        ImVec4 const color = disk_usage_result_.cancelled ? ui::palette().warning : ui::status_color(false);
        ImGui::TextColored(color, "%s", disk_usage_result_.message.c_str());
        ui::end_panel();
        return;
    }

    ImGui::Separator();
    auto const& result = disk_usage_result_;
    MountSample const* result_mount = nullptr;
    for (auto const& candidate : snapshot_.performance.mounts)
    {
        if (candidate.mount_point == result.mount_point)
        {
            result_mount = &candidate;
            break;
        }
    }
    uint64_t const filesystem_used = result_mount == nullptr ? 0 : result_mount->used_bytes;
    uint64_t const not_in_scope = filesystem_used > result.root.bytes ? filesystem_used - result.root.bytes : 0;
    int const columns = ImGui::GetContentRegionAvail().x >= 1020.0F ? 6 : 2;
    if (ImGui::BeginTable("usage-analysis-summary", columns, ImGuiTableFlags_SizingStretchSame))
    {
        ImGui::TableNextColumn();
        text_metric("Root", result.mount_point);
        ImGui::TableNextColumn();
        text_metric("Allocated", format_bytes(result.root.bytes));
        ImGui::TableNextColumn();
        text_metric("Filesystem used", filesystem_used == 0 ? "-" : format_bytes(filesystem_used));
        ImGui::TableNextColumn();
        text_metric("Outside scope", filesystem_used == 0 ? "-" : format_bytes(not_in_scope));
        ImGui::TableNextColumn();
        text_metric("Files", std::to_string(result.root.file_count));
        ImGui::TableNextColumn();
        text_metric("Dirs", std::to_string(result.root.dir_count));
        ImGui::EndTable();
    }
    ImGui::TextDisabled("Finished in %.2fs | %lu entries scanned",
                        result.elapsed_seconds,
                        static_cast<unsigned long>(result.scanned_entries));
    if (result_mount != nullptr && result_mount->filesystem == "btrfs" && not_in_scope > 1024ULL * 1024ULL * 1024ULL)
    {
        ImGui::TextColored(ui::palette().warning,
                           "Btrfs reports filesystem-wide usage; this analysis excludes other "
                           "subvolumes/mountpoints and shared metadata.");
    }
    if (result.skipped_entries + result.unreadable_entries > 0)
    {
        ImGui::TextDisabled("Skipped/unreadable entries: %lu",
                            static_cast<unsigned long>(result.skipped_entries + result.unreadable_entries));
    }

    auto draw_top_items = [&] {
        constexpr ImGuiTableFlags table_flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter |
                                                ImGuiTableFlags_BordersV | ImGuiTableFlags_Resizable |
                                                ImGuiTableFlags_ScrollY | ImGuiTableFlags_Reorderable;
        if (!ImGui::BeginTable("usage-top-items", 6, table_flags, ImVec2(0.0F, 0.0F)))
        {
            return;
        }
        ImGui::TableSetupColumn("Size", ImGuiTableColumnFlags_WidthFixed, 105.0F);
        ImGui::TableSetupColumn("%", ImGuiTableColumnFlags_WidthFixed, 60.0F);
        ImGui::TableSetupColumn("Kind", ImGuiTableColumnFlags_WidthFixed, 80.0F);
        ImGui::TableSetupColumn("Files", ImGuiTableColumnFlags_WidthFixed, 80.0F);
        ImGui::TableSetupColumn("Path", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthFixed, 70.0F);
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableHeadersRow();

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(result.top_items.size()));
        while (clipper.Step())
        {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
            {
                auto const& item = result.top_items[static_cast<std::size_t>(i)];
                double const percent =
                        result.root.bytes == 0
                                ? 0.0
                                : (static_cast<double>(item.bytes) / static_cast<double>(result.root.bytes)) * 100.0;
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(format_bytes(item.bytes).c_str());
                ImGui::TableSetColumnIndex(1);
                ImGui::Text("%.1f%%", percent);
                ImGui::TableSetColumnIndex(2);
                ImGui::TextUnformatted(item.directory ? "dir" : "file");
                ImGui::TableSetColumnIndex(3);
                if (item.directory)
                {
                    ImGui::Text("%lu", static_cast<unsigned long>(item.file_count));
                }
                else
                {
                    ImGui::TextDisabled("-");
                }
                ImGui::TableSetColumnIndex(4);
                ImGui::TextUnformatted(item.path.c_str());
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
                {
                    ImGui::SetTooltip("%s", item.path.c_str());
                }
                ImGui::TableSetColumnIndex(5);
                ImGui::PushID(item.path.c_str());
                if (ImGui::SmallButton("Copy"))
                {
                    ImGui::SetClipboardText(item.path.c_str());
                }
                ImGui::PopID();
            }
        }
        ImGui::EndTable();
    };

    auto draw_tree = [&] {
        if (ImGui::BeginChild("usage-tree-child",
                              ImVec2(0.0F, 0.0F),
                              ImGuiChildFlags_Borders,
                              ImGuiWindowFlags_HorizontalScrollbar))
        {
            draw_disk_usage_tree_node(result.root, result.root.bytes);
        }
        ImGui::EndChild();
    };

    float const width = ImGui::GetContentRegionAvail().x;
    float const height = ImGui::GetContentRegionAvail().y;
    bool const side_by_side = width >= 1120.0F && height >= 320.0F;
    if (side_by_side)
    {
        if (ImGui::BeginTable("usage-analysis-workspace", 2, ImGuiTableFlags_SizingStretchProp, ImVec2(0.0F, 0.0F)))
        {
            ImGui::TableSetupColumn("Largest", ImGuiTableColumnFlags_WidthStretch, 0.56F);
            ImGui::TableSetupColumn("Tree", ImGuiTableColumnFlags_WidthStretch, 0.44F);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::SeparatorText("Largest items");
            draw_top_items();
            ImGui::TableSetColumnIndex(1);
            ImGui::SeparatorText("Tree");
            draw_tree();
            ImGui::EndTable();
        }
    }
    else
    {
        float const top_height = std::max(180.0F, height * 0.48F);
        ImGui::SeparatorText("Largest items");
        if (ImGui::BeginChild("usage-top-child", ImVec2(0.0F, top_height), ImGuiChildFlags_None))
        {
            draw_top_items();
        }
        ImGui::EndChild();
        ImGui::SeparatorText("Tree");
        draw_tree();
    }

    ui::end_panel();
}

void GuiState::draw_selected_disk_panel(ImVec2 size)
{
    if (!ui::begin_panel("selected-disk-panel", size))
    {
        ui::end_panel();
        return;
    }

    ImGui::SeparatorText("Selected disk");
    auto const* disk = selected_disk();
    if (disk == nullptr)
    {
        ImGui::TextDisabled("Select a device to inspect rates, topology and health signals.");
        ui::end_panel();
        return;
    }

    ImGui::Text("%s", disk->name.c_str());
    ImGui::SameLine();
    ImGui::TextDisabled("%s %d:%d", disk_kind_text(*disk).c_str(), disk->major, disk->minor);
    if (ImGui::Button("Copy Device"))
    {
        ImGui::SetClipboardText(disk->name.c_str());
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(disk->scheduler.empty());
    if (ImGui::Button("Copy Scheduler"))
    {
        ImGui::SetClipboardText(disk->scheduler.c_str());
    }
    ImGui::EndDisabled();

    if (ImGui::BeginTable("selected-disk-summary", 2, ImGuiTableFlags_SizingStretchProp))
    {
        ImGui::TableNextColumn();
        text_metric("Model", disk->model.empty() ? "-" : disk->model);
        ImGui::TableNextColumn();
        text_metric("Vendor", disk->vendor.empty() ? "-" : disk->vendor);
        ImGui::TableNextColumn();
        text_metric("Size", format_bytes(disk->size_bytes));
        ImGui::TableNextColumn();
        text_metric("Scheduler", disk->scheduler.empty() ? "-" : disk->scheduler);
        ImGui::TableNextColumn();
        text_metric("Logical block", format_bytes(disk->logical_block_size));
        ImGui::TableNextColumn();
        text_metric("Physical block", format_bytes(disk->physical_block_size));
        ImGui::TableNextColumn();
        text_metric("Reads", std::to_string(disk->reads_completed));
        ImGui::TableNextColumn();
        text_metric("Writes", std::to_string(disk->writes_completed));
        ImGui::TableNextColumn();
        text_metric("Merged R/W", std::to_string(disk->reads_merged) + " / " + std::to_string(disk->writes_merged));
        ImGui::TableNextColumn();
        text_metric("In flight", std::to_string(disk->in_flight));
        ImGui::EndTable();
    }

    ImGui::SeparatorText("Live I/O");
    ImGui::Text("Read %s | Write %s",
                format_rate_bytes(disk->read_bytes_per_sec).c_str(),
                format_rate_bytes(disk->write_bytes_per_sec).c_str());
    ImGui::Text("IOPS %.1f | Await %.1f ms | Queue %.2f",
                disk_total_iops(*disk),
                disk_await_ms(*disk),
                disk->avg_queue_depth);
    float const busy_ratio = static_cast<float>(std::clamp(disk->utilization_percent / 100.0, 0.0, 1.0));
    char busy_overlay[32]{};
    std::snprintf(busy_overlay, sizeof(busy_overlay), "%.1f%% busy", disk->utilization_percent);
    ImGui::ProgressBar(busy_ratio, ImVec2(-1.0F, 0.0F), busy_overlay);

    ImGui::SeparatorText("Signals");
    if (disk->utilization_percent >= 80.0)
    {
        ImGui::TextColored(ui::palette().warning, "Device is saturated. Inspect top writers and queue depth.");
    }
    else
    {
        ImGui::TextColored(ui::palette().success, "Device is not saturated.");
    }
    if (disk_await_ms(*disk) >= 20.0)
    {
        ImGui::TextColored(ui::palette().warning, "Latency is elevated. Look for sustained random I/O.");
    }
    if (!disk->rotational && !disk->partition)
    {
        ImGui::TextDisabled("Trim is available from the toolbar for SSD/NVMe devices.");
    }
    if (disk->rotational && disk->avg_queue_depth > 2.0)
    {
        ImGui::TextColored(ui::palette().warning,
                           "Rotational disk has queue pressure; large writers may "
                           "hurt interactivity.");
    }

    ui::end_panel();
}

void GuiState::draw_disks()
{
    if (!selected_disk_.empty() && selected_disk() == nullptr)
    {
        selected_disk_.clear();
    }
    if (!selected_mount_path_.empty() && selected_mount() == nullptr)
    {
        selected_mount_path_.clear();
    }

    std::vector<DiskSample const*> visible_disks;
    visible_disks.reserve(snapshot_.performance.disks.size());
    for (auto const& disk : snapshot_.performance.disks)
    {
        if (disk_matches_filter(disk, disk_filter_))
        {
            visible_disks.push_back(&disk);
        }
    }
    if (selected_disk_.empty() && !visible_disks.empty())
    {
        selected_disk_ = visible_disks.front()->name;
    }

    std::vector<MountSample const*> visible_mounts;
    visible_mounts.reserve(snapshot_.performance.mounts.size());
    for (auto const& mount : snapshot_.performance.mounts)
    {
        if (mount_matches_filter(mount, mount_filter_))
        {
            visible_mounts.push_back(&mount);
        }
    }
    if (selected_mount_path_.empty() && !visible_mounts.empty())
    {
        selected_mount_path_ = visible_mounts.front()->mount_point;
    }

    std::vector<ProcessRow const*> disk_processes;
    disk_processes.reserve(snapshot_.processes.size());
    for (auto const& row : snapshot_.processes)
    {
        auto const total = row.metrics.read_bytes_per_sec + row.metrics.write_bytes_per_sec;
        if (total > 0 || (!disk_filter_.empty() && process_matches_filter(row, disk_filter_)))
        {
            disk_processes.push_back(&row);
        }
    }

    uint64_t read_rate = 0;
    uint64_t write_rate = 0;
    uint64_t total_device_size = 0;
    std::size_t busy_devices = 0;
    for (auto const& disk : snapshot_.performance.disks)
    {
        read_rate += disk.read_bytes_per_sec;
        write_rate += disk.write_bytes_per_sec;
        if (!disk.partition)
        {
            total_device_size += disk.size_bytes;
        }
        if (disk.utilization_percent >= 80.0)
        {
            ++busy_devices;
        }
    }
    std::size_t high_mounts = 0;
    for (auto const& mount : snapshot_.performance.mounts)
    {
        if (mount.total_bytes > 0 && mount.used_percent >= 80.0)
        {
            ++high_mounts;
        }
    }

    ImGui::SetNextItemWidth(300.0F);
    ImGui::InputTextWithHint("##disk-filter", "Filter devices/processes", &disk_filter_);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(260.0F);
    ImGui::InputTextWithHint("##mount-filter", "Filter mounts", &mount_filter_);
    ImGui::SameLine();
    if (ImGui::Button("Clear"))
    {
        disk_filter_.clear();
        mount_filter_.clear();
    }

    auto const disk_status = disk_action_worker_.status();
    bool const disk_busy = disk_status.running;
    ImGui::BeginDisabled(disk_busy);
    ImGui::SameLine();
    if (ui::button("Sync", ui::Tone::accent))
    {
        request_disk_action(DiskAction::sync_all);
    }
    item_tooltip("Flushes pending filesystem writes from operating-system memory to storage. This improves write "
                 "safety before maintenance or removal; it does not free disk space.");
    ImGui::SameLine();
    if (ui::button("Trim SSDs", ui::Tone::success))
    {
        request_disk_action(DiskAction::trim_ssds);
    }
    item_tooltip("Linux only. Runs fstrim on supported mounted filesystems to tell SSDs which blocks are no longer "
                 "in use. This helps the drive manage performance and wear, does not delete files, and may require "
                 "administrator authorization.");
    ImGui::SameLine();
    if (ui::button("Drop Caches", ui::Tone::warning))
    {
        request_disk_action(DiskAction::drop_caches);
    }
    item_tooltip("Linux only. Flushes writes, then asks the kernel to release filesystem page cache, dentries, and "
                 "inodes. It does not delete files, but performance can temporarily drop while caches warm again. "
                 "Administrator authorization is required.");
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(selected_mount() == nullptr || disk_usage_worker_.status().running);
    if (ui::button("Analyze Mount", ui::Tone::accent))
    {
        request_disk_usage_analysis();
    }
    item_tooltip("Read-only scan of the selected mount. OIT indexes entries for measurable progress, then totals "
                 "allocated space without following symlinks or crossing into nested filesystems.");
    ImGui::EndDisabled();
    if (disk_busy && disk_status.action)
    {
        ImGui::SameLine();
        ImGui::TextDisabled("running %s...", disk_action_label(*disk_status.action));
    }

    float const width = ImGui::GetContentRegionAvail().x;
    int const summary_columns = width >= 1180.0F ? 6 : (width >= 760.0F ? 3 : 1);
    if (ImGui::BeginTable("disk-summary", summary_columns, ImGuiTableFlags_SizingStretchSame))
    {
        ImGui::TableNextColumn();
        text_metric("Devices", std::to_string(snapshot_.performance.disks.size()));
        ImGui::TableNextColumn();
        text_metric("Capacity", format_bytes(total_device_size));
        ImGui::TableNextColumn();
        text_metric("Read/s", format_rate_bytes(read_rate));
        ImGui::TableNextColumn();
        text_metric("Write/s", format_rate_bytes(write_rate));
        ImGui::TableNextColumn();
        text_metric("Busy", std::to_string(busy_devices));
        ImGui::TableNextColumn();
        text_metric("High mounts", std::to_string(high_mounts));
        ImGui::EndTable();
    }

    ImGui::Separator();
    float const height = ImGui::GetContentRegionAvail().y;
    bool const side_by_side = width >= 1280.0F && height >= 440.0F;
    auto draw_tables = [&](ImVec2 table_size) {
        if (ImGui::BeginTabBar("disk-data-tabs", ImGuiTabBarFlags_Reorderable | ImGuiTabBarFlags_FittingPolicyScroll))
        {
            if (ImGui::BeginTabItem("Devices"))
            {
                draw_disk_list(visible_disks, table_size);
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Mounts"))
            {
                draw_mount_list(visible_mounts, table_size);
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Usage Analysis"))
            {
                draw_disk_usage_analysis(table_size);
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Top I/O"))
            {
                draw_disk_processes(disk_processes, table_size);
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
    };

    if (side_by_side)
    {
        if (ImGui::BeginTable("disk-workspace", 2, ImGuiTableFlags_SizingStretchProp, ImVec2(0.0F, 0.0F)))
        {
            ImGui::TableSetupColumn("Disk data", ImGuiTableColumnFlags_WidthStretch, 0.68F);
            ImGui::TableSetupColumn("Details", ImGuiTableColumnFlags_WidthStretch, 0.32F);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            draw_tables(ImVec2(0.0F, 0.0F));
            ImGui::TableSetColumnIndex(1);
            draw_selected_disk_panel(ImVec2(0.0F, 0.0F));
            ImGui::EndTable();
        }
    }
    else
    {
        float const panel_height = std::clamp(height * 0.36F, 190.0F, 340.0F);
        float const table_height = std::max(220.0F, height - panel_height - ImGui::GetStyle().ItemSpacing.y);
        draw_tables(ImVec2(0.0F, table_height));
        draw_selected_disk_panel(ImVec2(0.0F, panel_height));
    }
}
