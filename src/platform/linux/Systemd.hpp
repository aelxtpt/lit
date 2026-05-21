#pragma once

#include "model/Types.hpp"

#include <functional>
#include <string>
#include <vector>

namespace lt
{

class SystemdProvider
{
public:
    using LinesRunner = std::function<std::vector<std::string>(std::string const&)>;
    using CommandRunner = std::function<int(std::string const&)>;
    using CommandInputRunner = std::function<int(std::string const&, std::string const&)>;

    SystemdProvider();
    SystemdProvider(LinesRunner lines_runner, CommandRunner command_runner);
    SystemdProvider(LinesRunner lines_runner, CommandRunner command_runner, CommandInputRunner command_input_runner);

    [[nodiscard]] std::vector<ServiceUnit> list_units() const;
    [[nodiscard]] ServiceDetails
    read_details(UnitName const& name, std::string scope = "system", std::size_t journal_lines = 80) const;

    [[nodiscard]] ActionResult start(UnitName const& name, std::string scope = "system") const;
    [[nodiscard]] ActionResult stop(UnitName const& name, std::string scope = "system") const;
    [[nodiscard]] ActionResult restart(UnitName const& name, std::string scope = "system") const;
    [[nodiscard]] ActionResult reload(UnitName const& name, std::string scope = "system") const;
    [[nodiscard]] ActionResult enable(UnitName const& name, std::string scope = "system") const;
    [[nodiscard]] ActionResult disable(UnitName const& name, std::string scope = "system") const;
    [[nodiscard]] ActionResult mask(UnitName const& name, std::string scope = "system") const;
    [[nodiscard]] ActionResult unmask(UnitName const& name, std::string scope = "system") const;
    [[nodiscard]] ActionResult preset(UnitName const& name, std::string scope = "system") const;
    [[nodiscard]] ActionResult
    write_override(UnitName const& name, std::string scope, std::string const& content) const;

private:
    [[nodiscard]] ActionResult
    run_systemctl(std::string const& verb, UnitName const& name, std::string const& scope) const;

    LinesRunner lines_runner_;
    CommandRunner command_runner_;
    CommandInputRunner command_input_runner_;
};

} // namespace lt
