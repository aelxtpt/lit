// Included by GuiApp.cpp; keep GuiState section methods grouped by UI area.
std::string GuiState::connection_endpoint_text(SocketInfo const& socket, bool local) const
{
    auto const address = endpoint_address(socket, local);
    auto const port = endpoint_port(socket, local);
    if (resolve_hostnames_)
    {
        if (auto const host = hostname_resolver_.host_for(address))
        {
            return *host + ":" + std::to_string(port);
        }
    }
    return format_endpoint(socket, local);
}

void GuiState::request_hostname_resolution(std::vector<SocketInfo const*> const& visible_sockets)
{
    if (!resolve_hostnames_)
    {
        return;
    }
    std::vector<std::string> addresses;
    addresses.reserve(visible_sockets.size() * 2);
    for (auto const* socket : visible_sockets)
    {
        if (!is_wildcard_address(socket->local_address))
        {
            addresses.push_back(socket->local_address);
        }
        if (!is_wildcard_address(socket->remote_address))
        {
            addresses.push_back(socket->remote_address);
        }
    }
    std::sort(addresses.begin(), addresses.end());
    addresses.erase(std::unique(addresses.begin(), addresses.end()), addresses.end());
    hostname_resolver_.request(addresses);
}

void GuiState::draw_connection_list(std::vector<SocketInfo const*>& visible_sockets, ImVec2 size)
{
    constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_BordersV |
                                      ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Sortable |
                                      ImGuiTableFlags_Reorderable;
    if (ImGui::BeginTable("connections-table", 9, flags, size))
    {
        ImGui::TableSetupColumn("Proto", ImGuiTableColumnFlags_WidthFixed, 80.0F);
        ImGui::TableSetupColumn("Local", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Remote", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("State", ImGuiTableColumnFlags_WidthFixed, 130.0F);
        ImGui::TableSetupColumn("PID", ImGuiTableColumnFlags_WidthFixed, 80.0F);
        ImGui::TableSetupColumn("Process", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("RX/s", ImGuiTableColumnFlags_WidthFixed, 100.0F);
        ImGui::TableSetupColumn("TX/s", ImGuiTableColumnFlags_WidthFixed, 100.0F);
        ImGui::TableSetupColumn("Inode", ImGuiTableColumnFlags_WidthFixed, 110.0F);
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableHeadersRow();

        if (ImGuiTableSortSpecs* sort_specs = ImGui::TableGetSortSpecs())
        {
            if (sort_specs->SpecsCount > 0)
            {
                std::stable_sort(visible_sockets.begin(),
                                 visible_sockets.end(),
                                 [sort_specs](SocketInfo const* lhs, SocketInfo const* rhs) {
                                     return compare_socket_rows(lhs, rhs, sort_specs) < 0;
                                 });
            }
        }

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(visible_sockets.size()));
        while (clipper.Step())
        {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
            {
                auto const& socket = *visible_sockets[static_cast<std::size_t>(i)];
                auto const local = connection_endpoint_text(socket, true);
                auto const remote = connection_endpoint_text(socket, false);
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::PushID(&socket);
                auto const key = connection_selection_key(socket);
                bool const selected = selected_connection_key_ && *selected_connection_key_ == key;
                if (ImGui::Selectable(socket.protocol.c_str(), selected, ImGuiSelectableFlags_SpanAllColumns))
                {
                    selected_connection_key_ = key;
                }
                ImGui::PopID();
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(local.c_str());
                if (resolve_hostnames_ && ImGui::IsItemHovered() && local != format_endpoint(socket, true))
                {
                    ImGui::SetTooltip("%s", format_endpoint(socket, true).c_str());
                }
                ImGui::TableSetColumnIndex(2);
                ImGui::TextUnformatted(remote.c_str());
                if (resolve_hostnames_ && ImGui::IsItemHovered() && remote != format_endpoint(socket, false))
                {
                    ImGui::SetTooltip("%s", format_endpoint(socket, false).c_str());
                }
                ImGui::TableSetColumnIndex(3);
                ImGui::TextUnformatted(socket.state.c_str());
                ImGui::TableSetColumnIndex(4);
                if (socket.pid)
                {
                    ImGui::Text("%d", *socket.pid);
                }
                else
                {
                    ImGui::TextDisabled("-");
                }
                ImGui::TableSetColumnIndex(5);
                ImGui::TextUnformatted(socket.process_name.c_str());
                ImGui::TableSetColumnIndex(6);
                ImGui::TextUnformatted(format_rate_bytes(socket.rx_bytes_per_sec).c_str());
                ImGui::TableSetColumnIndex(7);
                ImGui::TextUnformatted(format_rate_bytes(socket.tx_bytes_per_sec).c_str());
                ImGui::TableSetColumnIndex(8);
                ImGui::Text("%lu", static_cast<unsigned long>(socket.inode));
            }
        }
        ImGui::EndTable();
    }
}

void GuiState::draw_connection_groups(std::vector<SocketInfo const*> const& visible_sockets, ImVec2 size)
{
    struct Group
    {
        Pid pid = 0;
        std::string process;
        std::vector<SocketInfo const*> sockets;
    };

    std::vector<Group> groups;
    for (auto const* socket : visible_sockets)
    {
        Pid const pid = socket->pid.value_or(0);
        std::string const process = socket->process_name.empty() ? "(unknown)" : socket->process_name;
        auto it = std::find_if(groups.begin(), groups.end(), [&](Group const& group) {
            return group.pid == pid && group.process == process;
        });
        if (it == groups.end())
        {
            groups.push_back(Group{pid, process, {}});
            it = std::prev(groups.end());
        }
        it->sockets.push_back(socket);
    }

    std::stable_sort(groups.begin(), groups.end(), [](Group const& lhs, Group const& rhs) {
        if (lhs.process != rhs.process)
        {
            return lhs.process < rhs.process;
        }
        return lhs.pid < rhs.pid;
    });
    for (auto& group : groups)
    {
        std::stable_sort(group.sockets.begin(), group.sockets.end(), [](SocketInfo const* lhs, SocketInfo const* rhs) {
            if (lhs->protocol != rhs->protocol)
            {
                return lhs->protocol < rhs->protocol;
            }
            if (lhs->local_port != rhs->local_port)
            {
                return lhs->local_port < rhs->local_port;
            }
            return lhs->inode < rhs->inode;
        });
    }

    constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_BordersV |
                                      ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY;
    if (!ImGui::BeginTable("connection-groups-table", 8, flags, size))
    {
        return;
    }
    ImGui::TableSetupColumn("Process", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("PID", ImGuiTableColumnFlags_WidthFixed, 80.0F);
    ImGui::TableSetupColumn("Proto", ImGuiTableColumnFlags_WidthFixed, 80.0F);
    ImGui::TableSetupColumn("Local", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("Remote", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("State", ImGuiTableColumnFlags_WidthFixed, 130.0F);
    ImGui::TableSetupColumn("RX/s", ImGuiTableColumnFlags_WidthFixed, 100.0F);
    ImGui::TableSetupColumn("TX/s", ImGuiTableColumnFlags_WidthFixed, 100.0F);
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableHeadersRow();

    for (auto const& group : groups)
    {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::PushID(group.pid);
        auto const label = group.process + " (" + std::to_string(group.sockets.size()) + ")";
        bool const open = ImGui::TreeNodeEx("##connection-group",
                                            ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAllColumns |
                                                    ImGuiTreeNodeFlags_OpenOnArrow,
                                            "%s",
                                            label.c_str());
        ImGui::PopID();
        ImGui::TableSetColumnIndex(1);
        if (group.pid > 0)
        {
            ImGui::Text("%d", group.pid);
        }
        else
        {
            ImGui::TextDisabled("-");
        }
        uint64_t group_rx = 0;
        uint64_t group_tx = 0;
        for (auto const* socket : group.sockets)
        {
            group_rx = std::max(group_rx, socket->rx_bytes_per_sec);
            group_tx = std::max(group_tx, socket->tx_bytes_per_sec);
        }
        ImGui::TableSetColumnIndex(6);
        ImGui::TextUnformatted(format_rate_bytes(group_rx).c_str());
        ImGui::TableSetColumnIndex(7);
        ImGui::TextUnformatted(format_rate_bytes(group_tx).c_str());

        if (!open)
        {
            continue;
        }

        for (auto const* socket : group.sockets)
        {
            auto const local = connection_endpoint_text(*socket, true);
            auto const remote = connection_endpoint_text(*socket, false);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::PushID(socket);
            auto const key = connection_selection_key(*socket);
            bool const selected = selected_connection_key_ && *selected_connection_key_ == key;
            auto const item_label = "inode " + std::to_string(socket->inode);
            if (ImGui::Selectable(item_label.c_str(), selected, ImGuiSelectableFlags_SpanAllColumns))
            {
                selected_connection_key_ = key;
            }
            ImGui::PopID();
            ImGui::TableSetColumnIndex(1);
            if (socket->pid)
            {
                ImGui::Text("%d", *socket->pid);
            }
            else
            {
                ImGui::TextDisabled("-");
            }
            ImGui::TableSetColumnIndex(2);
            ImGui::TextUnformatted(socket->protocol.c_str());
            ImGui::TableSetColumnIndex(3);
            ImGui::TextUnformatted(local.c_str());
            ImGui::TableSetColumnIndex(4);
            ImGui::TextUnformatted(remote.c_str());
            ImGui::TableSetColumnIndex(5);
            ImGui::TextUnformatted(socket->state.c_str());
            ImGui::TableSetColumnIndex(6);
            ImGui::TextUnformatted(format_rate_bytes(socket->rx_bytes_per_sec).c_str());
            ImGui::TableSetColumnIndex(7);
            ImGui::TextUnformatted(format_rate_bytes(socket->tx_bytes_per_sec).c_str());
        }
        ImGui::TreePop();
    }
    ImGui::EndTable();
}

void GuiState::draw_listening_ports(std::vector<SocketInfo const*> const& visible_sockets, ImVec2 size)
{
    std::vector<SocketInfo const*> listening;
    listening.reserve(visible_sockets.size());
    for (auto const* socket : visible_sockets)
    {
        if (socket->state == "LISTEN" || socket->state == "LISTENING")
        {
            listening.push_back(socket);
        }
    }
    std::stable_sort(listening.begin(), listening.end(), [](SocketInfo const* lhs, SocketInfo const* rhs) {
        if (lhs->local_port != rhs->local_port)
        {
            return lhs->local_port < rhs->local_port;
        }
        if (lhs->protocol != rhs->protocol)
        {
            return lhs->protocol < rhs->protocol;
        }
        return lhs->inode < rhs->inode;
    });

    constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_BordersV |
                                      ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Reorderable;
    if (!ImGui::BeginTable("listening-ports-table", 9, flags, size))
    {
        return;
    }
    ImGui::TableSetupColumn("Port", ImGuiTableColumnFlags_WidthFixed, 80.0F);
    ImGui::TableSetupColumn("Proto", ImGuiTableColumnFlags_WidthFixed, 80.0F);
    ImGui::TableSetupColumn("Address", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("PID", ImGuiTableColumnFlags_WidthFixed, 80.0F);
    ImGui::TableSetupColumn("Process", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("RX/s", ImGuiTableColumnFlags_WidthFixed, 100.0F);
    ImGui::TableSetupColumn("TX/s", ImGuiTableColumnFlags_WidthFixed, 100.0F);
    ImGui::TableSetupColumn("UID", ImGuiTableColumnFlags_WidthFixed, 80.0F);
    ImGui::TableSetupColumn("Inode", ImGuiTableColumnFlags_WidthFixed, 110.0F);
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableHeadersRow();

    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(listening.size()));
    while (clipper.Step())
    {
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
        {
            auto const& socket = *listening[static_cast<std::size_t>(i)];
            auto const address = connection_endpoint_text(socket, true);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::PushID(&socket);
            auto const key = connection_selection_key(socket);
            bool const selected = selected_connection_key_ && *selected_connection_key_ == key;
            if (ImGui::Selectable(
                        std::to_string(socket.local_port).c_str(), selected, ImGuiSelectableFlags_SpanAllColumns))
            {
                selected_connection_key_ = key;
            }
            ImGui::PopID();
            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(socket.protocol.c_str());
            ImGui::TableSetColumnIndex(2);
            ImGui::TextUnformatted(address.c_str());
            if (resolve_hostnames_ && ImGui::IsItemHovered() && address != format_endpoint(socket, true))
            {
                ImGui::SetTooltip("%s", format_endpoint(socket, true).c_str());
            }
            ImGui::TableSetColumnIndex(3);
            if (socket.pid)
            {
                ImGui::Text("%d", *socket.pid);
            }
            else
            {
                ImGui::TextDisabled("-");
            }
            ImGui::TableSetColumnIndex(4);
            ImGui::TextUnformatted(socket.process_name.c_str());
            ImGui::TableSetColumnIndex(5);
            ImGui::TextUnformatted(format_rate_bytes(socket.rx_bytes_per_sec).c_str());
            ImGui::TableSetColumnIndex(6);
            ImGui::TextUnformatted(format_rate_bytes(socket.tx_bytes_per_sec).c_str());
            ImGui::TableSetColumnIndex(7);
            ImGui::Text("%u", socket.uid);
            ImGui::TableSetColumnIndex(8);
            ImGui::Text("%lu", static_cast<unsigned long>(socket.inode));
        }
    }
    ImGui::EndTable();
}

void GuiState::draw_selected_connection_panel(ImVec2 size)
{
    if (!ui::begin_panel("selected-connection-panel", size))
    {
        ui::end_panel();
        return;
    }

    ImGui::SeparatorText("Selected connection");
    auto const* socket = selected_connection();
    if (socket == nullptr)
    {
        ImGui::TextDisabled("Select a socket to inspect ownership and endpoints.");
        ui::end_panel();
        return;
    }

    auto const local = connection_endpoint_text(*socket, true);
    auto const remote = connection_endpoint_text(*socket, false);
    auto const local_numeric = format_endpoint(*socket, true);
    auto const remote_numeric = format_endpoint(*socket, false);
    ImGui::Text("%s", socket->protocol.c_str());
    ImGui::SameLine();
    ImGui::TextDisabled("inode %lu", static_cast<unsigned long>(socket->inode));

    if (ImGui::Button("Copy Local"))
    {
        ImGui::SetClipboardText(local_numeric.c_str());
    }
    ImGui::SameLine();
    if (ImGui::Button("Copy Remote"))
    {
        ImGui::SetClipboardText(remote_numeric.c_str());
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!socket->pid);
    if (ImGui::Button("Copy PID") && socket->pid)
    {
        auto const pid = std::to_string(*socket->pid);
        ImGui::SetClipboardText(pid.c_str());
    }
    ImGui::SameLine();
    if (ImGui::Button("Open Process") && socket->pid)
    {
        open_process_properties(*socket->pid);
    }
    ImGui::SameLine();
    if (ui::button("Terminate", ui::Tone::warning) && socket->pid)
    {
        selected_pid_ = *socket->pid;
        request_action(ProcessAction::terminate);
    }
    ImGui::SameLine();
    if (ui::button("Kill", ui::Tone::danger) && socket->pid)
    {
        selected_pid_ = *socket->pid;
        request_action(ProcessAction::kill);
    }
    ImGui::EndDisabled();

    if (ImGui::BeginTable("selected-connection-summary", 2, ImGuiTableFlags_SizingStretchProp))
    {
        ImGui::TableNextColumn();
        text_metric("Local", local);
        ImGui::TableNextColumn();
        text_metric("Remote", remote);
        ImGui::TableNextColumn();
        text_metric("State", socket->state);
        ImGui::TableNextColumn();
        text_metric("UID", std::to_string(socket->uid));
        ImGui::TableNextColumn();
        text_metric("PID", socket->pid ? std::to_string(*socket->pid) : "-");
        ImGui::TableNextColumn();
        text_metric("Process", socket->process_name.empty() ? "-" : socket->process_name);
        ImGui::TableNextColumn();
        text_metric("RX/s", format_rate_bytes(socket->rx_bytes_per_sec));
        ImGui::TableNextColumn();
        text_metric("TX/s", format_rate_bytes(socket->tx_bytes_per_sec));
        if (resolve_hostnames_)
        {
            ImGui::TableNextColumn();
            text_metric("Local numeric", local_numeric);
            ImGui::TableNextColumn();
            text_metric("Remote numeric", remote_numeric);
        }
        ImGui::EndTable();
    }

    if (socket->pid)
    {
        ProcessRow const* owner = nullptr;
        for (auto const& row : snapshot_.processes)
        {
            if (row.info.pid == *socket->pid)
            {
                owner = &row;
                break;
            }
        }
        if (owner != nullptr)
        {
            ImGui::SeparatorText("Owner process");
            if (ImGui::Button("Select Process"))
            {
                selected_pid_ = owner->info.pid;
            }
            ImGui::Text("PID %d | user %s | state %s",
                        owner->info.pid,
                        owner->info.user.c_str(),
                        owner->info.state.c_str());
            ImGui::Text(
                    "CPU %.1f%% | RSS %s", owner->metrics.cpu_percent, format_bytes(owner->metrics.rss_bytes).c_str());
            ImGui::Text("Net RX %s | Net TX %s",
                        format_rate_bytes(owner->metrics.rx_bytes_per_sec).c_str(),
                        format_rate_bytes(owner->metrics.tx_bytes_per_sec).c_str());
            ImGui::TextWrapped("Command: %s", owner->info.command.c_str());
        }
    }

    ui::end_panel();
}

void GuiState::draw_connections()
{
    if (selected_connection_key_ && selected_connection() == nullptr)
    {
        selected_connection_key_.reset();
    }

    ImGui::SetNextItemWidth(320.0F);
    ImGui::InputTextWithHint("##connection-filter", "Filter connections", &connection_filter_);
    ImGui::SameLine();
    if (ImGui::Button("Clear"))
    {
        connection_filter_.clear();
        connection_port_filter_.clear();
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(180.0F);
    ImGui::InputTextWithHint("##connection-port-filter", "Port/range", &connection_port_filter_);
    ImGui::SameLine();
    ImGui::Checkbox("Resolve names", &resolve_hostnames_);

    if (ImGui::RadioButton("Table", connection_view_mode_ == ConnectionViewMode::table))
    {
        connection_view_mode_ = ConnectionViewMode::table;
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("By Process", connection_view_mode_ == ConnectionViewMode::process))
    {
        connection_view_mode_ = ConnectionViewMode::process;
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("Listening Ports", connection_view_mode_ == ConnectionViewMode::listening))
    {
        connection_view_mode_ = ConnectionViewMode::listening;
        connection_quick_filter_ = ConnectionQuickFilter::listening;
    }

    auto quick_radio = [this](char const* label, ConnectionQuickFilter filter) {
        if (ImGui::RadioButton(label, connection_quick_filter_ == filter))
        {
            connection_quick_filter_ = filter;
        }
    };
    quick_radio("All", ConnectionQuickFilter::all);
    ImGui::SameLine();
    quick_radio("Listening", ConnectionQuickFilter::listening);
    ImGui::SameLine();
    quick_radio("Established", ConnectionQuickFilter::established);
    ImGui::SameLine();
    quick_radio("TCP", ConnectionQuickFilter::tcp);
    ImGui::SameLine();
    quick_radio("UDP", ConnectionQuickFilter::udp);
    ImGui::SameLine();
    quick_radio("Owned", ConnectionQuickFilter::owned);

    auto matches_quick_filter = [this](SocketInfo const& socket) {
        switch (connection_quick_filter_)
        {
            case ConnectionQuickFilter::all:
                return true;
            case ConnectionQuickFilter::listening:
                return socket.state == "LISTEN" || socket.state == "LISTENING";
            case ConnectionQuickFilter::established:
                return socket.state == "ESTABLISHED";
            case ConnectionQuickFilter::tcp:
                return socket.protocol.find("tcp") != std::string::npos;
            case ConnectionQuickFilter::udp:
                return socket.protocol.find("udp") != std::string::npos;
            case ConnectionQuickFilter::owned:
                return socket.pid.has_value();
        }
        return true;
    };

    auto const port_filter = parse_port_filter(connection_port_filter_);
    std::vector<SocketInfo const*> visible_sockets;
    visible_sockets.reserve(snapshot_.connections.size());
    for (auto const& socket : snapshot_.connections)
    {
        if (matches_quick_filter(socket) && socket_matches_port_filter(socket, port_filter) &&
            socket_matches_filter(socket, connection_filter_))
        {
            visible_sockets.push_back(&socket);
        }
    }
    request_hostname_resolution(visible_sockets);

    std::size_t listening_count = 0;
    std::size_t established_count = 0;
    std::size_t owned_count = 0;
    std::size_t tcp_count = 0;
    std::size_t udp_count = 0;
    for (auto const& socket : snapshot_.connections)
    {
        if (socket.state == "LISTEN" || socket.state == "LISTENING")
        {
            ++listening_count;
        }
        if (socket.state == "ESTABLISHED")
        {
            ++established_count;
        }
        if (socket.pid)
        {
            ++owned_count;
        }
        if (socket.protocol.find("tcp") != std::string::npos)
        {
            ++tcp_count;
        }
        if (socket.protocol.find("udp") != std::string::npos)
        {
            ++udp_count;
        }
    }
    ImGui::TextDisabled("Showing %zu of %zu sockets | listening %zu | "
                        "established %zu | tcp %zu | udp %zu | owned %zu",
                        visible_sockets.size(),
                        snapshot_.connections.size(),
                        listening_count,
                        established_count,
                        tcp_count,
                        udp_count,
                        owned_count);
    if (!port_filter.valid)
    {
        ImGui::SameLine();
        ImGui::TextColored(ui::status_color(false), "invalid port filter");
    }

    float const width = ImGui::GetContentRegionAvail().x;
    float const height = ImGui::GetContentRegionAvail().y;
    bool const side_by_side = width >= 1180.0F && height >= 420.0F;
    if (side_by_side)
    {
        if (ImGui::BeginTable("connections-workspace", 2, ImGuiTableFlags_SizingStretchProp, ImVec2(0.0F, 0.0F)))
        {
            ImGui::TableSetupColumn("Sockets", ImGuiTableColumnFlags_WidthStretch, 0.66F);
            ImGui::TableSetupColumn("Details", ImGuiTableColumnFlags_WidthStretch, 0.34F);
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            if (connection_view_mode_ == ConnectionViewMode::table)
            {
                draw_connection_list(visible_sockets, ImVec2(0.0F, 0.0F));
            }
            else if (connection_view_mode_ == ConnectionViewMode::process)
            {
                draw_connection_groups(visible_sockets, ImVec2(0.0F, 0.0F));
            }
            else
            {
                draw_listening_ports(visible_sockets, ImVec2(0.0F, 0.0F));
            }
            ImGui::TableSetColumnIndex(1);
            draw_selected_connection_panel(ImVec2(0.0F, 0.0F));
            ImGui::EndTable();
        }
    }
    else
    {
        float const panel_height = std::clamp(height * 0.36F, 190.0F, 320.0F);
        float const list_height = std::max(220.0F, height - panel_height - ImGui::GetStyle().ItemSpacing.y);
        if (connection_view_mode_ == ConnectionViewMode::table)
        {
            draw_connection_list(visible_sockets, ImVec2(0.0F, list_height));
        }
        else if (connection_view_mode_ == ConnectionViewMode::process)
        {
            draw_connection_groups(visible_sockets, ImVec2(0.0F, list_height));
        }
        else
        {
            draw_listening_ports(visible_sockets, ImVec2(0.0F, list_height));
        }
        draw_selected_connection_panel(ImVec2(0.0F, panel_height));
    }
}

void GuiState::draw_information()
{
    auto const& perf = snapshot_.performance;
    ImGui::SeparatorText("System");
    ImGui::Text("Distro: %s", perf.distro.c_str());
    ImGui::Text("Kernel: %s", perf.kernel_release.c_str());
    ImGui::Text("Uptime: %lld seconds", static_cast<long long>(perf.uptime.count()));
    ImGui::Text("CPU entries: %zu", perf.cpus.size());
    ImGui::Text("Disk entries: %zu", perf.disks.size());
    ImGui::Text("Network interfaces: %zu", perf.networks.size());
    ImGui::Text("eBPF: %s", snapshot_.bpf.status.c_str());
    if (!snapshot_.bpf.collectors.empty())
    {
        ImGui::SeparatorText("eBPF collectors");
        for (auto const& collector : snapshot_.bpf.collectors)
        {
            ImGui::BulletText("%s", collector.c_str());
        }
    }

    ImGui::SeparatorText("Network interfaces");
    for (auto const& net : perf.networks)
    {
        ImGui::Text("%s %s RX %s TX %s",
                    net.name.c_str(),
                    net.up ? "up" : "down",
                    format_bytes(net.rx_bytes).c_str(),
                    format_bytes(net.tx_bytes).c_str());
    }

    ImGui::SeparatorText("Disks");
    for (auto const& disk : perf.disks)
    {
        ImGui::Text("%s read sectors %lu write sectors %lu",
                    disk.name.c_str(),
                    static_cast<unsigned long>(disk.sectors_read),
                    static_cast<unsigned long>(disk.sectors_written));
    }
}

void GuiState::draw_events()
{
    if (ImGui::Button("Clear Events"))
    {
        event_log_.clear();
    }
    ImGui::SameLine();

    ImGui::SetNextItemWidth(std::min(360.0F, ImGui::GetContentRegionAvail().x));
    ImGui::InputTextWithHint("##events-filter", "Filter events", &event_filter_);
    ImGui::SameLine();
    ImGui::Checkbox("Errors only", &event_errors_only_);

    auto visible_events = [&] {
        std::vector<EventLogEntry const*> events;
        events.reserve(event_log_.size());
        for (auto const& event : event_log_)
        {
            if (event_matches_filter(event, event_filter_, event_errors_only_))
            {
                events.push_back(&event);
            }
        }
        return events;
    }();

    if (ImGui::Button("Copy Visible"))
    {
        auto const text = event_log_text_newest_first(visible_events);
        ImGui::SetClipboardText(text.c_str());
    }
    ImGui::SameLine();
    if (ImGui::Button("Export Visible"))
    {
        auto const path = event_export_path(config_store_);
        try
        {
            auto const parent = path.parent_path();
            if (!parent.empty())
            {
                std::filesystem::create_directories(parent);
            }
            std::ofstream out(path);
            out << event_log_text_newest_first(visible_events);
            if (!out)
            {
                throw std::runtime_error("could not write " + path.string());
            }
            add_event("events", "exported " + path.string(), true);
            visible_events = [&] {
                std::vector<EventLogEntry const*> events;
                events.reserve(event_log_.size());
                for (auto const& event : event_log_)
                {
                    if (event_matches_filter(event, event_filter_, event_errors_only_))
                    {
                        events.push_back(&event);
                    }
                }
                return events;
            }();
        }
        catch (std::exception const& error)
        {
            add_event("events", std::string("export failed: ") + error.what(), false);
            visible_events = [&] {
                std::vector<EventLogEntry const*> events;
                events.reserve(event_log_.size());
                for (auto const& event : event_log_)
                {
                    if (event_matches_filter(event, event_filter_, event_errors_only_))
                    {
                        events.push_back(&event);
                    }
                }
                return events;
            }();
        }
    }

    ImGui::TextDisabled("%zu visible / %zu events", visible_events.size(), event_log_.size());

    constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersOuter | ImGuiTableFlags_BordersV |
                                      ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY;
    if (ImGui::BeginTable("events-table", 4, flags, ImVec2(0.0F, 0.0F)))
    {
        ImGui::TableSetupColumn("Time", ImGuiTableColumnFlags_WidthFixed, 160.0F);
        ImGui::TableSetupColumn("Kind", ImGuiTableColumnFlags_WidthFixed, 100.0F);
        ImGui::TableSetupColumn("Result", ImGuiTableColumnFlags_WidthFixed, 80.0F);
        ImGui::TableSetupColumn("Message", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableHeadersRow();

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(visible_events.size()));
        while (clipper.Step())
        {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
            {
                auto const event_index = visible_events.size() - 1U - static_cast<std::size_t>(i);
                auto const& event = *visible_events[event_index];
                auto const short_time = format_event_time(event.at, "%H:%M:%S");
                auto const full_time = format_event_time(event.at, "%F %T");

                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(short_time.c_str());
                if (ImGui::IsItemHovered())
                {
                    ImGui::SetTooltip("%s", full_time.c_str());
                }
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(event.kind.c_str());
                ImGui::TableSetColumnIndex(2);
                ImGui::TextColored(ui::status_color(event.ok), "%s", event.ok ? "ok" : "error");
                ImGui::TableSetColumnIndex(3);
                ImGui::TextWrapped("%s", event.message.c_str());
            }
        }
        ImGui::EndTable();
    }
}

void GuiState::draw_settings()
{
    ImGui::Checkbox("Auto refresh", &auto_refresh_);
    ImGui::SliderInt("Refresh interval", &refresh_ms_, 250, 5000);
    ImGui::SliderFloat("UI scale", &ui_scale_, 0.75F, 2.0F, "%.2f");
    ImGui::TextDisabled("Restart OIT to apply UI scale changes.");
#if defined(OIT_PLATFORM_MACOS)
    ImGui::SeparatorText("macOS menu bar");
    bool menu_bar_changed = false;
    menu_bar_changed |= ImGui::Checkbox("CPU", &menubar_cpu_);
    menu_bar_changed |= ImGui::Checkbox("Memory", &menubar_memory_);
    menu_bar_changed |= ImGui::Checkbox("GPU", &menubar_gpu_);
    menu_bar_changed |= ImGui::Checkbox("Network", &menubar_network_);
    ImGui::Checkbox("Keep running when window closes", &keep_running_in_menubar_);
    if (menu_bar_changed)
    {
        apply_macos_menu_bar_settings();
    }
#endif
    ImGui::Separator();
    if (ImGui::Button("Save Preferences"))
    {
        save_config();
        show_ui_scale_restart_notice_ = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Reload Preferences"))
    {
        load_config();
    }
    if (show_ui_scale_restart_notice_)
    {
        ImGui::OpenPopup("UI scale restart required");
        show_ui_scale_restart_notice_ = false;
    }
    if (ImGui::BeginPopupModal("UI scale restart required", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::TextUnformatted("Restart OIT to apply saved UI scale changes.");
        ImGui::Separator();
        if (ImGui::Button("OK", ImVec2(90.0F, 0.0F)))
        {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::TextDisabled("Config: %s", config_store_.path().string().c_str());
    ImGui::TextDisabled("GUI backend: Dear ImGui + SDL3 + Vulkan");
    ImGui::TextDisabled("eBPF: %s", snapshot_.bpf.status.c_str());
    if (!snapshot_.bpf.collectors.empty())
    {
        ImGui::SeparatorText("eBPF collectors");
        for (auto const& collector : snapshot_.bpf.collectors)
        {
            ImGui::BulletText("%s", collector.c_str());
        }
    }
}
