#pragma once

#include "app/Command.hpp"
#include "model/Snapshot.hpp"

#include <iosfwd>

namespace lt
{

class UiRoot
{
public:
    void render(SystemSnapshot const& snapshot, std::ostream& out, CommandLineOptions const& options) const;
    void render_json(SystemSnapshot const& snapshot, std::ostream& out, CommandLineOptions const& options) const;
};

} // namespace lt
