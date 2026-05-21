#pragma once

#include "model/Types.hpp"

#include <vector>

namespace lt
{

class ProcessController
{
public:
    [[nodiscard]] ActionResult terminate(Pid pid) const;
    [[nodiscard]] ActionResult kill(Pid pid) const;
    [[nodiscard]] ActionResult terminate_tree(Pid pid) const;
    [[nodiscard]] ActionResult kill_tree(Pid pid) const;
    [[nodiscard]] ActionResult terminate_group(Pid pid) const;
    [[nodiscard]] ActionResult kill_group(Pid pid) const;
    [[nodiscard]] ActionResult stop(Pid pid) const;
    [[nodiscard]] ActionResult resume(Pid pid) const;
    [[nodiscard]] ActionResult freeze_cgroup(Pid pid) const;
    [[nodiscard]] ActionResult thaw_cgroup(Pid pid) const;
    [[nodiscard]] ActionResult set_priority(Pid pid, int nice) const;
    [[nodiscard]] ActionResult set_affinity(Pid pid, std::vector<int> const& cpus) const;

private:
    [[nodiscard]] ActionResult send_signal(Pid pid, int signal, char const* name) const;
    [[nodiscard]] ActionResult send_tree_signal(Pid pid, int signal, char const* name) const;
    [[nodiscard]] ActionResult send_group_signal(Pid pid, int signal, char const* name) const;
    [[nodiscard]] ActionResult set_cgroup_frozen(Pid pid, bool frozen) const;
};

} // namespace lt
