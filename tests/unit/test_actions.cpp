#include "Test.hpp"
#include "platform/linux/Actions.hpp"

#include <sched.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

namespace lt::test
{

namespace
{

void terminate_signals_child_process()
{
    pid_t const child = fork();
    require(child >= 0, "fork should succeed");

    if (child == 0)
    {
        for (;;)
        {
            pause();
        }
    }

    ProcessController controller;
    auto const result = controller.terminate(static_cast<Pid>(child));
    if (!result.ok)
    {
        (void)::kill(child, SIGKILL);
    }

    int status = 0;
    pid_t const waited = waitpid(child, &status, 0);
    require(result.ok, result.message);
    require(waited == child, "waitpid should reap child");
    require(WIFSIGNALED(status), "child should exit from a signal");
    require(WTERMSIG(status) == SIGTERM, "child should receive SIGTERM");
}

void rejects_invalid_pid()
{
    ProcessController controller;
    auto const result = controller.kill(0);
    require(!result.ok, "PID 0 should be rejected");
    require(result.message == "invalid PID", "invalid PID message mismatch");

    auto const tree = controller.kill_tree(0);
    require(!tree.ok, "PID 0 tree action should be rejected");
    require(tree.message == "invalid PID", "invalid tree PID message mismatch");

    auto const group = controller.kill_group(0);
    require(!group.ok, "PID 0 group action should be rejected");
    require(group.message == "invalid PID", "invalid group PID message mismatch");

    auto const freeze = controller.freeze_cgroup(0);
    require(!freeze.ok, "PID 0 freeze action should be rejected");
    require(freeze.message == "invalid PID", "invalid freeze PID message mismatch");
}

void rejects_invalid_priority_without_system_call()
{
    ProcessController controller;

    auto const low = controller.set_priority(1, -21);
    require(!low.ok, "nice below -20 should be rejected");
    require(low.message == "nice must be between -20 and 19", "low nice rejection message mismatch");

    auto const high = controller.set_priority(1, 20);
    require(!high.ok, "nice above 19 should be rejected");
    require(high.message == "nice must be between -20 and 19", "high nice rejection message mismatch");
}

void rejects_empty_or_invalid_affinity_without_system_call()
{
    ProcessController controller;

    auto const empty = controller.set_affinity(1, {});
    require(!empty.ok, "empty affinity CPU set should be rejected");
    require(empty.message == "select at least one valid CPU", "empty affinity rejection message mismatch");

    auto const invalid = controller.set_affinity(1, {-1, CPU_SETSIZE});
    require(!invalid.ok, "invalid affinity CPU set should be rejected");
    require(invalid.message == "select at least one valid CPU", "invalid affinity rejection message mismatch");
}

} // namespace

void actions_tests(std::vector<Case>& cases)
{
    cases.push_back({"terminate child process", terminate_signals_child_process});
    cases.push_back({"reject invalid process action PID", rejects_invalid_pid});
    cases.push_back({"reject invalid process priority", rejects_invalid_priority_without_system_call});
    cases.push_back({"reject invalid process affinity", rejects_empty_or_invalid_affinity_without_system_call});
}

} // namespace lt::test
